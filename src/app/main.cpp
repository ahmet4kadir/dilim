// Window, message loop and the off-screen capture mode used for screenshots.
#include "../core/common.h"

#include <dwmapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <wincodec.h>
#include <windowsx.h>

#include <uiautomation.h>

#include <cmath>
#include <algorithm>
#include <stdexcept>

#include "../core/text.h"
#include "../mcp/server.h"
#include "../platform/volumes.h"
#include "accessible.h"
#include "app.h"

using namespace dilim;

namespace {

constexpr UINT kWake = WM_APP + 1;
constexpr UINT kActivate = WM_APP + 2;  // wParam = element chosen through a screen reader
constexpr UINT kWrite = WM_APP + 3;     // lParam = std::wstring*, owned by the message
constexpr UINT_PTR kTimer = 1;

struct Options {
    bool demo = false, mcp = false;
    std::vector<std::wstring> scan;
    std::wstring capture;  // write one PNG and exit
    int page = 0, group = -1, theme = -1, language = -1, width = 1280, height = 800;
};

Options parseCommandLine() {
    Options o;
    int n = 0;
    LPWSTR* a = CommandLineToArgvW(GetCommandLineW(), &n);
    for (int i = 1; a && i < n; ++i) {
        const std::wstring_view s = a[i];
        const auto value = [&] { return i + 1 < n ? std::wstring(a[++i]) : std::wstring(); };
        if (s == L"--demo") o.demo = true;
        else if (s == L"--mcp") o.mcp = true;
        else if (s == L"--scan") o.scan.push_back(value());
        else if (s == L"--capture") o.capture = value();
        else if (s == L"--page") o.page = std::clamp(_wtoi(value().c_str()), 0, int(Page::Count) - 1);
        else if (s == L"--group") o.group = std::clamp(_wtoi(value().c_str()), 0, kGroupCount - 1);
        else if (s == L"--dark") o.theme = 2;
        else if (s == L"--light") o.theme = 1;
        else if (s == L"--turkish") o.language = 1;
        else if (s == L"--size") swscanf_s(value().c_str(), L"%dx%d", &o.width, &o.height);
    }
    LocalFree(a);
    if (!o.capture.empty()) o.demo = true;  // screenshots never show real files
    return o;
}

void applyOverrides(const Options& o, Session& s) {
    if (o.theme >= 0) s.settings.theme = o.theme;
    if (o.language >= 0) s.settings.language = Language(o.language);
}

// ---------------------------------------------------------------------------

class MainWindow {
public:
    explicit MainWindow(const Options& o)
        : options_(o), session_(o.demo, [this] { PostMessageW(hwnd_, kWake, 0, 0); }), app_(gfx_, session_, makeHost()) {
        applyOverrides(o, session_);
        app_.applySettings();
        app_.page = Page(o.page);
    }

    int run(int show) {
        const HINSTANCE inst = GetModuleHandleW(nullptr);
        WNDCLASSEXW c{sizeof c};
        c.lpfnWndProc = &MainWindow::proc;
        c.hInstance = inst;
        const auto icon = [&](int metric) {
            const int n = GetSystemMetrics(metric);
            return static_cast<HICON>(LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, n, n, LR_SHARED));
        };
        c.hIcon = icon(SM_CXICON);
        c.hIconSm = icon(SM_CXSMICON);
        c.style = CS_DBLCLKS;
        c.lpszClassName = L"DilimWindow";
        RegisterClassExW(&c);
        const float scale = float(GetDpiForSystem()) / 96;
        CreateWindowExW(0, c.lpszClassName, options_.demo ? L"Dilim (demo)" : L"Dilim", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                        int(float(session_.settings.width) * scale), int(float(session_.settings.height) * scale), nullptr, nullptr, inst, this);
        if (!hwnd_) return 1;
        app_.setWindow(hwnd_);
        themeFrame();
        ShowWindow(hwnd_, show);
        if (options_.demo) session_.scan({session_.chosen.begin(), session_.chosen.end()});
        else if (!options_.scan.empty()) session_.scan(options_.scan);
        MSG m;
        while (GetMessageW(&m, nullptr, 0, 0) > 0) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
        return int(m.wParam);
    }

private:
    Host makeHost() {
        Host h;
        h.menu = [this](RectF anchor, std::vector<MenuItem> items) { showMenu(anchor, items); };
        h.settingsChanged = [this] {
            if (!session_.demo) session_.store.saveSettings(session_.settings);
            themeFrame();
        };
        h.restartElevated = [this] { restartElevated(); };
        h.pickFolder = [this] { return pickFolder(); };
        h.saveFile = [this](const std::wstring& name) { return saveFile(name); };
        h.diskCleanup = [this](const std::wstring& drive) {
            // Windows asks for consent; the user then picks what to remove there.
            wchar_t dir[MAX_PATH];
            if (session_.demo || !GetSystemDirectoryW(dir, MAX_PATH)) return;
            const std::wstring tool = std::wstring(dir) + L"\\cleanmgr.exe";
            if (GetFileAttributesW(tool.c_str()) == INVALID_FILE_ATTRIBUTES) ShellExecuteW(hwnd_, L"open", L"ms-settings:storagesense", nullptr, nullptr, SW_SHOWNORMAL);
            else ShellExecuteW(hwnd_, L"runas", tool.c_str(), (L"/d " + drive).c_str(), nullptr, SW_SHOWNORMAL);
        };
        h.copy = [this](const std::wstring& s) { copyText(s); };
        h.reveal = [this](const std::wstring& p) {
            if (session_.demo || p.find(L'"') != std::wstring::npos) return;
            ShellExecuteW(hwnd_, nullptr, L"explorer.exe", (L"/select,\"" + p + L"\"").c_str(), nullptr, SW_SHOWNORMAL);
        };
        h.open = [this](const std::wstring& link) {
            if (!session_.demo) ShellExecuteW(hwnd_, L"open", link.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        };
        return h;
    }

    static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
        if (m == WM_NCCREATE) {
            auto* self = static_cast<MainWindow*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
            self->hwnd_ = h;
            SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        }
        auto* self = reinterpret_cast<MainWindow*>(GetWindowLongPtrW(h, GWLP_USERDATA));
        return self ? self->handle(m, w, l) : DefWindowProcW(h, m, w, l);
    }

