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
    NodeRef under;           // only inside this folder; empty = anywhere
    bool operator==(const Filter&) const = default;
    // False when every file of the chosen disks matches.
    bool narrows() const { return !text.empty() || category >= 0 || minBytes || modifiedBefore || !extension.empty(); }
};

// Tests single files against a filter.
class Matcher {
public:
    explicit Matcher(const Filter& f);
    bool operator()(const FileTree& tree, NodeId file) const;

private:
    Filter f_;
    std::wstring needle_;
    bool pattern_;
    mutable std::wstring name_;
};

// What the matching files inside each folder add up to, by FileTree::dirIndex.
struct FolderTotals {
    std::vector<uint64_t> bytes;
    std::vector<uint32_t> count;
};
struct QueryResult {
    std::vector<NodeRef> top;  // largest first
    uint64_t count = 0, bytes = 0;
    Filter filter;
    std::vector<FolderTotals> folders;  // per tree; only when asked for and the filter narrows
};
QueryResult query(const Forest& forest, const Filter& filter, size_t limit, const std::atomic<bool>* cancel = nullptr, bool folders = false);

// Contents of a folder for browsing: folders first, then files, each largest
// first. With a narrowing filter only what matches or contains matches.
std::vector<NodeId> browse(const Forest& forest, const QueryResult& result, NodeRef folder);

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
