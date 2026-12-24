// What uses the memory of this PC, grouped by program.
#pragma once
#include "common.h"

namespace dilim {

struct ProcessInfo {
    uint32_t pid = 0;
    std::wstring path;  // empty when Windows does not tell
    std::wstring name;  // readable name of the program
    uint64_t bytes = 0;  // private working set, as in Task Manager
    bool window = false;       // has a visible window
    bool sameSession = false;  // runs on this user's desktop
};

struct AppMemory {
    std::wstring name, path;
    uint64_t bytes = 0;
    std::vector<uint32_t> pids;
    bool windows = false;   // part of Windows
    bool closable = false;  // has a window that can be asked to close
    bool trimmable = false;
};

struct MemoryStatus {
    uint64_t total = 0, available = 0;
    uint64_t committed = 0, commitLimit = 0;  // memory promised to programs; the limit includes the page file
    uint64_t used() const { return total - available; }
    double load() const { return total ? double(used()) / double(total) : 0; }
};

enum class MemoryState : uint8_t { Fine, Busy, Tight };
MemoryState judge(const MemoryStatus& s);

// Biggest first. `self` is never offered for closing or trimming, nor is
// anything below the Windows folder.
std::vector<AppMemory> groupByApp(const std::vector<ProcessInfo>& processes, std::wstring_view windowsDir, uint32_t self);

}  // namespace dilim
