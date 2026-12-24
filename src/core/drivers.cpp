#include "drivers.h"

#include <algorithm>
#include <map>
#include <tuple>

#include "text.h"

namespace dilim {

bool DriverInfo::microsoft() const { return provider.empty() || startsWithIgnoreCase(provider, L"Microsoft"); }

std::vector<DriverInfo> tidyDrivers(std::vector<DriverInfo> all) {
    std::map<std::tuple<std::wstring, std::wstring, std::wstring, uint32_t>, DriverInfo> merged;
    for (auto& d : all) {
        const auto [it, fresh] = merged.try_emplace({fold(d.device), fold(d.provider), d.version, d.problem}, d);
        if (!fresh) ++it->second.devices;
    }
    std::vector<DriverInfo> out;
    for (auto& [key, d] : merged) out.push_back(std::move(d));
    const auto rank = [](const DriverInfo& d) { return d.broken() ? 0 : d.problem ? 1 : d.microsoft() ? 3 : 2; };
    std::stable_sort(out.begin(), out.end(), [&](const auto& a, const auto& b) { return rank(a) != rank(b) ? rank(a) < rank(b) : a.date < b.date; });
    return out;
}

Text explainProblem(uint32_t code) {
    switch (code) {
    case 22: return {S::ProblemDisabled, {}};
    case 28: return {S::ProblemNoDriver, {}};
    case 14: return {S::ProblemRestart, {}};
    case 10: case 31: case 43: return {S::ProblemFailed, {std::to_wstring(code)}};
    case 24: case 45: return {S::ProblemUnplugged, {}};
    default: return {S::ProblemOther, {std::to_wstring(code)}};
    }
}

const wchar_t* vendorPage(const DriverInfo& d) {
    if (startsWithIgnoreCase(d.provider, L"NVIDIA")) return L"https://www.nvidia.com/drivers";
    if (startsWithIgnoreCase(d.provider, L"Advanced Micro Devices") || startsWithIgnoreCase(d.provider, L"AMD")) return L"https://www.amd.com/support";
    if (startsWithIgnoreCase(d.provider, L"Intel")) return L"https://www.intel.com/content/www/us/en/download-center/home.html";
    return nullptr;
}

}  // namespace dilim
