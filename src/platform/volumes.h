#pragma once
#include "../core/common.h"

namespace atlas {

struct Volume {
    std::wstring root;    // "C:\"
    std::wstring label;
    std::wstring fileSystem;
    uint64_t total = 0, free = 0;
    uint32_t serial = 0;
    bool removable = false;
    bool rotational = false;  // hard disk: scan with fewer threads
    uint64_t used() const { return total - free; }
};

std::vector<Volume> listVolumes();
Volume describeVolume(const std::wstring& pathOnVolume);
bool isElevated();

// Closes a Win32 handle on scope exit.
struct Handle {
    HANDLE h = INVALID_HANDLE_VALUE;
    Handle() = default;
    explicit Handle(HANDLE x) : h(x) {}
    ~Handle() { reset(); }
    Handle(Handle&& o) noexcept : h(o.h) { o.h = INVALID_HANDLE_VALUE; }
    Handle& operator=(Handle&& o) noexcept {
        if (this != &o) {
            reset();
            std::swap(h, o.h);
        }
        return *this;
    }
    explicit operator bool() const { return h != INVALID_HANDLE_VALUE && h != nullptr; }
    void reset() {
        if (*this) CloseHandle(h);
        h = INVALID_HANDLE_VALUE;
    }
};

std::wstring extendedPath(std::wstring_view path);  // adds \\?\ for long paths

}  // namespace atlas
