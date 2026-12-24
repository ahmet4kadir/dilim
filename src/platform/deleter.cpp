#include "deleter.h"

#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <wrl/client.h>
#include <wrl/implements.h>

#include "../core/scanflags.h"
#include "../core/text.h"
#include "volumes.h"

namespace dilim {
namespace {

using Microsoft::WRL::ComPtr;

// Watches a single delete operation. If Windows is about to delete for good
// although the Recycle Bin was requested (item too big, bin disabled, USB
// stick), the operation is stopped before anything happens.
class Sink : public Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>, IFileOperationProgressSink> {
public:
    explicit Sink(bool permanent) : permanent_(permanent) {}
    bool refusedByBin = false, done = false;

    IFACEMETHODIMP PreDeleteItem(DWORD flags, IShellItem*) override {
        if (!permanent_ && !(flags & TSF_DELETE_RECYCLE_IF_POSSIBLE)) {
            refusedByBin = true;
            return E_ABORT;
        }
        return S_OK;
    }
    IFACEMETHODIMP PostDeleteItem(DWORD, IShellItem*, HRESULT hr, IShellItem*) override {
        done = SUCCEEDED(hr);
        return S_OK;
    }
    IFACEMETHODIMP StartOperations() override { return S_OK; }
    IFACEMETHODIMP FinishOperations(HRESULT) override { return S_OK; }
    IFACEMETHODIMP PreRenameItem(DWORD, IShellItem*, LPCWSTR) override { return S_OK; }
    IFACEMETHODIMP PostRenameItem(DWORD, IShellItem*, LPCWSTR, HRESULT, IShellItem*) override { return S_OK; }
    IFACEMETHODIMP PreMoveItem(DWORD, IShellItem*, IShellItem*, LPCWSTR) override { return S_OK; }
    IFACEMETHODIMP PostMoveItem(DWORD, IShellItem*, IShellItem*, LPCWSTR, HRESULT, IShellItem*) override { return S_OK; }
    IFACEMETHODIMP PreCopyItem(DWORD, IShellItem*, IShellItem*, LPCWSTR) override { return S_OK; }
    IFACEMETHODIMP PostCopyItem(DWORD, IShellItem*, IShellItem*, LPCWSTR, HRESULT, IShellItem*) override { return S_OK; }
    IFACEMETHODIMP PreNewItem(DWORD, IShellItem*, LPCWSTR) override { return S_OK; }
    IFACEMETHODIMP PostNewItem(DWORD, IShellItem*, LPCWSTR, LPCWSTR, DWORD, HRESULT, IShellItem*) override { return S_OK; }
    IFACEMETHODIMP UpdateProgress(UINT, UINT) override { return S_OK; }
    IFACEMETHODIMP ResetTimer() override { return S_OK; }
    IFACEMETHODIMP PauseTimer() override { return S_OK; }
    IFACEMETHODIMP ResumeTimer() override { return S_OK; }

private:
    const bool permanent_;
};

Handle openForAttributes(const std::wstring& path) {
    return Handle(CreateFileW(extendedPath(path).c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                              OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_OPEN_NO_RECALL, nullptr));
}

bool unchanged(HANDLE h, uint64_t size, uint32_t mtime) {
    BY_HANDLE_FILE_INFORMATION i;
    if (!GetFileInformationByHandle(h, &i)) return false;
    const int64_t t = (int64_t(i.ftLastWriteTime.dwHighDateTime) << 32) | i.ftLastWriteTime.dwLowDateTime;
    return ((uint64_t(i.nFileSizeHigh) << 32) | i.nFileSizeLow) == size && unixFromFiletime(t) == mtime;
}

S deleteOne(const DeleteItem& item, const DeleteOptions& options) {
    ComPtr<IFileOperation> op;
    if (FAILED(CoCreateInstance(CLSID_FileOperation, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&op)))) return S::WhyInUse;
    DWORD flags = FOF_NOCONFIRMATION | FOF_NOERRORUI | FOF_SILENT | FOF_NOCONFIRMMKDIR;
    if (!options.permanent) flags |= FOF_ALLOWUNDO | FOFX_RECYCLEONDELETE | FOFX_ADDUNDORECORD;
    op->SetOperationFlags(flags);
    if (options.owner) op->SetOwnerWindow(options.owner);
    ComPtr<IShellItem> shellItem;
    if (FAILED(SHCreateItemFromParsingName(item.path.c_str(), nullptr, IID_PPV_ARGS(&shellItem)))) return S::WhyInUse;
    const auto sink = Microsoft::WRL::Make<Sink>(options.permanent);
    if (!sink || FAILED(op->DeleteItem(shellItem.Get(), sink.Get()))) return S::WhyInUse;
    const HRESULT hr = op->PerformOperations();
    if (sink->refusedByBin) return S::WhyNoBin;
    BOOL aborted = FALSE;
    op->GetAnyOperationsAborted(&aborted);
    if (FAILED(hr) || aborted || !sink->done) return S::WhyInUse;
    return S::Count;
}

}  // namespace

