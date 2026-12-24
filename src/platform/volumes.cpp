#include "volumes.h"

#include <winioctl.h>

namespace dilim {

std::wstring extendedPath(std::wstring_view p) {
    if (p.starts_with(L"\\\\")) return std::wstring(p);
    return L"\\\\?\\" + std::wstring(p);
}

static bool hasSeekPenalty(wchar_t letter) {
    const wchar_t dev[] = {L'\\', L'\\', L'.', L'\\', letter, L':', 0};
    Handle h(CreateFileW(dev, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr));
    if (!h) return false;
    STORAGE_PROPERTY_QUERY q{};
    q.PropertyId = StorageDeviceSeekPenaltyProperty;
    q.QueryType = PropertyStandardQuery;
    DEVICE_SEEK_PENALTY_DESCRIPTOR d{};
    DWORD got = 0;
    return DeviceIoControl(h.h, IOCTL_STORAGE_QUERY_PROPERTY, &q, sizeof q, &d, sizeof d, &got, nullptr) && d.IncursSeekPenalty;
}

Volume describeVolume(const std::wstring& path) {
    Volume v;
    wchar_t root[MAX_PATH] = {};
    if (!GetVolumePathNameW(path.c_str(), root, MAX_PATH)) return v;
    v.root = root;
    wchar_t label[MAX_PATH] = {}, fs[64] = {};
    if (GetVolumeInformationW(root, label, MAX_PATH, reinterpret_cast<DWORD*>(&v.serial), nullptr, nullptr, fs, 64)) {
        v.label = label;
        v.fileSystem = fs;
    }
    ULARGE_INTEGER avail, total, free;
    if (GetDiskFreeSpaceExW(root, &avail, &total, &free)) {
        v.total = total.QuadPart;
        v.free = free.QuadPart;
    }
    v.removable = GetDriveTypeW(root) == DRIVE_REMOVABLE;
    if (v.root.size() == 3) v.rotational = hasSeekPenalty(v.root[0]);
    return v;
}

std::vector<Volume> listVolumes() {
    std::vector<Volume> out;
    DWORD oldMode = 0;
    SetThreadErrorMode(SEM_FAILCRITICALERRORS, &oldMode);  // no "insert a disk" pop-ups
    const DWORD mask = GetLogicalDrives();
    for (int i = 0; i < 26; ++i) {
        if (!(mask & (1u << i))) continue;
        const std::wstring root = {static_cast<wchar_t>(L'A' + i), L':', L'\\'};
        const UINT type = GetDriveTypeW(root.c_str());
        if (type != DRIVE_FIXED && type != DRIVE_REMOVABLE) continue;
        Volume v = describeVolume(root);
        if (v.total) out.push_back(std::move(v));
    }
    SetThreadErrorMode(oldMode, nullptr);
    return out;
}

bool isElevated() {
    HANDLE t;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &t)) return false;
    Handle token(t);
    TOKEN_ELEVATION e{};
    DWORD got;
    return GetTokenInformation(token.h, TokenElevation, &e, sizeof e, &got) && e.TokenIsElevated;
}

}  // namespace dilim
