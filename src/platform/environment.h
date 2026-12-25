// Facts about this PC and user that the cleanup rules need.
#pragma once
#include "../core/rules.h"

namespace dilim {

KnownPaths loadKnownPaths();
std::vector<InstalledApp> loadInstalledApps();
UsageIndex loadUsageIndex();
std::vector<BinInfo> loadBins(const Forest& forest);

struct Environment {
    Protection protection;
    UsageIndex usage;
    std::vector<InstalledApp> apps;
    std::vector<BinInfo> bins;
    uint32_t now = 0;
};
// All of the above. Call from a worker thread; initialises COM itself.
std::shared_ptr<const Environment> loadEnvironment(const Forest& forest, std::vector<std::wstring> excluded);

std::wstring environmentVariable(const wchar_t* name);
std::wstring dataFolder();  // %LOCALAPPDATA%\Dilim, or DILIM_DATA during development

std::string readFile(const std::wstring& path, size_t limit = 64u << 20);  // empty on failure
bool writeFile(const std::wstring& path, std::string_view data);           // atomic replace

}  // namespace dilim
