#include "startup.h"

#include <shlobj.h>
#include <wrl/client.h>

#include <algorithm>

#include "../core/text.h"
#include "environment.h"
#include "fileinfo.h"
#include "registry.h"

namespace dilim {
namespace {

using Microsoft::WRL::ComPtr;

#define CURRENT_VERSION L"Software\\Microsoft\\Windows\\CurrentVersion\\"
constexpr const wchar_t* kStoreApps = L"Software\\Classes\\Local Settings\\Software\\Microsoft\\Windows\\CurrentVersion\\AppModel\\SystemAppData";

struct Place {
    StartupSource source;
    const wchar_t *list, *state;  // list: registry key, null for folders
};
constexpr Place kPlaces[] = {
    {StartupSource::User, CURRENT_VERSION L"Run", CURRENT_VERSION L"Explorer\\StartupApproved\\Run"},
    {StartupSource::Machine, CURRENT_VERSION L"Run", CURRENT_VERSION L"Explorer\\StartupApproved\\Run"},
    {StartupSource::Machine32, L"Software\\WOW6432Node\\Microsoft\\Windows\\CurrentVersion\\Run", CURRENT_VERSION L"Explorer\\StartupApproved\\Run32"},
    {StartupSource::UserFolder, nullptr, CURRENT_VERSION L"Explorer\\StartupApproved\\StartupFolder"},
    {StartupSource::CommonFolder, nullptr, CURRENT_VERSION L"Explorer\\StartupApproved\\StartupFolder"},
};
#undef CURRENT_VERSION

HKEY hiveOf(const StartupPlaces& p, StartupSource s) {
    return s == StartupSource::Machine || s == StartupSource::Machine32 || s == StartupSource::CommonFolder ? p.machine : p.user;
}

bool readState(HKEY hive, const wchar_t* key, const std::wstring& name) {
    uint8_t data[64];
    DWORD size = sizeof data;
    if (RegGetValueW(hive, key, name.c_str(), RRF_RT_REG_BINARY, nullptr, data, &size) != ERROR_SUCCESS) return true;
    return startupEnabled({data, size});
}

std::wstring expand(const std::wstring& s) {
    wchar_t buf[2048];
    const DWORD n = ExpandEnvironmentStringsW(s.c_str(), buf, 2048);
    return n && n <= 2048 ? std::wstring(buf) : s;
}

void describe(StartupEntry& e) {
    if (e.path.empty()) return;
    if (e.path.find(L'\\') == std::wstring::npos) {  // "program.exe" alone is searched like Windows does
        wchar_t full[1024];
        if (!SearchPathW(nullptr, e.path.c_str(), L".exe", 1024, full, nullptr)) return;
        e.path = full;
    }
    // A drive that is not there now does not mean the program is gone.
    const DWORD attributes = GetFileAttributesW(e.path.c_str());
    e.missing = attributes == INVALID_FILE_ATTRIBUTES && (GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND) && GetFileAttributesW(e.path.substr(0, 3).c_str()) != INVALID_FILE_ATTRIBUTES;
    e.publisher = versionText(e.path, L"CompanyName");
    // "electron.app.Chat" and "EdgeAutoLaunch_734FEF..." are no names for people.
    if (e.name.starts_with(L"electron.app.")) e.name = e.name.substr(13);
    else if (e.name.size() > 40)
        if (auto better = versionText(e.path, L"FileDescription"); !better.empty()) e.name = std::move(better);
}

std::wstring shortcutTarget(const std::wstring& file) {
    ComPtr<IShellLinkW> link;
    ComPtr<IPersistFile> stored;
    wchar_t target[1024] = {};
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link))) || FAILED(link.As(&stored)) ||
        FAILED(stored->Load(file.c_str(), STGM_READ)) || link->GetPath(target, 1024, nullptr, SLGP_RAWPATH) != S_OK)
        return {};
    return expand(target);
}

}  // namespace

StartupPlaces startupPlaces() {
    StartupPlaces p;
    for (const auto& [id, out] : {std::pair(&FOLDERID_Startup, &p.userFolder), std::pair(&FOLDERID_CommonStartup, &p.commonFolder)}) {
        PWSTR s = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(*id, KF_FLAG_DONT_VERIFY, nullptr, &s))) *out = s;
        CoTaskMemFree(s);
    }
    return p;
}

