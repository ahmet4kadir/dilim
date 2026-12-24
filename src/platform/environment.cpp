#include "environment.h"

#include <shellapi.h>
#include <shlobj.h>
#include <tlhelp32.h>
#include <wrl/client.h>

#include <algorithm>
#include <unordered_map>

#include "../core/text.h"
#include "../core/vdf.h"
#include "volumes.h"

namespace atlas {
namespace {

using Microsoft::WRL::ComPtr;

std::wstring knownFolder(REFKNOWNFOLDERID id) {
    PWSTR p = nullptr;
    std::wstring r;
    if (SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_DONT_VERIFY, nullptr, &p))) r = p;
    CoTaskMemFree(p);
    while (r.size() > 3 && r.back() == L'\\') r.pop_back();
    return r;
}

std::wstring environment(const wchar_t* name) {
    wchar_t buf[1024];
    const DWORD n = GetEnvironmentVariableW(name, buf, 1024);
    return n && n < 1024 ? std::wstring(buf, n) : std::wstring();
}

struct Key {
    HKEY h = nullptr;
    Key(HKEY parent, const wchar_t* path, REGSAM view = 0) {
        if (RegOpenKeyExW(parent, path, 0, KEY_READ | view, &h) != ERROR_SUCCESS) h = nullptr;
    }
    ~Key() {
        if (h) RegCloseKey(h);
    }
    Key(const Key&) = delete;
    Key& operator=(const Key&) = delete;
    explicit operator bool() const { return h != nullptr; }

    std::wstring string(const wchar_t* name) const {
        wchar_t buf[2048];
        DWORD size = sizeof buf;
        if (RegGetValueW(h, nullptr, name, RRF_RT_REG_SZ, nullptr, buf, &size) != ERROR_SUCCESS) return {};
        return buf;
    }
    DWORD number(const wchar_t* name) const {
        DWORD v = 0, size = sizeof v;
        return RegGetValueW(h, nullptr, name, RRF_RT_REG_DWORD, nullptr, &v, &size) == ERROR_SUCCESS ? v : 0;
    }
    std::vector<std::wstring> subkeys() const {
        std::vector<std::wstring> out;
        wchar_t name[256];
        for (DWORD i = 0;; ++i) {
            DWORD n = 256;
            if (RegEnumKeyExW(h, i, name, &n, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) return out;
            out.emplace_back(name, n);
        }
    }
    template <typename F>  // F(name, bytes)
    void binaryValues(F&& f) const {
        std::vector<wchar_t> name(16384);
        std::vector<uint8_t> data(4096);
        for (DWORD i = 0;; ++i) {
            DWORD n = static_cast<DWORD>(name.size()), size = static_cast<DWORD>(data.size()), type = 0;
            const LSTATUS st = RegEnumValueW(h, i, name.data(), &n, nullptr, &type, data.data(), &size);
            if (st == ERROR_MORE_DATA) continue;
            if (st != ERROR_SUCCESS) return;
            if (type == REG_BINARY) f(std::wstring(name.data(), n), std::span<const uint8_t>(data.data(), size));
        }
    }
};

template <typename F>  // F(name, find data)
void listFolder(const std::wstring& pattern, F&& f) {
    WIN32_FIND_DATAW d;
    const HANDLE h = FindFirstFileExW(pattern.c_str(), FindExInfoBasic, &d, FindExSearchNameMatch, nullptr, 0);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (std::wstring_view(d.cFileName) != L"." && std::wstring_view(d.cFileName) != L"..") f(std::wstring(d.cFileName), d);
    } while (FindNextFileW(h, &d));
    FindClose(h);
}

uint32_t unixFrom(const FILETIME& f) { return unixFromFiletime((int64_t(f.dwHighDateTime) << 32) | f.dwLowDateTime); }

// --- Steam and Epic ------------------------------------------------------------

std::wstring cleanPath(std::wstring p) {
    std::replace(p.begin(), p.end(), L'/', L'\\');
    if (p.size() >= 2 && p.front() == L'"') p = p.substr(1, p.find(L'"', 1) - 1);
    while (p.size() > 3 && p.back() == L'\\') p.pop_back();
    if (p.size() > 1 && p[1] == L':') p[0] = static_cast<wchar_t>(towupper(p[0]));
    return p;
}

