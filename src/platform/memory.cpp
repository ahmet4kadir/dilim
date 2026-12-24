#include "memory.h"

#include <dwmapi.h>
#include <psapi.h>
#include <winternl.h>

#include <algorithm>
#include <set>

#include "../core/text.h"
#include "volumes.h"

namespace dilim {
namespace {

struct Raw {
    uint32_t pid;
    std::wstring image;
    uint64_t bytes;
    int64_t started;
    uint32_t session;
};

// One system call lists every process with its private working set, also
// those that may not be opened.
std::vector<Raw> listProcesses() {
    using Fn = NTSTATUS(NTAPI*)(ULONG, void*, ULONG, ULONG*);
    static const auto query = reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQuerySystemInformation")));
    std::vector<Raw> out;
    if (!query) return out;
    std::vector<uint64_t> buffer(64 * 1024);
    for (int attempt = 0;; ++attempt) {
        ULONG need = 0;
        const NTSTATUS st = query(SystemProcessInformation, buffer.data(), ULONG(buffer.size() * 8), &need);
        if (st >= 0) break;
        if (st != NTSTATUS(0xC0000004) || attempt == 5) return out;  // STATUS_INFO_LENGTH_MISMATCH
        buffer.resize(need / 8 + 16 * 1024);
    }
    const auto* at = reinterpret_cast<const uint8_t*>(buffer.data());
    for (;;) {
        const auto& p = *reinterpret_cast<const SYSTEM_PROCESS_INFORMATION*>(at);
        // Reserved1 starts with WorkingSetPrivateSize; the creation time is
        // the fourth 8-byte field in it.
        int64_t fields[6];
        static_assert(sizeof p.Reserved1 == sizeof fields);
        std::memcpy(fields, p.Reserved1, sizeof fields);
        const auto pid = uint32_t(reinterpret_cast<uintptr_t>(p.UniqueProcessId));
        if (pid) out.push_back({pid, p.ImageName.Buffer ? std::wstring(p.ImageName.Buffer, p.ImageName.Length / 2) : L"System", uint64_t(fields[0]), fields[3], p.SessionId});
        if (!p.NextEntryOffset) return out;
        at += p.NextEntryOffset;
    }
}

std::wstring imagePath(uint32_t pid) {
    Handle p(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid));
    wchar_t path[1024];
    DWORD n = 1024;
    return p && QueryFullProcessImageNameW(p.h, 0, path, &n) ? std::wstring(path, n) : std::wstring();
}

// "chrome.exe" -> "Google Chrome", from the file's version resource.
std::wstring description(const std::wstring& path) {
    DWORD ignored = 0;
    const DWORD size = GetFileVersionInfoSizeW(path.c_str(), &ignored);
    if (!size || size > (1u << 20)) return {};
    std::vector<uint8_t> data(size);
    if (!GetFileVersionInfoW(path.c_str(), 0, size, data.data())) return {};
    struct Lang {
        WORD language, codepage;
    }* lang = nullptr;
    UINT n = 0;
    if (!VerQueryValueW(data.data(), L"\\VarFileInfo\\Translation", reinterpret_cast<void**>(&lang), &n) || n < sizeof *lang) return {};
    wchar_t key[64];
    swprintf_s(key, L"\\StringFileInfo\\%04x%04x\\FileDescription", lang->language, lang->codepage);
    wchar_t* text = nullptr;
    if (!VerQueryValueW(data.data(), key, reinterpret_cast<void**>(&text), &n) || !text || n < 2) return {};
    std::wstring s(text, wcsnlen(text, n));
    while (!s.empty() && s.back() == L' ') s.pop_back();
    return s.size() > 80 ? std::wstring() : s;
}

bool isAppWindow(HWND h) {
    if (!IsWindowVisible(h) || GetWindow(h, GW_OWNER) || GetWindowTextLengthW(h) == 0) return false;
    if (GetWindowLongPtrW(h, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) return false;
    DWORD cloaked = 0;  // suspended store apps keep invisible "visible" windows
    return FAILED(DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof cloaked)) || !cloaked;
}
template <typename F>  // F(window, pid) -> keep going
void appWindows(F&& f) {
    EnumWindows(
        [](HWND h, LPARAM l) -> BOOL {
            DWORD pid = 0;
            if (!isAppWindow(h) || !GetWindowThreadProcessId(h, &pid)) return TRUE;
            return (*reinterpret_cast<std::remove_reference_t<F>*>(l))(h, uint32_t(pid));
        },
        reinterpret_cast<LPARAM>(&f));
}

bool enablePrivilege(const wchar_t* name) {
    HANDLE t = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &t)) return false;
    Handle token(t);
    TOKEN_PRIVILEGES p{1, {{{}, SE_PRIVILEGE_ENABLED}}};
    return LookupPrivilegeValueW(nullptr, name, &p.Privileges[0].Luid) && AdjustTokenPrivileges(t, FALSE, &p, 0, nullptr, nullptr) && GetLastError() == ERROR_SUCCESS;
}

