// Fast scan: reads the NTFS master file table straight from the volume.
// Needs administrator rights; the volume is opened read-only.
#include "../core/common.h"

#include <winioctl.h>

#include <algorithm>

#include "../core/ntfs.h"
#include "scanner.h"

namespace atlas::detail {
namespace {

bool readAt(HANDLE volume, uint64_t offset, void* buffer, DWORD size) {
    LARGE_INTEGER pos;
    pos.QuadPart = static_cast<LONGLONG>(offset);
    DWORD got = 0;
    return SetFilePointerEx(volume, pos, nullptr, FILE_BEGIN) && ReadFile(volume, buffer, size, &got, nullptr) && got == size;
}

uint64_t clusterCount(const std::vector<ntfs::Run>& runs) {
    uint64_t n = 0;
    for (const auto& r : runs) n += r.length;
    return n;
}

// Asks the file system for the location of $MFT. Used when the table is so
// fragmented that its own first record does not list every piece.
std::vector<ntfs::Run> queryMftExtents(const Volume& v) {
    std::vector<ntfs::Run> runs;
    Handle f(CreateFileW((L"\\\\?\\" + v.root + L"$MFT").c_str(), FILE_READ_ATTRIBUTES | SYNCHRONIZE,
                         FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr));
    if (!f) return runs;
    STARTING_VCN_INPUT_BUFFER in{};
    alignas(8) uint8_t out[16 * 1024];
    for (;;) {
        DWORD got = 0;
        const BOOL ok = DeviceIoControl(f.h, FSCTL_GET_RETRIEVAL_POINTERS, &in, sizeof in, out, sizeof out, &got, nullptr);
        if (!ok && GetLastError() != ERROR_MORE_DATA) return {};
        const auto& r = *reinterpret_cast<const RETRIEVAL_POINTERS_BUFFER*>(out);
        int64_t vcn = r.StartingVcn.QuadPart;
        for (DWORD i = 0; i < r.ExtentCount; ++i) {
            const int64_t next = r.Extents[i].NextVcn.QuadPart;
            runs.push_back({static_cast<uint64_t>(vcn), static_cast<uint64_t>(next - vcn), r.Extents[i].Lcn.QuadPart});
            vcn = next;
        }
        if (ok) return runs;
        in.StartingVcn.QuadPart = vcn;
    }
}

}  // namespace

bool scanMft(const Volume& v, FileTree& tree, ScanProgress& progress, std::wstring& error) {
    const std::wstring device = L"\\\\.\\" + v.root.substr(0, 2);
    Handle volume(CreateFileW(device.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr));
    if (!volume) {
        error = L"open volume: " + std::to_wstring(GetLastError());
        return false;
    }
    NTFS_VOLUME_DATA_BUFFER info{};
    DWORD got = 0;
    if (!DeviceIoControl(volume.h, FSCTL_GET_NTFS_VOLUME_DATA, nullptr, 0, &info, sizeof info, &got, nullptr)) {
        error = L"NTFS volume data: " + std::to_wstring(GetLastError());
        return false;
    }
    const uint32_t cluster = info.BytesPerCluster, recordSize = info.BytesPerFileRecordSegment, sector = info.BytesPerSector;
    if (!cluster || recordSize < 512 || recordSize > 65536 || !sector) {
        error = L"unexpected NTFS geometry";
        return false;
    }
    const uint64_t mftBytes = static_cast<uint64_t>(info.MftValidDataLength.QuadPart);

    // Record 0 describes the table itself.
    const DWORD firstRead = std::max({recordSize, cluster, 4096u});
    std::vector<uint8_t> first(firstRead);
    ntfs::Record self;
    if (!readAt(volume.h, static_cast<uint64_t>(info.MftStartLcn.QuadPart) * cluster, first.data(), firstRead) ||
        !ntfs::applyFixups({first.data(), recordSize}, sector) || !ntfs::parseRecord({first.data(), recordSize}, self, true)) {
        error = L"cannot read the first MFT record";
        return false;
    }
    std::vector<ntfs::Run> runs = std::move(self.dataRuns);
    if (clusterCount(runs) * cluster < mftBytes) runs = queryMftExtents(v);
    if (clusterCount(runs) * cluster < mftBytes) {
        error = L"MFT extents are incomplete";
        return false;
    }

    const uint64_t total = mftBytes / recordSize;
    ntfs::Assembler assembler(static_cast<size_t>(total));
    constexpr size_t kChunk = 1u << 20;
    const size_t carryMax = recordSize;
    std::vector<uint8_t> buffer(kChunk + carryMax);
    size_t carry = 0;  // bytes of a record split between two extents
    uint64_t number = 0;
    ntfs::Record rec;
    for (const auto& run : runs) {
        if (run.lcn < 0) {
            error = L"sparse MFT extent";
            return false;
        }
        uint64_t left = run.length * cluster, at = static_cast<uint64_t>(run.lcn) * cluster;
        while (left && number < total) {
            if (progress.cancel) return false;
            const DWORD want = static_cast<DWORD>(std::min<uint64_t>(left, kChunk));
            if (!readAt(volume.h, at, buffer.data() + carry, want)) {
                error = L"read error in the MFT: " + std::to_wstring(GetLastError());
                return false;
            }
            at += want;
            left -= want;
            const size_t have = carry + want;
            size_t pos = 0;
            uint64_t files = 0, folders = 0, bytes = 0;
            for (; pos + recordSize <= have && number < total; pos += recordSize, ++number) {
                const std::span<uint8_t> raw(buffer.data() + pos, recordSize);
                if (!ntfs::applyFixups(raw, sector) || !ntfs::parseRecord(raw, rec) || !rec.inUse) continue;
                if (number == 8) rec.alloc = rec.size = 0;  // $BadClus spans the whole volume on paper
                assembler.add(number, rec);
                if (!rec.base) (rec.directory ? folders : files)++;
                bytes += rec.alloc;
            }
            carry = have - pos;
            std::memmove(buffer.data(), buffer.data() + pos, carry);
            progress.files += files;
            progress.folders += folders;
            progress.bytes += bytes;
        }
    }
    if (number < total) {
        error = L"MFT ended early";
        return false;
    }
    std::vector<uint8_t>().swap(buffer);
    if (assembler.build(tree) == 0) {
        error = L"no files found in the MFT";
        return false;
    }
    return true;
}

}  // namespace atlas::detail