    float scale() const { return float(GetDpiForWindow(hwnd_)) / 96; }
    void moveTo(LPARAM l) {
        app_.ui.in.x = float(GET_X_LPARAM(l)) / scale();
        app_.ui.in.y = float(GET_Y_LPARAM(l)) / scale();
    }
    void invalidate() { InvalidateRect(hwnd_, nullptr, FALSE); }

    // Clicks and keys are handled at once, so none can be lost or merged.
    void event() {
        render();
        Input& in = app_.ui.in;
        in.pressed = in.released = in.doubleClick = in.rightClick = false;
        in.key = 0;
        in.chars.clear();
        for (auto& f : app_.ui.takeDeferred()) f();
        updateTimer();
        invalidate();  // show what the event changed
    }
    void updateTimer() {
        const unsigned want = IsIconic(hwnd_) ? 0 : app_.refreshInterval();
        if (want == timer_) return;
        timer_ = want;
        if (want) SetTimer(hwnd_, kTimer, want, nullptr);
        else KillTimer(hwnd_, kTimer);
    }

    void render() {
        RECT rc;
        GetClientRect(hwnd_, &rc);
        if (rc.right <= 0 || rc.bottom <= 0) return;
        const D2D1_SIZE_U pixels{UINT32(rc.right), UINT32(rc.bottom)};
        const float dpi = float(GetDpiForWindow(hwnd_));
        if (!target_) {
            // Software rendering on purpose: a hardware target pulls the whole
            // graphics driver into the process, which costs far more memory
            // than this program needs for everything else.
            const D2D1_RENDER_TARGET_PROPERTIES props{D2D1_RENDER_TARGET_TYPE_SOFTWARE, {DXGI_FORMAT_UNKNOWN, D2D1_ALPHA_MODE_UNKNOWN}, dpi, dpi, D2D1_RENDER_TARGET_USAGE_NONE, D2D1_FEATURE_LEVEL_DEFAULT};
            if (FAILED(gfx_.factory()->CreateHwndRenderTarget(props, D2D1_HWND_RENDER_TARGET_PROPERTIES{hwnd_, pixels, D2D1_PRESENT_OPTIONS_NONE}, &target_))) return;
        } else {
            const auto now = target_->GetPixelSize();
            if (now.width != pixels.width || now.height != pixels.height) target_->Resize(pixels);
            target_->SetDpi(dpi, dpi);
        }
        gfx_.setTarget(target_.Get());
        target_->BeginDraw();
        app_.frame({0, 0, float(rc.right) * 96 / dpi, float(rc.bottom) * 96 / dpi});
        const HRESULT hr = target_->EndDraw();
        gfx_.setTarget(nullptr);
        if (hr == D2DERR_RECREATE_TARGET) {
            app_.dropDeviceResources();
            target_.Reset();
            invalidate();
        }
        if (accessible_) accessible_->update(app_.ui.elements, app_.ui.focusedId());
        app_.ui.in.wheel = 0;
        const LPCWSTR cursor = app_.ui.wantsResize ? IDC_SIZEWE : app_.ui.wantsText ? IDC_IBEAM : app_.ui.wantsHand ? IDC_HAND : IDC_ARROW;
        if (cursor != cursor_) SetCursor(LoadCursorW(nullptr, cursor_ = cursor));
    }

