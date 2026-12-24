// Installed drivers and what Windows says about them.
#pragma once
#include "strings.h"

namespace dilim {

struct DriverInfo {
    std::wstring device, kind, provider, version;
    uint32_t date = 0;     // unix time
    uint32_t problem = 0;  // Device Manager code, 0 = working
    int devices = 1;       // how many devices use the same driver
    bool microsoft() const;
    // Devices that are switched off or simply absent are worth a note, not an alarm.
    bool broken() const { return problem && problem != 22 && problem != 24 && problem != 45; }
};
struct DriverUpdate {
    std::wstring title, provider;
    uint32_t date = 0;
};

// Broken devices first, then those with a note, then other companies' drivers by age, then Windows' own.
// Identical entries are merged.
std::vector<DriverInfo> tidyDrivers(std::vector<DriverInfo> all);
Text explainProblem(uint32_t code);
// The maker's own download page; null when unknown. Nothing else is linked:
// third-party driver sites are a common source of malware.
const wchar_t* vendorPage(const DriverInfo& d);

}  // namespace dilim
