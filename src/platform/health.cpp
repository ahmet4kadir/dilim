#include "health.h"

#include <winioctl.h>
#include <nvme.h>

#include <algorithm>

#include "../core/text.h"
#include "volumes.h"

namespace dilim {
namespace {

Handle openDevice(const std::wstring& name) {
    return Handle(CreateFileW(name.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr));
}

std::vector<uint8_t> ask(HANDLE h, DWORD code, const void* in, DWORD inSize, DWORD outSize) {
    std::vector<uint8_t> out(outSize);
    DWORD got = 0;
    if (!DeviceIoControl(h, code, const_cast<void*>(in), inSize, out.data(), outSize, &got, nullptr)) got = 0;
    out.resize(got);
    return out;
}

std::wstring text(const std::vector<uint8_t>& d, DWORD at) {
    std::string s;
    for (; at && at < d.size() && d[at]; ++at) s += d[at] >= 32 && d[at] < 127 ? char(d[at]) : ' ';
    const size_t a = s.find_first_not_of(' '), b = s.find_last_not_of(' ');
    return a == std::string::npos ? std::wstring() : toWide(s.substr(a, b - a + 1));
}

bool readNvme(HANDLE h, DiskHealth& d) {
    for (const auto property : {StorageDeviceProtocolSpecificProperty, StorageAdapterProtocolSpecificProperty}) {
        struct {
            STORAGE_PROPERTY_ID id;
            STORAGE_QUERY_TYPE type;
            STORAGE_PROTOCOL_SPECIFIC_DATA data;
            uint8_t log[512];
        } q{};
        static_assert(offsetof(decltype(q), data) == offsetof(STORAGE_PROPERTY_QUERY, AdditionalParameters));
        q.id = property;
        q.type = PropertyStandardQuery;
        q.data.ProtocolType = ProtocolTypeNvme;
        q.data.DataType = NVMeDataTypeLogPage;
        q.data.ProtocolDataRequestValue = NVME_LOG_PAGE_HEALTH_INFO;
        q.data.ProtocolDataOffset = sizeof q.data;
        q.data.ProtocolDataLength = sizeof q.log;
        const auto out = ask(h, IOCTL_STORAGE_QUERY_PROPERTY, &q, sizeof q, sizeof q);
        constexpr size_t at = offsetof(STORAGE_PROTOCOL_DATA_DESCRIPTOR, ProtocolSpecificData);
        if (out.size() < at + sizeof q.data) continue;
        STORAGE_PROTOCOL_SPECIFIC_DATA answer;
        std::memcpy(&answer, out.data() + at, sizeof answer);
        if (answer.ProtocolDataLength < 512 || answer.ProtocolDataOffset > out.size() || out.size() - answer.ProtocolDataOffset < at + 512) continue;
        if (parseNvme({out.data() + at + answer.ProtocolDataOffset, 512}, d)) return true;
    }
    return false;
}

bool readAta(HANDLE h, DiskHealth& d) {
    // The prediction request carries the disk's whole SMART table along.
    const auto out = ask(h, IOCTL_STORAGE_PREDICT_FAILURE, nullptr, 0, sizeof(STORAGE_PREDICT_FAILURE));
    if (out.size() < sizeof(STORAGE_PREDICT_FAILURE)) return false;
    STORAGE_PREDICT_FAILURE p;
    std::memcpy(&p, out.data(), sizeof p);
    if (!parseAta({p.VendorSpecific, sizeof p.VendorSpecific}, d) && !p.PredictFailure) return false;
    d.failing |= p.PredictFailure != 0;
    return d.readable = true;
}

}  // namespace

std::vector<DiskHealth> readDisks() {
    std::vector<DiskHealth> disks;
    for (uint32_t n = 0; n < 32; ++n) {
        const Handle h = openDevice(L"\\\\.\\PhysicalDrive" + std::to_wstring(n));
        if (!h) continue;
        DiskHealth d;
        d.number = n;
        const auto geometry = ask(h.h, IOCTL_DISK_GET_DRIVE_GEOMETRY_EX, nullptr, 0, 256);
        if (geometry.size() < sizeof(DISK_GEOMETRY) + 8) continue;  // an empty card reader
        std::memcpy(&d.size, geometry.data() + offsetof(DISK_GEOMETRY_EX, DiskSize), 8);

        STORAGE_PROPERTY_QUERY q{StorageDeviceProperty, PropertyStandardQuery, {}};
        const auto about = ask(h.h, IOCTL_STORAGE_QUERY_PROPERTY, &q, sizeof q, 2048);
        STORAGE_BUS_TYPE bus = BusTypeUnknown;
        if (about.size() >= offsetof(STORAGE_DEVICE_DESCRIPTOR, RawDeviceProperties)) {
            STORAGE_DEVICE_DESCRIPTOR s;
            std::memcpy(&s, about.data(), offsetof(STORAGE_DEVICE_DESCRIPTOR, RawDeviceProperties));
            bus = s.BusType;
            const std::wstring vendor = text(about, s.VendorIdOffset), product = text(about, s.ProductIdOffset);
            d.model = vendor.empty() || startsWithIgnoreCase(product, vendor) || equalsIgnoreCase(vendor, L"NVMe") || equalsIgnoreCase(vendor, L"ATA") ? product : vendor + L" " + product;
        }
        q.PropertyId = StorageDeviceSeekPenaltyProperty;
        const auto seek = ask(h.h, IOCTL_STORAGE_QUERY_PROPERTY, &q, sizeof q, sizeof(DEVICE_SEEK_PENALTY_DESCRIPTOR));
        d.rotational = seek.size() >= sizeof(DEVICE_SEEK_PENALTY_DESCRIPTOR) && seek[offsetof(DEVICE_SEEK_PENALTY_DESCRIPTOR, IncursSeekPenalty)];

        if (bus == BusTypeNvme) readNvme(h.h, d);
        else if (!readAta(h.h, d)) readNvme(h.h, d);  // NVMe behind a RAID or USB driver
        disks.push_back(std::move(d));
    }
    const DWORD drives = GetLogicalDrives();
    for (int i = 0; i < 26; ++i) {
        const wchar_t letter = wchar_t(L'A' + i);
        const std::wstring root{letter, L':', L'\\'};
        if (!(drives & (1u << i)) || (GetDriveTypeW(root.c_str()) != DRIVE_FIXED && GetDriveTypeW(root.c_str()) != DRIVE_REMOVABLE)) continue;
        const Handle v = openDevice(std::wstring(L"\\\\.\\") + letter + L":");
        if (!v) continue;
        const auto out = ask(v.h, IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS, nullptr, 0, 1024);
        if (out.size() < sizeof(VOLUME_DISK_EXTENTS)) continue;
        DWORD count;
        std::memcpy(&count, out.data(), sizeof count);
        for (DWORD e = 0; e < count && offsetof(VOLUME_DISK_EXTENTS, Extents) + (e + 1) * sizeof(DISK_EXTENT) <= out.size(); ++e) {
            DISK_EXTENT x;
            std::memcpy(&x, out.data() + offsetof(VOLUME_DISK_EXTENTS, Extents) + e * sizeof x, sizeof x);
            for (auto& d : disks)
                if (d.number == x.DiskNumber && d.letters.find(letter) == std::wstring::npos) d.letters += (d.letters.empty() ? L"" : L" ") + std::wstring{letter, L':'};
        }
    }
    return disks;
}

}  // namespace dilim
