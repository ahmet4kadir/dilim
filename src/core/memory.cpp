#include "memory.h"

#include <algorithm>
#include <map>

#include "text.h"

namespace dilim {

MemoryState judge(const MemoryStatus& s) {
    const double commit = s.commitLimit ? double(s.committed) / double(s.commitLimit) : 0;
    if (s.load() >= 0.90 || commit >= 0.92) return MemoryState::Tight;
    return s.load() >= 0.75 || commit >= 0.80 ? MemoryState::Busy : MemoryState::Fine;
}

std::vector<AppMemory> groupByApp(const std::vector<ProcessInfo>& processes, std::wstring_view windowsDir, uint32_t self) {
    std::map<std::wstring, AppMemory> apps;
    std::wstring own;
    for (const auto& p : processes) {
        const std::wstring key = fold(p.path.empty() ? p.name : p.path);
        AppMemory& a = apps[key];
        if (a.pids.empty()) {
            a.name = p.name;
            a.path = p.path;
            // Without a path it is a kernel or protected process.
            a.windows = p.path.empty() || (!windowsDir.empty() && isSameOrUnder(p.path, windowsDir));
        }
        a.bytes += p.bytes;
        a.pids.push_back(p.pid);
        a.closable |= p.window && p.sameSession;
        a.trimmable |= p.sameSession;
        if (p.pid == self) own = key;
    }
    std::vector<AppMemory> out;
    for (auto& [key, a] : apps) {
        if (a.windows || key == own) a.closable = a.trimmable = false;
        out.push_back(std::move(a));
    }
    std::stable_sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.bytes > b.bytes; });
    return out;
}

}  // namespace dilim