void loadSteam(std::vector<InstalledApp>& out) {
    const Key key(HKEY_CURRENT_USER, L"Software\\Valve\\Steam");
    if (!key) return;
    const std::wstring steam = cleanPath(key.string(L"SteamPath"));
    if (steam.empty()) return;

    // Play dates are kept per Steam account and also in the game manifest.
    std::unordered_map<std::string, uint32_t> played;
    listFolder(steam + L"\\userdata\\*", [&](const std::wstring& account, const auto&) {
        readVdf(readFile(steam + L"\\userdata\\" + account + L"\\config\\localconfig.vdf"), [&](const auto& path, const std::string& value) {
            if (path.size() < 3 || path.back() != "LastPlayed" || _stricmp(path[path.size() - 3].c_str(), "apps") != 0) return;
            auto& t = played[path[path.size() - 2]];
            t = std::max(t, static_cast<uint32_t>(strtoul(value.c_str(), nullptr, 10)));
        });
    });

    std::vector<std::wstring> libraries{steam};
    readVdf(readFile(steam + L"\\steamapps\\libraryfolders.vdf"), [&](const auto& path, const std::string& value) {
        if (path.back() != "path") return;
        const std::wstring p = cleanPath(toWide(value));
        if (std::none_of(libraries.begin(), libraries.end(), [&](const auto& l) { return equalsIgnoreCase(l, p); })) libraries.push_back(p);
    });
    for (const auto& lib : libraries) {
        listFolder(lib + L"\\steamapps\\appmanifest_*.acf", [&](const std::wstring& file, const auto&) {
            InstalledApp a;
            std::string id;
            uint32_t last = 0;
            readVdf(readFile(lib + L"\\steamapps\\" + file), [&](const auto& path, const std::string& value) {
                if (path.size() != 2) return;
                if (path[1] == "appid") id = value;
                else if (path[1] == "name") a.name = toWide(value);
                else if (path[1] == "installdir") a.path = lib + L"\\steamapps\\common\\" + toWide(value);
                else if (path[1] == "LastPlayed") last = static_cast<uint32_t>(strtoul(value.c_str(), nullptr, 10));
            });
            // Only digits may end up in the steam:// link. 228980 = shared runtimes.
            if (id.empty() || id.find_first_not_of("0123456789") != std::string::npos || id == "228980" || a.path.empty()) return;
            a.steamId = toWide(id);
            a.lastPlayed = std::max(last, played.contains(id) ? played[id] : 0);
            out.push_back(std::move(a));
        });
    }
}

void loadEpic(std::vector<InstalledApp>& out) {
    const std::wstring dir = knownFolder(FOLDERID_ProgramData) + L"\\Epic\\EpicGamesLauncher\\Data\\Manifests\\";
    listFolder(dir + L"*.item", [&](const std::wstring& file, const auto&) {
        const std::string text = readFile(dir + file, 4u << 20);
        InstalledApp a;
        a.name = toWide(jsonString(text, "DisplayName"));
        a.path = cleanPath(toWide(jsonString(text, "InstallLocation")));
        if (!a.path.empty()) out.push_back(std::move(a));
    });
}

void loadRegistered(std::vector<InstalledApp>& out) {
    const wchar_t* path = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall";
    const std::pair<HKEY, REGSAM> places[] = {
        {HKEY_LOCAL_MACHINE, KEY_WOW64_64KEY}, {HKEY_LOCAL_MACHINE, KEY_WOW64_32KEY}, {HKEY_CURRENT_USER, 0}};
    for (const auto& [hive, view] : places) {
        const Key root(hive, path, view);
        if (!root) continue;
        for (const auto& name : root.subkeys()) {
            const Key k(root.h, name.c_str(), view);
            if (!k || k.number(L"SystemComponent")) continue;
            InstalledApp a;
            a.name = k.string(L"DisplayName");
            a.path = cleanPath(k.string(L"InstallLocation"));
            a.microsoft = startsWithIgnoreCase(k.string(L"Publisher"), L"Microsoft");
            if (a.name.empty() || a.path.size() < 4) continue;
            if (std::any_of(out.begin(), out.end(), [&](const auto& o) { return equalsIgnoreCase(o.path, a.path); })) continue;
            out.push_back(std::move(a));
        }
    }
}