S precheck(const DeleteItem& item, const Protection& protection, const DeleteOptions& options) {
    if (const S why = protection.check(item.path); why != S::Count) return why;
    if (!options.onlyUnder.empty() && (!isSameOrUnder(item.path, options.onlyUnder) || equalsIgnoreCase(item.path, options.onlyUnder)))
        return S::WhyProtected;

    const Handle h = openForAttributes(item.path);
    if (!h) return GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND ? S::WhyMissing : S::WhyInUse;
    FILE_ATTRIBUTE_TAG_INFO tag;
    if (!GetFileInformationByHandleEx(h.h, FileAttributeTagInfo, &tag, sizeof tag)) return S::WhyInUse;
    if ((tag.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && (flagsFromReparseTag(tag.ReparseTag) & kLink)) return S::WhyLink;
    const bool folder = tag.FileAttributes & FILE_ATTRIBUTE_DIRECTORY;
    if (folder != item.folder) return S::WhyChanged;
    if (!folder && (tag.FileAttributes & FILE_ATTRIBUTE_SYSTEM)) return S::WhyProtected;

    // The path must be the real location: no junction, mount point, short
    // name or substituted drive on the way.
    std::wstring real(1024, L'\0');
    DWORD n = GetFinalPathNameByHandleW(h.h, real.data(), static_cast<DWORD>(real.size()), FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    if (n >= real.size()) {
        real.resize(n + 1);
        n = GetFinalPathNameByHandleW(h.h, real.data(), static_cast<DWORD>(real.size()), FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    }
    real.resize(n);
    if (!equalsIgnoreCase(real, extendedPath(item.path))) return S::WhyLink;

    if (!folder && !unchanged(h.h, item.size, item.mtime)) return S::WhyChanged;
    if (item.mustExist) {
        const Handle copy = openForAttributes(item.mustExist->path);
        if (!copy || equalsIgnoreCase(item.mustExist->path, item.path) || !unchanged(copy.h, item.mustExist->size, item.mustExist->mtime))
            return S::WhyLastCopy;
    }
    return S::Count;
}

std::vector<S> deleteItems(const std::vector<DeleteItem>& items, const Protection& protection, const DeleteOptions& options,
                           const std::function<void(size_t)>& progress) {
    std::vector<S> results;
    results.reserve(items.size());
    const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    for (const auto& item : items) {
        const S why = precheck(item, protection, options);
        results.push_back(why == S::Count ? deleteOne(item, options) : why);
        if (progress) progress(results.size());
    }
    if (SUCCEEDED(com)) CoUninitialize();
    return results;
}

bool emptyBin(const std::wstring& root, HWND owner) {
    if (root.size() != 3) return false;  // an empty string would mean "all drives"
    return SUCCEEDED(SHEmptyRecycleBinW(owner, root.c_str(), SHERB_NOCONFIRMATION | SHERB_NOPROGRESSUI | SHERB_NOSOUND));
}

}  // namespace dilim