    LRESULT handle(UINT m, WPARAM w, LPARAM l) {
        Input& in = app_.ui.in;
        switch (m) {
        case WM_PAINT: {
            PAINTSTRUCT ps;
            BeginPaint(hwnd_, &ps);
            render();
            EndPaint(hwnd_, &ps);
            for (auto& f : app_.ui.takeDeferred()) f();
            return 0;
        }
        case WM_ERASEBKGND: return 1;
        case WM_ACTIVATE:
            if (LOWORD(w) != WA_INACTIVE) session_.refreshProposals();
            break;
        case WM_SIZE:
            updateTimer();
            invalidate();
            return 0;
        case WM_GETMINMAXINFO: {
            const float s = float(GetDpiForSystem()) / 96;
            reinterpret_cast<MINMAXINFO*>(l)->ptMinTrackSize = {LONG(900 * s), LONG(640 * s)};
            return 0;
        }
        case WM_DPICHANGED: {
            const RECT& r = *reinterpret_cast<RECT*>(l);
            SetWindowPos(hwnd_, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE);
            return 0;
        }
        case WM_MOUSEMOVE:
            if (!tracking_) {
                TRACKMOUSEEVENT t{sizeof t, TME_LEAVE, hwnd_, 0};
                tracking_ = TrackMouseEvent(&t);
            }
            moveTo(l);
            invalidate();
            return 0;
        case WM_MOUSELEAVE:
            tracking_ = false;
            if (!in.down) in.x = in.y = -1;
            invalidate();
            return 0;
        case WM_LBUTTONDOWN:
        case WM_LBUTTONDBLCLK:
            SetCapture(hwnd_);
            moveTo(l);
            in.down = in.pressed = true;
            in.doubleClick = m == WM_LBUTTONDBLCLK;
            event();
            return 0;
        case WM_LBUTTONUP:
            moveTo(l);
            in.released = in.down;
            in.down = false;
            ReleaseCapture();
            event();
            return 0;
        case WM_RBUTTONUP:
            moveTo(l);
            in.rightClick = true;
            event();
            return 0;
        case WM_CAPTURECHANGED:
            in.down = false;
            return 0;
        case WM_MOUSEWHEEL:
            in.wheel += float(GET_WHEEL_DELTA_WPARAM(w)) / WHEEL_DELTA * 90;
            invalidate();
            return 0;
        case WM_KEYDOWN:
            in.ctrl = GetKeyState(VK_CONTROL) < 0;
            in.shift = GetKeyState(VK_SHIFT) < 0;
            in.key = int(w);
            event();
            return 0;
        case WM_CHAR:
            in.chars.assign(1, wchar_t(w));
            event();
            return 0;
        case WM_SETCURSOR:
            if (LOWORD(l) == HTCLIENT) {
                SetCursor(LoadCursorW(nullptr, cursor_));
                return TRUE;
            }
            break;
        case WM_TIMER:
            updateTimer();
            app_.tick();
            if (timer_ != 2000) invalidate();  // otherwise the new sample does
            return 0;
        case WM_GETOBJECT:
            if (static_cast<long>(l) != static_cast<long>(UiaRootObjectId)) break;
            if (!accessible_) {
                accessible_ = std::make_unique<Accessible>(
                    hwnd_, [h = hwnd_](Id id) { PostMessageW(h, kActivate, id, 0); },
                    [h = hwnd_](Id id, std::wstring s) {
                        auto text = std::make_unique<std::wstring>(std::move(s));
                        if (PostMessageW(h, kWrite, id, reinterpret_cast<LPARAM>(text.get()))) text.release();
                    });
                app_.ui.describe = true;
                render();
            }
            return accessible_->answer(w, l);
        case kActivate:
            app_.ui.activate(Id(w));
            event();
            return 0;
        case kWrite: {
            const std::unique_ptr<std::wstring> text(reinterpret_cast<std::wstring*>(l));
            app_.ui.write(Id(w), *text);
            event();
            return 0;
        }
        case kWake:
            session_.pump();
            updateTimer();
            invalidate();
            return 0;
        case WM_SETTINGCHANGE:
            if (l && std::wstring_view(reinterpret_cast<LPCWSTR>(l)) == L"ImmersiveColorSet") {
                app_.applySettings();
                themeFrame();
            }
            return 0;
        case WM_DEVICECHANGE:  // USB drive plugged in or removed
            if (!session_.scanning()) session_.refreshVolumes();
            invalidate();
            return TRUE;
        case WM_CLOSE:
            if (session_.moving) session_.moving->cancel = true;
            if (session_.deleting) return 0;  // finish the file operation first
            saveSize();
            DestroyWindow(hwnd_);
            return 0;
        case WM_DESTROY:
            accessible_.reset();
            PostQuitMessage(0);
            return 0;
        }
        return DefWindowProcW(hwnd_, m, w, l);
    }

