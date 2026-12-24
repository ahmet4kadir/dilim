// Reads what a disk says about its own condition. Only interprets bytes; the
// platform layer fetches them.
#pragma once
#include <optional>

#include "strings.h"

namespace dilim {

struct DiskHealth {
    uint32_t number = 0;
    std::wstring model, letters;  // "C: D:"
    uint64_t size = 0;
    bool rotational = false, nvme = false;

    bool readable = false;  // false: the disk or its USB adapter tells nothing
    bool failing = false;   // the disk itself reports that it is about to fail
    std::optional<int> temperature, lifeUsed;     // °C, percent of the rated writes
    std::optional<uint64_t> hours, written;       // powered on, bytes ever written
    uint64_t replaced = 0, pending = 0, lost = 0;  // sectors replaced, waiting, unreadable
    uint64_t dataErrors = 0;                       // NVMe: reads or writes that failed
};

bool parseNvme(std::span<const uint8_t> log, DiskHealth& out);  // log page 2, 512 bytes
bool parseAta(std::span<const uint8_t> data, DiskHealth& out);  // SMART data, 512 bytes

enum class Condition : uint8_t { Unknown, Good, Watch, Bad };
struct HealthVerdict {
    Condition condition = Condition::Unknown;
    std::vector<Text> reasons;
};
// "Bad" is only used when the disk itself says so. Error counters are a
// reason to have a backup, not proof of a failing disk.
HealthVerdict judge(const DiskHealth& d);

}  // namespace dilim