bool dropFileCache() {
    using Fn = NTSTATUS(NTAPI*)(ULONG, void*, ULONG);
    const auto set = reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtSetSystemInformation")));
    if (!set || !enablePrivilege(L"SeProfileSingleProcessPrivilege")) return false;
    constexpr ULONG kMemoryList = 80;
    int purgeStandby = 4;
    return set(kMemoryList, &purgeStandby, sizeof purgeStandby) >= 0;
}

}  // namespace

MemoryStatus memoryStatus() {
    MemoryStatus s;
    PERFORMANCE_INFORMATION p{sizeof p};
    if (!GetPerformanceInfo(&p, sizeof p)) return s;
    const uint64_t page = p.PageSize;
    s.total = p.PhysicalTotal * page;
    s.available = p.PhysicalAvailable * page;
    s.committed = p.CommitTotal * page;
    s.commitLimit = p.CommitLimit * page;
    return s;
}

std::vector<AppMemory> MemorySampler::sample() {
    std::set<uint32_t> windows;
    appWindows([&](HWND, uint32_t pid) {
        windows.insert(pid);
        return TRUE;
    });
    DWORD session = 0;
    ProcessIdToSessionId(GetCurrentProcessId(), &session);
    std::vector<ProcessInfo> list;
    std::map<uint32_t, Known> seen;
    for (auto& r : listProcesses()) {
        Known k;
        // Process ids are reused, so the start time has to match as well.
        if (const auto it = processes_.find(r.pid); it != processes_.end() && it->second.started == r.started) {
            k = std::move(it->second);
        } else {
            k = {imagePath(r.pid), r.image, r.started};
            if (!k.path.empty()) {
                const auto [name, fresh] = names_.try_emplace(k.path);
                if (fresh) name->second = description(k.path);
                if (!name->second.empty()) k.name = name->second;
            }
        }
        list.push_back({r.pid, k.path, k.name, r.bytes, windows.contains(r.pid), r.session == session});
        seen[r.pid] = std::move(k);
    }
    processes_.swap(seen);
    wchar_t dir[MAX_PATH];
    const UINT n = GetWindowsDirectoryW(dir, MAX_PATH);
    return groupByApp(list, {dir, n}, GetCurrentProcessId());
}

uint32_t lastUsedProcess() {
    uint32_t found = 0;
    appWindows([&](HWND h, uint32_t pid) {  // front to back
        if (pid == GetCurrentProcessId() || IsIconic(h)) return TRUE;
        found = pid;
        return FALSE;
    });
    return found;
}

bool trimProcess(uint32_t pid) {
    Handle p(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_SET_QUOTA, FALSE, pid));
    return p && EmptyWorkingSet(p.h);
}

FreeResult freeMemory(const std::vector<AppMemory>& apps, uint32_t leaveAlone, bool dropCache) {
    FreeResult r;
    r.before = memoryStatus().available;
    for (const auto& a : apps) {
        if (!a.trimmable || std::find(a.pids.begin(), a.pids.end(), leaveAlone) != a.pids.end()) continue;
        for (const uint32_t pid : a.pids) r.trimmed += trimProcess(pid);
    }
    if (dropCache) r.cache = dropFileCache();
    Sleep(1500);  // programs in use take part of it back at once; count only what stays
    r.after = memoryStatus().available;
    return r;
}

bool askToClose(const std::vector<uint32_t>& pids) {
    bool sent = false;
    appWindows([&](HWND h, uint32_t pid) {
        if (std::find(pids.begin(), pids.end(), pid) != pids.end()) sent |= PostMessageW(h, WM_CLOSE, 0, 0) != 0;
        return TRUE;
    });
    return sent;
}

}  // namespace dilim