    void saveSize() {
        if (session_.demo) return;
        WINDOWPLACEMENT p{sizeof p};
        if (!GetWindowPlacement(hwnd_, &p)) return;
        const int w = int(float(p.rcNormalPosition.right - p.rcNormalPosition.left) / scale()), h = int(float(p.rcNormalPosition.bottom - p.rcNormalPosition.top) / scale());
        if (w == session_.settings.width && h == session_.settings.height) return;
        session_.settings.width = w;
        session_.settings.height = h;
        session_.store.saveSettings(session_.settings);
    }

    void themeFrame() {
        const BOOL dark = app_.ui.theme->dark;
        DwmSetWindowAttribute(hwnd_, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof dark);
        invalidate();
    }

    void showMenu(RectF anchor, const std::vector<MenuItem>& items) {
        const HMENU menu = CreatePopupMenu();
        for (size_t i = 0; i < items.size(); ++i) {
            if (items[i].separator) AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
            else AppendMenuW(menu, MF_STRING | (items[i].usable ? 0 : MF_GRAYED) | (items[i].checked ? MF_CHECKED : 0), i + 1, items[i].label.c_str());
        }
        POINT p{LONG(anchor.x * scale()), LONG(anchor.y * scale())};
        ClientToScreen(hwnd_, &p);
        app_.ui.in.down = false;
        const int picked = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY, p.x, p.y, 0, hwnd_, nullptr);
        DestroyMenu(menu);
        if (picked > 0 && items[size_t(picked) - 1].action) items[size_t(picked) - 1].action();
        invalidate();
    }

    void copyText(const std::wstring& s) {
        if (!OpenClipboard(hwnd_)) return;
        EmptyClipboard();
        if (const HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, (s.size() + 1) * 2)) {
            std::memcpy(GlobalLock(h), s.c_str(), (s.size() + 1) * 2);
            GlobalUnlock(h);
            if (!SetClipboardData(CF_UNICODETEXT, h)) GlobalFree(h);
        }
        CloseClipboard();
    }

    std::wstring pickFolder() {
        ComPtr<IFileOpenDialog> d;
        ComPtr<IShellItem> item;
        if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&d)))) return {};
        d->SetOptions(FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
        if (d->Show(hwnd_) != S_OK || FAILED(d->GetResult(&item))) return {};
        PWSTR p = nullptr;
        std::wstring r;
        if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &p))) r = p;
        CoTaskMemFree(p);
        return r;
    }

    std::wstring saveFile(const std::wstring& name) {
        ComPtr<IFileSaveDialog> d;
        ComPtr<IShellItem> item;
        if (FAILED(CoCreateInstance(CLSID_FileSaveDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&d)))) return {};
        const COMDLG_FILTERSPEC type{L"CSV", L"*.csv"};
        d->SetFileTypes(1, &type);
        d->SetDefaultExtension(L"csv");
        d->SetFileName(name.c_str());
        d->SetOptions(FOS_FORCEFILESYSTEM | FOS_OVERWRITEPROMPT | FOS_PATHMUSTEXIST);
        if (d->Show(hwnd_) != S_OK || FAILED(d->GetResult(&item))) return {};
        PWSTR p = nullptr;
        std::wstring r;
        if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &p))) r = p;
        CoTaskMemFree(p);
        return r;
    }

    void restartElevated() {
        std::wstring args;
        for (const auto& c : session_.chosen) args += L"--scan " + c.substr(0, 2) + L"\\ ";
        wchar_t exe[1024];
        GetModuleFileNameW(nullptr, exe, 1024);
        // Windows asks for consent; on "no" this window simply stays open.
        if (reinterpret_cast<INT_PTR>(ShellExecuteW(hwnd_, L"runas", exe, args.c_str(), nullptr, SW_SHOWNORMAL)) > 32) DestroyWindow(hwnd_);
    }

    const Options options_;
    HWND hwnd_ = nullptr;
    Gfx gfx_;
    Session session_;
    App app_;
    ComPtr<ID2D1HwndRenderTarget> target_;
    std::unique_ptr<Accessible> accessible_;  // once a screen reader has asked
    LPCWSTR cursor_ = IDC_ARROW;
    bool tracking_ = false;
    unsigned timer_ = 0;  // milliseconds, 0 = off
};

