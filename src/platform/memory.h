// Reads memory use and, on request, gives memory back.
#pragma once
#include <map>

#include "../core/memory.h"

namespace dilim {

MemoryStatus memoryStatus();

// Keeps program names between samples, so a refresh costs a few milliseconds.
class MemorySampler {
public:
    std::vector<AppMemory> sample();

private:
    struct Known {
        std::wstring path, name;
        int64_t started = 0;
    };
    std::map<uint32_t, Known> processes_;
    std::map<std::wstring, std::wstring> names_;  // by path
};

// The program whose window is directly behind ours: the one in use.
uint32_t lastUsedProcess();

struct FreeResult {
    uint64_t before = 0, after = 0;  // available memory
    int trimmed = 0;                 // processes
    bool cache = false;              // the file cache was dropped too (administrators only)
};
// Asks Windows to take unused pages away from these programs. They keep
// running and load back what they need, which costs them a moment.
FreeResult freeMemory(const std::vector<AppMemory>& apps, uint32_t leaveAlone, bool dropCache);
bool trimProcess(uint32_t pid);

// Sends the same message as the window's own X button, so programs can still
// ask about unsaved work. Never ends a process by force. False when no window
// could be reached.
bool askToClose(const std::vector<uint32_t>& pids);

}  // namespace dilim
