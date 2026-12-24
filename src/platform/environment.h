// Facts about this PC and user that the cleanup rules need.
#pragma once
#include "../core/rules.h"

namespace atlas {

KnownPaths loadKnownPaths();
std::vector<InstalledApp> loadInstalledApps();
UsageIndex loadUsageIndex();
std::vector<BinInfo> loadBins(const Forest& forest);

std::string readFile(const std::wstring& path, size_t limit = 64u << 20);  // empty on failure
bool writeFile(const std::wstring& path, std::string_view data);           // atomic replace

}  // namespace atlas