// Serves an AI assistant over standard input and output, without a window.
int assist(bool isDemo) {
    setLanguage(Language::English);
    const auto store = std::make_shared<const Store>(dataFolder());
    mcp::Sources s = mcp::realSources(store);
    if (isDemo) {
        s.volumes = demo::volumes;
        s.scan = [](const std::wstring& root, ScanProgress&) {
            if (root.size() > 3) throw std::runtime_error("the demo only has whole disks");
            ScanResult r;
            r.tree = demo::disk(root, unixNow());
            r.finishedAt = unixNow();
            return r;
        };
        s.environment = [](const Forest&) { return std::make_shared<const Environment>(demo::environment(unixNow())); };
        s.health = demo::health;
        s.history = [](const std::wstring& root) {
            auto all = demo::history(unixNow());
            std::erase_if(all, [&](const auto& x) { return !equalsIgnoreCase(x.root, root); });
            std::reverse(all.begin(), all.end());
            return all;
        };
        s.propose = [](const std::vector<Proposal>& p) { return p.size(); };  // kept nowhere
    }
    mcp::Toolbox tools(std::move(s));
    return mcp::serve(tools);
}

// Renders one page of the demo data into a PNG without opening a window.
int capture(const Options& o) {
    const HANDLE wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    Gfx gfx;
    Session session(true, [wake] { SetEvent(wake); });
    applyOverrides(o, session);
    App app(gfx, session, {});
    app.page = Page(o.page);
    if (o.group >= 0) app.group = Group(o.group);
    session.scan({session.chosen.begin(), session.chosen.end()});
    const auto settle = [&] {
        while (session.analyzing || session.querying || session.duplicateSearch) {
            WaitForSingleObject(wake, 5000);
            session.pump();
        }
    };
    settle();
    if (o.group == int(Group::Duplicates)) session.findDuplicates(), settle();
    if (app.page == Page::Drivers) session.searchDriverUpdates();

    ComPtr<IWICImagingFactory> wic;
    ComPtr<IWICBitmap> bitmap;
    ComPtr<ID2D1RenderTarget> target;
    constexpr UINT kScale = 2;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) ||
        FAILED(wic->CreateBitmap(UINT(o.width) * kScale, UINT(o.height) * kScale, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &bitmap)) ||
        FAILED(gfx.factory()->CreateWicBitmapRenderTarget(bitmap.Get(), D2D1_RENDER_TARGET_PROPERTIES{D2D1_RENDER_TARGET_TYPE_SOFTWARE, {DXGI_FORMAT_UNKNOWN, D2D1_ALPHA_MODE_UNKNOWN}, 96.f * kScale, 96.f * kScale}, &target)))
        return 1;
    for (int i = 0; i < 2; ++i) {  // the second frame has settled layout
        gfx.setTarget(target.Get());
        target->BeginDraw();
        app.frame({0, 0, float(o.width), float(o.height)});
        if (FAILED(target->EndDraw())) return 1;
        gfx.setTarget(nullptr);
        settle();
    }
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> frame;
    WICPixelFormatGUID format = GUID_WICPixelFormat24bppBGR;
    if (FAILED(wic->CreateStream(&stream)) || FAILED(stream->InitializeFromFilename(o.capture.c_str(), GENERIC_WRITE)) ||
        FAILED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) || FAILED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) ||
        FAILED(encoder->CreateNewFrame(&frame, nullptr)) || FAILED(frame->Initialize(nullptr)) || FAILED(frame->SetPixelFormat(&format)) ||
        FAILED(frame->WriteSource(bitmap.Get(), nullptr)) || FAILED(frame->Commit()) || FAILED(encoder->Commit()))
        return 1;
    return 0;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int show) {
    SetErrorMode(SEM_FAILCRITICALERRORS);
    exposeCloudPlaceholders();
    const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    int code = 1;
    bool quiet = false;  // nobody is there to close a message
    try {
        const Options o = parseCommandLine();
        quiet = o.mcp;
        if (o.mcp) code = assist(o.demo);
        else code = o.capture.empty() ? MainWindow(o).run(show) : capture(o);
    } catch (const std::exception& e) {
        if (!quiet) MessageBoxA(nullptr, e.what(), "Dilim", MB_ICONERROR);
    }
    if (SUCCEEDED(com)) CoUninitialize();
    return code;
}