// --- usage records -------------------------------------------------------------

// Explorer counts program starts here. Names are ROT13; known folders are
// written as a GUID.
void loadUserAssist(UsageIndex& index) {
    const std::wstring base = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\UserAssist";
    const Key root(HKEY_CURRENT_USER, base.c_str());
    if (!root) return;
    for (const auto& guid : root.subkeys()) {
        const Key k(HKEY_CURRENT_USER, (base + L"\\" + guid + L"\\Count").c_str());
        if (!k) continue;
        k.binaryValues([&](std::wstring name, std::span<const uint8_t> data) {
            if (data.size() < 68) return;
            FILETIME last;
            std::memcpy(&last, data.data() + 60, sizeof last);
            for (auto& c : name) {
                if ((c >= L'a' && c <= L'm') || (c >= L'A' && c <= L'M')) c += 13;
                else if ((c >= L'n' && c <= L'z') || (c >= L'N' && c <= L'Z')) c -= 13;
            }
            if (name.size() > 39 && name[0] == L'{' && name[37] == L'}' && name[38] == L'\\') {
                GUID id;
                if (FAILED(CLSIDFromString(name.substr(0, 38).c_str(), &id))) return;
                const std::wstring folder = knownFolder(id);
                if (folder.empty()) return;
                name = folder + name.substr(38);
            }
            if (name.size() > 3 && name[1] == L':') index.add(name, unixFrom(last), Source::Program);
        });
    }
}

// The background activity moderator also sees programs that were not started
// through Explorer. Readable only by administrators.
void loadBam(UsageIndex& index) {
    const Key root(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Services\\bam\\State\\UserSettings");
    if (!root) return;
    std::vector<std::pair<std::wstring, std::wstring>> devices;
    for (wchar_t c = L'A'; c <= L'Z'; ++c) {
        const wchar_t drive[] = {c, L':', 0};
        wchar_t target[512];
        if (QueryDosDeviceW(drive, target, 512)) devices.emplace_back(std::wstring(target) + L"\\", drive);
    }
    for (const auto& sid : root.subkeys()) {
        const Key k(root.h, sid.c_str());
        if (!k) continue;
        k.binaryValues([&](const std::wstring& name, std::span<const uint8_t> data) {
            if (data.size() < 8) return;
            FILETIME last;
            std::memcpy(&last, data.data(), sizeof last);
            for (const auto& [device, drive] : devices)
                if (startsWithIgnoreCase(name, device)) index.add(drive + name.substr(device.size() - 1), unixFrom(last), Source::Program);
        });
    }
}

// What runs right now is in use, however it was started.
void loadRunning(UsageIndex& index) {
    Handle all(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
    if (!all) return;
    FILETIME now;
    GetSystemTimeAsFileTime(&now);
    PROCESSENTRY32W e{sizeof e};
    for (BOOL more = Process32FirstW(all.h, &e); more; more = Process32NextW(all.h, &e)) {
        Handle p(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, e.th32ProcessID));
        wchar_t path[1024];
        DWORD n = 1024;
        if (p && QueryFullProcessImageNameW(p.h, 0, path, &n)) index.add({path, n}, unixFrom(now), Source::Program);
    }
}

// Shortcuts that Explorer drops when a document is opened.
void loadRecent(UsageIndex& index) {
    const std::wstring dir = knownFolder(FOLDERID_Recent);
    ComPtr<IShellLinkW> link;
    if (dir.empty() || FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link)))) return;
    ComPtr<IPersistFile> file;
    if (FAILED(link.As(&file))) return;
    int budget = 3000;
    listFolder(dir + L"\\*.lnk", [&](const std::wstring& name, const WIN32_FIND_DATAW& d) {
        if (--budget < 0) return;
        wchar_t target[1024];
        if (SUCCEEDED(file->Load((dir + L"\\" + name).c_str(), STGM_READ)) &&
            link->GetPath(target, 1024, nullptr, SLGP_RAWPATH) == S_OK && target[0] && target[1] == L':')
            index.add(target, unixFrom(d.ftLastWriteTime), Source::Recent);
    });
}

}  // namespace

