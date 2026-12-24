// Searching, filtering and summarising scanned files.
#pragma once
#include <atomic>

#include "tree.h"

namespace dilim {

using Forest = std::vector<const FileTree*>;  // one tree per scanned disk

struct Filter {
    std::wstring text;       // substring, or a pattern when it contains * or ?
    int category = -1;       // -1 = any
    uint64_t minBytes = 0;
    uint32_t modifiedBefore = 0;  // 0 = any
    int tree = -1;           // -1 = every disk
    std::string extension;   // exact, lower case; empty = any
};
struct QueryResult {
    std::vector<NodeRef> top;  // largest first
    uint64_t count = 0, bytes = 0;
};
QueryResult query(const Forest& forest, const Filter& filter, size_t limit, const std::atomic<bool>* cancel = nullptr);

bool matchPattern(std::wstring_view name, std::wstring_view pattern);  // both folded; * and ?

struct TypeStat {
    std::string extension;
    Category category;
    uint64_t bytes = 0, count = 0;
};
struct TypeSummary {
    uint64_t bytes[kCategoryCount] = {}, count[kCategoryCount] = {};
    std::vector<TypeStat> extensions;  // largest first
};
TypeSummary summarizeTypes(const Forest& forest, size_t maxExtensions = 300);

}  // namespace dilim
