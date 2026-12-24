// Shared primitives: a reserve/commit array and time conversions.
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <cstdint>
#include <cstring>
#include <new>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace dilim {

// Append-only array backed by a large address-space reservation. Pages are
// committed as the array grows, so growing never copies and never needs twice
// the memory the way std::vector does.
template <typename T>
class GrowArray {
    static_assert(std::is_trivially_copyable_v<T>);

public:
    explicit GrowArray(size_t maxCount) : capacity_(maxCount) {
        base_ = static_cast<T*>(VirtualAlloc(nullptr, maxCount * sizeof(T), MEM_RESERVE, PAGE_READWRITE));
        if (!base_) throw std::bad_alloc();
    }
    ~GrowArray() {
        if (base_) VirtualFree(base_, 0, MEM_RELEASE);
    }
    GrowArray(const GrowArray&) = delete;
    GrowArray& operator=(const GrowArray&) = delete;

    // Returns the index of the first new element. New elements are zeroed.
    size_t grow(size_t count) {
        if (count > capacity_ - size_) throw std::bad_alloc();
        const size_t needBytes = (size_ + count) * sizeof(T);
        if (needBytes > committed_) {
            constexpr size_t step = 1u << 20;
            size_t target = (needBytes + step - 1) / step * step;
            const size_t limit = capacity_ * sizeof(T);
            if (target > limit) target = limit;
            if (!VirtualAlloc(reinterpret_cast<char*>(base_) + committed_, target - committed_, MEM_COMMIT, PAGE_READWRITE))
                throw std::bad_alloc();
            committed_ = target;
        }
        const size_t first = size_;
        size_ += count;
        return first;
    }
    size_t append(const T* data, size_t count) {
        const size_t first = grow(count);
        if (count) std::memcpy(base_ + first, data, count * sizeof(T));
        return first;
    }
    T& operator[](size_t i) { return base_[i]; }
    const T& operator[](size_t i) const { return base_[i]; }
    T* data() { return base_; }
    const T* data() const { return base_; }
    size_t size() const { return size_; }
    size_t committedBytes() const { return committed_; }

private:
    T* base_ = nullptr;
    size_t capacity_ = 0, size_ = 0, committed_ = 0;
};

// Times are stored as Unix seconds in 32 bits (valid until 2106); 0 = unknown.
constexpr int64_t kFiletimeUnixEpoch = 116444736000000000LL;
constexpr uint32_t kDay = 86400;

inline uint32_t unixFromFiletime(int64_t ft) {
    const int64_t s = (ft - kFiletimeUnixEpoch) / 10000000;
    if (ft <= kFiletimeUnixEpoch || s > 0xFFFFFFFFLL) return 0;
    return static_cast<uint32_t>(s);
}
inline int64_t filetimeFromUnix(uint32_t t) { return kFiletimeUnixEpoch + int64_t(t) * 10000000; }
inline uint32_t unixNow() {
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft);
    return unixFromFiletime((int64_t(ft.dwHighDateTime) << 32) | ft.dwLowDateTime);
}

}  // namespace dilim