std::vector<StartupEntry> listStartup(const StartupPlaces& places) {
    std::vector<StartupEntry> out;
    for (const auto& p : kPlaces) {
        const HKEY hive = hiveOf(places, p.source);
        const auto add = [&](std::wstring key, std::wstring name, std::wstring command, std::wstring path) {
            StartupEntry e;
            e.source = p.source;
            e.enabled = readState(hive, p.state, key);
            e.key = std::move(key);
            e.name = std::move(name);
            e.command = std::move(command);
            e.path = std::move(path);
            describe(e);
            out.push_back(std::move(e));
        };
        if (p.list) {
            if (const Key k(hive, p.list); k)
                k.textValues([&](std::wstring name, std::wstring command) {
                    if (!name.empty() && !command.empty()) add(name, name, command, commandProgram(expand(command)));
                });
            continue;
        }
        const std::wstring& folder = p.source == StartupSource::UserFolder ? places.userFolder : places.commonFolder;
        if (folder.empty()) continue;
        WIN32_FIND_DATAW d;
        const HANDLE h = FindFirstFileW((folder + L"\\*").c_str(), &d);
        if (h == INVALID_HANDLE_VALUE) continue;
        do {
            const std::wstring name = d.cFileName, file = folder + L"\\" + name;
            if ((d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || equalsIgnoreCase(name, L"desktop.ini")) continue;
            const bool link = endsWithIgnoreCase(name, L".lnk");
            add(name, name.substr(0, name.rfind(L'.')), file, link ? shortcutTarget(file) : file);
        } while (FindNextFileW(h, &d));
        FindClose(h);
    }
    // Store apps: <package>\<task>, State 2 or 4 = on, 3 and 4 = set by policy.
    if (const Key packages(places.user, kStoreApps); packages)
        for (const auto& package : packages.subkeys()) {
            const Key k(packages.h, package.c_str());
            if (!k) continue;
            for (const auto& task : k.subkeys()) {
                const Key t(k.h, task.c_str());
                DWORD state = 0, size = sizeof state;
                if (!t || RegGetValueW(t.h, nullptr, L"State", RRF_RT_REG_DWORD, nullptr, &state, &size) != ERROR_SUCCESS || state > 4) continue;
                StartupEntry e;
                e.source = StartupSource::Store;
                e.key = package + L"\\" + task;
                // "Maker.AppName_hash" -> "AppName"
                const std::wstring family = package.substr(0, package.find(L'_'));
                e.name = family.substr(family.find(L'.') == std::wstring::npos ? 0 : family.find(L'.') + 1);
                e.enabled = state == 2 || state == 4;
                e.locked = state >= 3;
                out.push_back(std::move(e));
            }
        }
    std::stable_sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.enabled != b.enabled ? a.enabled : fold(a.name) < fold(b.name); });
    return out;
}

bool setStartup(const StartupPlaces& places, const StartupEntry& e, bool enabled) {
    if (e.locked) return false;
    if (e.source == StartupSource::Store) {
        const std::wstring key = std::wstring(kStoreApps) + L"\\" + e.key;
        const DWORD state = enabled ? 2 : 1;
        HKEY h = nullptr;  // only an entry that exists, never a new one
        if (RegOpenKeyExW(places.user, key.c_str(), 0, KEY_QUERY_VALUE | KEY_SET_VALUE, &h) != ERROR_SUCCESS) return false;
        const bool ok = RegQueryValueExW(h, L"State", nullptr, nullptr, nullptr, nullptr) == ERROR_SUCCESS &&
                        RegSetValueExW(h, L"State", 0, REG_DWORD, reinterpret_cast<const BYTE*>(&state), sizeof state) == ERROR_SUCCESS;
        RegCloseKey(h);
        return ok;
    }
    const auto place = std::find_if(std::begin(kPlaces), std::end(kPlaces), [&](const Place& p) { return p.source == e.source; });
    FILETIME now;
    GetSystemTimeAsFileTime(&now);
    const auto state = startupState(enabled, (int64_t(now.dwHighDateTime) << 32) | now.dwLowDateTime);
    return RegSetKeyValueW(hiveOf(places, e.source), place->state, e.key.c_str(), REG_BINARY, state.data(), DWORD(state.size())) == ERROR_SUCCESS;
}

}  // namespace dilim
