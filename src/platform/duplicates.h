// Confirms which same-sized files are really identical.
#pragma once
#include "../core/rules.h"

namespace atlas {

struct DuplicateProgress {
    std::atomic<uint64_t> bytesRead{0};
    std::atomic<bool> cancel{false};
};

// Splits every candidate group into sets with identical SHA-256 content.
// Reading does not change last-access dates and never downloads cloud files.
std::vector<std::vector<NodeRef>> confirmDuplicates(const Forest& forest, const std::vector<std::vector<NodeRef>>& candidates, bool gentle,
                                                    DuplicateProgress& progress);

}  // namespace atlas
