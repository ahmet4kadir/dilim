#include "duplicates.h"

#include <bcrypt.h>

#include <array>
#include <map>

#include "../core/scanflags.h"
#include "volumes.h"

namespace atlas {
namespace {

using Digest = std::array<uint8_t, 32>;
constexpr uint64_t kEdge = 64 * 1024;
constexpr DWORD kChunk = 1u << 20;

class Hasher {
public:
    explicit Hasher(DuplicateProgress& p) : progress_(p), buffer_(kChunk) {}

    // Hashes the first and last 64 KB, or everything when `full`.
    bool hash(const std::wstring& path, uint64_t size, bool full, Digest& out) {
        // Without the right to keep the access date intact the file is
        // skipped: this program must not disturb the evidence it relies on.
        Handle f(CreateFileW(extendedPath(path).c_str(), FILE_READ_DATA | FILE_READ_ATTRIBUTES | FILE_WRITE_ATTRIBUTES | SYNCHRONIZE,
                             FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                             FILE_FLAG_OPEN_NO_RECALL | FILE_FLAG_OPEN_REPARSE_POINT | (full ? FILE_FLAG_SEQUENTIAL_SCAN : 0), nullptr));
        if (!f) return false;
        FILE_BASIC_INFO basic;
        LARGE_INTEGER now;
        if (!GetFileInformationByHandleEx(f.h, FileBasicInfo, &basic, sizeof basic) || !GetFileSizeEx(f.h, &now)) return false;
        if (basic.FileAttributes & (kAttrOffline | kAttrRecallOnOpen | kAttrRecallOnDataAccess)) return false;
        if (static_cast<uint64_t>(now.QuadPart) != size) return false;
        const FILETIME keep{0xFFFFFFFF, 0xFFFFFFFF};  // "do not update through this handle"
        if (!SetFileTime(f.h, nullptr, &keep, nullptr)) return false;

        BCRYPT_HASH_HANDLE h = nullptr;
        if (BCryptCreateHash(BCRYPT_SHA256_ALG_HANDLE, &h, nullptr, 0, nullptr, 0, 0) != 0) return false;
        bool ok = full || size <= 2 * kEdge ? feed(f.h, h, 0, size) : feed(f.h, h, 0, kEdge) && feed(f.h, h, size - kEdge, kEdge);
        ok = ok && BCryptFinishHash(h, out.data(), static_cast<ULONG>(out.size()), 0) == 0;
        BCryptDestroyHash(h);
        return ok;
    }

private:
    bool feed(HANDLE f, BCRYPT_HASH_HANDLE h, uint64_t at, uint64_t length) {
        LARGE_INTEGER pos;
        pos.QuadPart = static_cast<LONGLONG>(at);
        if (!SetFilePointerEx(f, pos, nullptr, FILE_BEGIN)) return false;
        while (length) {
            if (progress_.cancel) return false;
            DWORD got = 0;
            const DWORD want = static_cast<DWORD>(std::min<uint64_t>(length, kChunk));
            if (!ReadFile(f, buffer_.data(), want, &got, nullptr) || got != want) return false;
            if (BCryptHashData(h, buffer_.data(), got, 0) != 0) return false;
            length -= got;
            progress_.bytesRead += got;
        }
        return true;
    }
    DuplicateProgress& progress_;
    std::vector<uint8_t> buffer_;
};

}  // namespace

std::vector<std::vector<NodeRef>> confirmDuplicates(const Forest& forest, const std::vector<std::vector<NodeRef>>& candidates, bool gentle,
                                                    DuplicateProgress& progress) {
    // Background mode also lowers disk priority, so other programs go first.
    const bool background = gentle && SetThreadPriority(GetCurrentThread(), THREAD_MODE_BACKGROUND_BEGIN);
    std::vector<std::vector<NodeRef>> out;
    Hasher hasher(progress);
    const auto split = [&](const std::vector<NodeRef>& files, bool full) {
        std::map<Digest, std::vector<NodeRef>> sets;
        for (const auto& r : files) {
            if (progress.cancel) break;
            const auto& t = *forest[r.tree];
            Digest d;
            if (hasher.hash(t.path(r.node), t.node(r.node).size, full, d)) sets[d].push_back(r);
        }
        std::vector<std::vector<NodeRef>> v;
        for (auto& [_, s] : sets)
            if (s.size() > 1) v.push_back(std::move(s));
        return v;
    };
    for (const auto& group : candidates) {
        if (progress.cancel) break;
        const uint64_t size = forest[group.front().tree]->node(group.front().node).size;
        for (auto& maybe : split(group, false)) {
            if (size <= 2 * kEdge) out.push_back(std::move(maybe));
            else
                for (auto& sure : split(maybe, true)) out.push_back(std::move(sure));
        }
    }
    if (progress.cancel) out.clear();
    if (background) SetThreadPriority(GetCurrentThread(), THREAD_MODE_BACKGROUND_END);
    return out;
}

}  // namespace atlas
