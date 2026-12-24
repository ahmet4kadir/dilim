#include "health.h"

#include <algorithm>

#include "text.h"

namespace dilim {
namespace {
uint64_t little(std::span<const uint8_t> b, size_t at, size_t bytes) {
    uint64_t v = 0;
    for (size_t i = 0; i < bytes; ++i) v |= uint64_t(b[at + i]) << (8 * i);
    return v;
}
}  // namespace

bool parseNvme(std::span<const uint8_t> b, DiskHealth& d) {
    if (b.size() < 512) return false;
    const auto empty = [&](uint8_t v) { return std::all_of(b.begin(), b.begin() + 512, [v](uint8_t x) { return x == v; }); };
    if (empty(0) || empty(0xFF)) return false;  // some adapters answer without data
    d.nvme = true;
    // Bit 0: spare blocks used up, 2: unreliable, 3: read-only, 4: backup power.
    d.failing = b[0] & 0x1D;
    if (const int kelvin = int(little(b, 1, 2)); kelvin > 200 && kelvin < 420) d.temperature = kelvin - 273;
    d.lifeUsed = b[5];
    // 128-bit counters; the upper half is never reached in practice.
    d.written = little(b, 48, 8) > UINT64_MAX / 512000 ? UINT64_MAX : little(b, 48, 8) * 512000;
    d.hours = little(b, 128, 8);
    d.dataErrors = little(b, 160, 8);
    return d.readable = true;
}

bool parseAta(std::span<const uint8_t> b, DiskHealth& d) {
    if (b.size() < 362) return false;
    bool any = false;
    std::optional<int> life[3];
    for (size_t at = 2; at + 12 <= 362; at += 12) {
        const uint8_t id = b[at], value = b[at + 3];
        if (!id) continue;
        any = true;
        const uint64_t raw = little(b, at + 5, 6);
        const int low = b[at + 5];
        const bool percent = value >= 1 && value <= 100;
        switch (id) {
        case 5: d.replaced = raw & 0xFFFFFFFF; break;
        case 9: d.hours = raw & 0xFFFFFFFF; break;  // some makers keep minutes above
        case 190: if (!d.temperature && low > 0 && low < 120) d.temperature = low; break;
        case 194: if (low > 0 && low < 120) d.temperature = low; break;
        case 197: d.pending = raw & 0xFFFFFFFF; break;
        case 198: d.lost = raw & 0xFFFFFFFF; break;
        // Remaining life of an SSD. The meaning depends on the maker.
        case 231: if (percent) life[0] = 100 - value; break;
        case 202: if (percent) life[1] = 100 - value; break;
        case 177: if (percent) life[2] = 100 - value; break;
        }
    }
    if (!any) return false;
    if (!d.rotational)
        for (const auto& l : life)
            if (l && !d.lifeUsed) d.lifeUsed = l;
    return d.readable = true;
}

HealthVerdict judge(const DiskHealth& d) {
    HealthVerdict v;
    if (!d.readable) return v;
    v.condition = Condition::Good;
    const auto add = [&](Condition c, S text, std::vector<std::wstring> args = {}) {
        v.condition = std::max(v.condition, c);
        v.reasons.push_back({text, std::move(args)});
    };
    if (d.failing) add(Condition::Bad, S::HealthFailing);
    if (d.pending || d.lost) add(Condition::Watch, S::HealthUnreadable, {formatCount(std::max(d.pending, d.lost))});
    if (d.replaced) add(Condition::Watch, S::HealthReplaced, {formatCount(d.replaced)});
    if (d.dataErrors) add(Condition::Watch, S::HealthDataErrors, {formatCount(d.dataErrors)});
    if (d.lifeUsed && *d.lifeUsed >= 90) add(Condition::Watch, S::HealthWorn, {std::to_wstring(*d.lifeUsed)});
    if (d.temperature && *d.temperature >= (d.rotational ? 58 : 75)) add(Condition::Watch, S::HealthHot, {std::to_wstring(*d.temperature)});
    return v;
}

}  // namespace dilim
