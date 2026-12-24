#include "mover.h"

#include <objbase.h>
#include <winioctl.h>

#include <algorithm>
#include <filesystem>

#include "../core/scanflags.h"
#include "../core/text.h"
#include "registry.h"
#include "volumes.h"

namespace dilim {
namespace {

constexpr DWORD kNotLocal = FILE_ATTRIBUTE_OFFLINE | FILE_ATTRIBUTE_RECALL_ON_OPEN | FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS;

struct Part {
    std::wstring path;  // below the item, empty for the item itself
    DWORD attributes;
    FILETIME created, written;
    uint64_t size;
    bool folder() const { return attributes & FILE_ATTRIBUTE_DIRECTORY; }
    bool operator==(const Part& o) const {
        // The time of a folder changes by merely looking at it with Explorer.
        return path == o.path && folder() == o.folder() && size == o.size && (folder() || CompareFileTime(&written, &o.written) == 0);
    }
};

// Everything inside the item, folders before their contents.
S list(const std::wstring& root, std::vector<Part>& out) {
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (!GetFileAttributesExW(extendedPath(root).c_str(), GetFileExInfoStandard, &a)) return S::WhyInUse;
    const auto sizeOf = [](DWORD high, DWORD low, DWORD attributes) { return attributes & FILE_ATTRIBUTE_DIRECTORY ? 0 : (uint64_t(high) << 32) | low; };
    out = {{L"", a.dwFileAttributes, a.ftCreationTime, a.ftLastWriteTime, sizeOf(a.nFileSizeHigh, a.nFileSizeLow, a.dwFileAttributes)}};
    if (a.dwFileAttributes & kNotLocal) return S::WhyCloud;
    for (size_t i = 0; i < out.size(); ++i) {
        if (!out[i].folder()) continue;
        const std::wstring dir = out[i].path;
        WIN32_FIND_DATAW d;
        const HANDLE h = FindFirstFileExW((extendedPath(root) + dir + L"\\*").c_str(), FindExInfoBasic, &d, FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
        if (h == INVALID_HANDLE_VALUE) return S::WhyInUse;
        S why = S::Count;
        do {
            const std::wstring_view name = d.cFileName;
            if (name == L"." || name == L"..") continue;
            if ((d.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && (flagsFromReparseTag(d.dwReserved0) & kLink)) why = S::WhyHasLinks;
            else if (d.dwFileAttributes & kNotLocal) why = S::WhyCloud;
            out.push_back({dir + L"\\" + d.cFileName, d.dwFileAttributes, d.ftCreationTime, d.ftLastWriteTime, sizeOf(d.nFileSizeHigh, d.nFileSizeLow, d.dwFileAttributes)});
        } while (why == S::Count && FindNextFileW(h, &d));
        const DWORD error = GetLastError();
        FindClose(h);
        if (why != S::Count) return why;
        if (error != ERROR_NO_MORE_FILES) return S::WhyInUse;
    }
    return S::Count;
}

DWORD CALLBACK onCopy(LARGE_INTEGER, LARGE_INTEGER done, LARGE_INTEGER, LARGE_INTEGER, DWORD, DWORD, HANDLE, HANDLE, LPVOID data) {
    auto& [progress, before] = *static_cast<std::pair<MoveProgress*, uint64_t>*>(data);
    progress->done = before + uint64_t(done.QuadPart);
    return progress->cancel ? PROGRESS_CANCEL : PROGRESS_CONTINUE;
}

struct Pages {  // page-aligned, as unbuffered reading demands
    static constexpr DWORD kSize = 1u << 20;
    void* p = VirtualAlloc(nullptr, kSize, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    ~Pages() {
        if (p) VirtualFree(p, 0, MEM_RELEASE);
    }
};

// Reads the copy back from the disk itself, not from the file cache.
S compareFiles(const std::wstring& original, const std::wstring& copy, uint64_t size, Pages& a, Pages& b, MoveProgress& progress) {
    if (const Handle flush(CreateFileW(extendedPath(copy).c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr)); flush) FlushFileBuffers(flush.h);
    const Handle x(CreateFileW(extendedPath(original).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr));
    if (!x) return S::WhyInUse;  // somebody is writing to it
    const Handle y(CreateFileW(extendedPath(copy).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_NO_BUFFERING | FILE_FLAG_SEQUENTIAL_SCAN, nullptr));
    if (!y || !a.p || !b.p) return S::WhyCopyFailed;
    uint64_t at = 0;
    for (;;) {
        if (progress.cancel) return S::WhyCancelled;
        DWORD n = 0, m = 0;
        if (!ReadFile(x.h, a.p, Pages::kSize, &n, nullptr) || !ReadFile(y.h, b.p, Pages::kSize, &m, nullptr)) return S::WhyCopyFailed;
        if (n != m || std::memcmp(a.p, b.p, n) != 0) return S::WhyCopyFailed;
        if (n == 0) return at == size ? S::Count : S::WhyChanged;
        at += n;
        progress.done += n;
    }
}

bool stamp(const std::wstring& folder, const Part& p) {
    const Handle h(CreateFileW(extendedPath(folder).c_str(), FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr));
    return h && SetFileTime(h.h, &p.created, nullptr, &p.written);
}

bool samePlace(const std::wstring& folder) {  // no link on the way
    const Handle h(CreateFileW(extendedPath(folder).c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr));
    std::wstring real(32768, L'\0');
    if (!h) return false;
    real.resize(GetFinalPathNameByHandleW(h.h, real.data(), DWORD(real.size()), FILE_NAME_NORMALIZED | VOLUME_NAME_DOS));
    return equalsIgnoreCase(real, extendedPath(folder));
}

bool makeJunction(const std::wstring& at, const std::wstring& target) {
    if (!CreateDirectoryW(extendedPath(at).c_str(), nullptr)) return false;
    const std::wstring substitute = L"\\??\\" + target;
    struct Header {
        DWORD tag;
        WORD length, reserved, substituteAt, substituteBytes, printAt, printBytes;
    } h{IO_REPARSE_TAG_MOUNT_POINT, 0, 0, 0, WORD(substitute.size() * 2), WORD(substitute.size() * 2 + 2), WORD(target.size() * 2)};
    h.length = WORD(8 + h.substituteBytes + 2 + h.printBytes + 2);
    std::vector<uint8_t> data(8 + h.length);
    std::memcpy(data.data(), &h, sizeof h);
    std::memcpy(data.data() + sizeof h, substitute.c_str(), h.substituteBytes + 2u);
    std::memcpy(data.data() + sizeof h + h.printAt, target.c_str(), h.printBytes + 2u);
    bool ok = false;
    {
        const Handle d(CreateFileW(extendedPath(at).c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
        DWORD got = 0;
        ok = d && DeviceIoControl(d.h, FSCTL_SET_REPARSE_POINT, data.data(), DWORD(data.size()), nullptr, 0, &got, nullptr);
    }
    if (!ok) RemoveDirectoryW(extendedPath(at).c_str());
    return ok;
}

// Removes what this move created itself when it does not work out.
class Undo {
public:
    ~Undo() {
        std::error_code e;
        if (!copy.empty()) std::filesystem::remove_all(extendedPath(copy), e);  // does not follow links
        for (auto d = folders.rbegin(); d != folders.rend(); ++d) RemoveDirectoryW(extendedPath(*d).c_str());  // only when empty
    }
    void keep() { copy.clear(), folders.clear(); }
    std::wstring copy;
    std::vector<std::wstring> folders;
};

bool makeParents(const std::wstring& folder, Undo& undo) {
    if (GetFileAttributesW(extendedPath(folder).c_str()) != INVALID_FILE_ATTRIBUTES) return true;
    if (folder.size() <= 3 || !makeParents(std::wstring(parentPath(folder)), undo)) return false;
    if (!CreateDirectoryW(extendedPath(folder).c_str(), nullptr)) return false;
    undo.folders.push_back(folder);
    return true;
}

}  // namespace

std::wstring moveTarget(std::wstring_view from, const KnownPaths& known, std::wstring_view root) {
    std::wstring_view rest = from.substr(std::min<size_t>(3, from.size()));
    if (!known.profile.empty() && from.size() > known.profile.size() && isSameOrUnder(from, known.profile)) rest = from.substr(known.profile.size() + 1);
    return joinPath(root, rest);
}

std::optional<uint64_t> binCapacity(const std::wstring& root) {
    wchar_t volume[64];
    if (!GetVolumeNameForVolumeMountPointW(root.c_str(), volume, 64)) return {};
    const std::wstring_view v = volume;
    const size_t a = v.find(L'{'), b = v.find(L'}');
    if (a == v.npos || b == v.npos) return {};
    const Key k(HKEY_CURRENT_USER, (L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\BitBucket\\Volume\\" + std::wstring(v.substr(a, b - a + 1))).c_str());
    if (!k) return {};
    if (k.number(L"NukeOnDelete")) return 0;
    const uint64_t megabytes = k.number(L"MaxCapacity");
    return megabytes ? std::optional(megabytes << 20) : std::nullopt;
}

MoveResult moveItem(const MoveItem& item, const Protection& protection, const MoveOptions& options, MoveProgress& progress) {
    const auto no = [](S why) { return MoveResult{why, false, {}}; };
    progress.stage = MoveStage::Copying;
    progress.done = progress.total = 0;

    // --- may this be moved at all? ---
    const DeleteItem original{item.from, item.folder, item.size, item.mtime, {}};
    const DeleteOptions deleting{options.permanent, options.onlyUnder, options.owner};
    if (const S why = precheck(original, protection, deleting); why != S::Count) return no(why);
    if (protection.inOneDrive(item.from) || protection.inOneDrive(item.to)) return no(S::WhyOneDrive);
    if (const S why = protection.check(item.to); why != S::Count) return no(why);
    if (!options.onlyUnder.empty() && !isSameOrUnder(item.to, options.onlyUnder)) return no(S::WhyProtected);
    if (isSameOrUnder(item.to, item.from) || isSameOrUnder(item.from, item.to)) return no(S::WhyExists);
    if (GetFileAttributesW(extendedPath(item.to).c_str()) != INVALID_FILE_ATTRIBUTES) return no(S::WhyExists);

    std::vector<Part> parts;
    if (const S why = list(item.from, parts); why != S::Count) return no(why);
    uint64_t bytes = 0;
    for (const auto& p : parts) bytes += p.size;
    progress.total = bytes * 2;

    Undo undo;
    const std::wstring parent(parentPath(item.to));
    if (!makeParents(parent, undo)) return no(S::WhyCopyFailed);
    if (!samePlace(parent)) return no(S::WhyLink);
    wchar_t volume[MAX_PATH], system[32] = {};
    ULARGE_INTEGER free{}, size{};
    if (!GetVolumePathNameW(parent.c_str(), volume, MAX_PATH) || !GetVolumeInformationW(volume, nullptr, 0, nullptr, nullptr, nullptr, system, 32) ||
        !GetDiskFreeSpaceExW(parent.c_str(), &free, &size, nullptr))
        return no(S::WhyCopyFailed);
    // Other file systems would silently drop attached data and long names.
    if (std::wstring_view(system) != L"NTFS" && std::wstring_view(system) != L"ReFS") return no(S::WhyNotNtfs);
    const uint64_t reserve = std::min<uint64_t>(1ull << 30, size.QuadPart / 100);  // never fill a disk to the brim
    if (free.QuadPart < bytes + reserve) return no(S::WhyNoSpace);

    // --- copy ---
    std::wstring copy = item.to + L".dilim-moving";
    for (int n = 2; GetFileAttributesW(extendedPath(copy).c_str()) != INVALID_FILE_ATTRIBUTES; ++n) copy = item.to + L".dilim-moving-" + std::to_wstring(n);
    undo.copy = copy;
    std::pair<MoveProgress*, uint64_t> report{&progress, 0};
    for (const auto& p : parts) {
        if (progress.cancel) return no(S::WhyCancelled);
        if (p.folder()) {
            if (!CreateDirectoryW((extendedPath(copy) + p.path).c_str(), nullptr)) return no(S::WhyCopyFailed);
            continue;
        }
        if (!CopyFileExW((extendedPath(item.from) + p.path).c_str(), (extendedPath(copy) + p.path).c_str(), onCopy, &report, nullptr, COPY_FILE_FAIL_IF_EXISTS)) {
            const DWORD e = GetLastError();
            return no(e == ERROR_REQUEST_ABORTED ? S::WhyCancelled : e == ERROR_SHARING_VIOLATION || e == ERROR_LOCK_VIOLATION || e == ERROR_ACCESS_DENIED ? S::WhyInUse : S::WhyCopyFailed);
        }
        report.second += p.size;
        progress.done = report.second;
    }

    // --- compare ---
    progress.stage = MoveStage::Comparing;
    {
        Pages a, b;
        for (const auto& p : parts)
            if (!p.folder())
                if (const S why = compareFiles(item.from + p.path, copy + p.path, p.size, a, b, progress); why != S::Count) return no(why);
    }
    for (auto p = parts.rbegin(); p != parts.rend(); ++p) {
        if (!p->folder()) continue;
        stamp(copy + p->path, *p);
        if (const DWORD keep = p->attributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_READONLY)) SetFileAttributesW((extendedPath(copy) + p->path).c_str(), keep);
    }

    // --- replace ---
    if (progress.cancel) return no(S::WhyCancelled);
    progress.stage = MoveStage::Finishing;
    const auto unchanged = [&](const std::wstring& where) {
        std::vector<Part> now;
        if (list(where, now) != S::Count) return false;
        const auto order = [](const Part& x, const Part& y) { return x.path < y.path; };
        std::vector<Part> then = parts;
        std::sort(now.begin(), now.end(), order);
        std::sort(then.begin(), then.end(), order);
        return now == then;
    };
    if (!unchanged(item.from)) return no(S::WhyChanged);
    if (!MoveFileExW(extendedPath(copy).c_str(), extendedPath(item.to).c_str(), 0)) return no(S::WhyCopyFailed);
    undo.copy = item.to;

    MoveResult r;
    if (!options.permanent) {
        if (const S why = deleteItems({original}, protection, deleting).front(); why != S::Count) return no(why);
        undo.keep();
        r.linked = item.folder && options.leaveLink && makeJunction(item.from, item.to);
        return r;
    }
    // Renaming fails as long as any program has something in there open, so
    // the original is either replaced as a whole or not at all.
    const std::wstring aside = item.from + L".dilim-old";
    if (!MoveFileExW(extendedPath(item.from).c_str(), extendedPath(aside).c_str(), 0)) return no(S::WhyInUse);
    if (!unchanged(aside)) {
        if (!MoveFileExW(extendedPath(aside).c_str(), extendedPath(item.from).c_str(), 0)) {
            undo.keep();  // both versions stay, nothing is lost
            r.leftover = aside;
            return r;
        }
        return no(S::WhyChanged);
    }
    undo.keep();
    r.linked = item.folder && options.leaveLink && makeJunction(item.from, item.to);
    if (deleteItems({{aside, item.folder, item.size, item.mtime, {}}}, protection, deleting).front() != S::Count) r.leftover = aside;
    return r;
}

}  // namespace dilim