std::string readFile(const std::wstring& path, size_t limit) {
    Handle f(CreateFileW(extendedPath(path).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr));
    LARGE_INTEGER size;
    if (!f || !GetFileSizeEx(f.h, &size) || size.QuadPart > static_cast<LONGLONG>(limit)) return {};
    std::string data(static_cast<size_t>(size.QuadPart), '\0');
    DWORD got = 0;
    if (!ReadFile(f.h, data.data(), static_cast<DWORD>(data.size()), &got, nullptr)) return {};
    data.resize(got);
    return data;
}

bool writeFile(const std::wstring& path, std::string_view data) {
    const std::wstring temp = path + L".tmp";
    {
        Handle f(CreateFileW(extendedPath(temp).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr));
        DWORD done = 0;
        if (!f || !WriteFile(f.h, data.data(), static_cast<DWORD>(data.size()), &done, nullptr) || done != data.size()) return false;
    }
    return MoveFileExW(extendedPath(temp).c_str(), extendedPath(path).c_str(), MOVEFILE_REPLACE_EXISTING);
}

KnownPaths loadKnownPaths() {
    KnownPaths p;
    p.profile = knownFolder(FOLDERID_Profile);
    p.users = knownFolder(FOLDERID_UserProfiles);
    p.localAppData = knownFolder(FOLDERID_LocalAppData);
    p.roamingAppData = knownFolder(FOLDERID_RoamingAppData);
    p.downloads = knownFolder(FOLDERID_Downloads);
    p.desktop = knownFolder(FOLDERID_Desktop);
    p.documents = knownFolder(FOLDERID_Documents);
    p.pictures = knownFolder(FOLDERID_Pictures);
    p.music = knownFolder(FOLDERID_Music);
    p.videos = knownFolder(FOLDERID_Videos);
    p.windows = knownFolder(FOLDERID_Windows);
    for (const auto& d : {knownFolder(FOLDERID_ProgramFiles), knownFolder(FOLDERID_ProgramFilesX86), knownFolder(FOLDERID_ProgramData), environment(L"ProgramW6432")})
        if (!d.empty()) p.programDirs.push_back(d);

    wchar_t buf[MAX_PATH + 1], full[1024];
    if (GetTempPathW(MAX_PATH + 1, buf) && GetLongPathNameW(buf, full, 1024)) p.temp = cleanPath(full);
    // Never treat an unusual TEMP (say, the profile itself) as disposable.
    if (!isSameOrUnder(p.temp, p.localAppData) || equalsIgnoreCase(p.temp, p.localAppData)) p.temp = joinPath(p.localAppData, L"Temp");

    for (const auto* e : {L"OneDrive", L"OneDriveConsumer", L"OneDriveCommercial"})
        if (const auto v = environment(e); !v.empty()) p.oneDrives.push_back(cleanPath(v));
    if (const Key accounts(HKEY_CURRENT_USER, L"Software\\Microsoft\\OneDrive\\Accounts"); accounts)
        for (const auto& a : accounts.subkeys()) {
            const Key k(accounts.h, a.c_str());
            if (const auto v = k ? k.string(L"UserFolder") : std::wstring(); !v.empty()) p.oneDrives.push_back(cleanPath(v));
        }
    if (GetModuleFileNameW(nullptr, full, 1024)) p.self = full;
    return p;
}

std::vector<InstalledApp> loadInstalledApps() {
    std::vector<InstalledApp> out;
    loadSteam(out);
    loadEpic(out);
    loadRegistered(out);
    return out;
}

UsageIndex loadUsageIndex() {
    UsageIndex index;
    loadUserAssist(index);
    loadBam(index);
    loadRecent(index);
    loadRunning(index);
    index.finish();
    return index;
}

std::vector<BinInfo> loadBins(const Forest& forest) {
    std::vector<BinInfo> out;
    for (const auto* t : forest) {
        if (t->rootPath().size() != 3) continue;
        SHQUERYRBINFO info{sizeof info};
        if (SUCCEEDED(SHQueryRecycleBinW(t->rootPath().c_str(), &info)) && info.i64NumItems > 0)
            out.push_back({t->rootPath(), static_cast<uint64_t>(info.i64NumItems), static_cast<uint64_t>(info.i64Size)});
    }
    return out;
}

}  // namespace atlas
