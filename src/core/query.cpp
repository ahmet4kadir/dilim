#include "query.h"

#include <algorithm>
#include <string>
#include <unordered_map>

#include "text.h"

namespace atlas {

bool matchPattern(std::wstring_view s, std::wstring_view p) {
    size_t i = 0, j = 0, star = std::wstring_view::npos, mark = 0;
    while (i < s.size()) {
        if (j < p.size() && (p[j] == L'?' || (p[j] == s[i] && p[j] != L'*'))) {
            ++i, ++j;
        } else if (j < p.size() && p[j] == L'*') {
            star = j++;
            mark = i;
        } else if (star != std::wstring_view::npos) {
            j = star + 1;
            i = ++mark;
        } else {
            return false;
        }
    }
    while (j < p.size() && p[j] == L'*') ++j;
    return j == p.size();
}

static std::string extensionKey(std::string_view name) {
    const size_t dot = name.rfind('.');
    if (dot == std::string_view::npos || dot == 0 || dot + 1 == name.size() || name.size() - dot > 16) return {};
    std::string e(name.substr(dot + 1));
    for (auto& c : e)
        if (c >= 'A' && c <= 'Z') c += 32;
    return e;
}

QueryResult query(const Forest& forest, const Filter& f, size_t limit, const std::atomic<bool>* cancel) {
    QueryResult r;
    const std::wstring needle = foldSearch(f.text);
    const bool pattern = needle.find_first_of(L"*?") != std::wstring::npos;
    using Item = std::pair<uint64_t, NodeRef>;
    const auto greater = [](const Item& a, const Item& b) { return a.first > b.first; };
    std::vector<Item> heap;  // min-heap of the largest matches
    std::wstring name;
    for (size_t t = 0; t < forest.size(); ++t) {
        if (f.tree >= 0 && size_t(f.tree) != t) continue;
        const FileTree& tree = *forest[t];
        std::vector<bool> goneDirs;  // folders deleted since the scan take their contents with them
        for (NodeId i = 1; i < tree.count(); ++i) {
            if ((i & 0xFFFF) == 0 && cancel && *cancel) return r;
            const Node& n = tree.node(i);
            if (n.flags & kDir) {
                if ((n.flags & kDeleted) || (n.parent < goneDirs.size() && goneDirs[n.parent])) {
                    if (goneDirs.size() <= i) goneDirs.resize(size_t(i) + 1);
                    goneDirs[i] = true;
                }
                continue;
            }
            if (n.flags & (kLink | kHardLinkDup | kDeleted)) continue;
            if (f.category >= 0 && int(n.category) != f.category) continue;
            if (n.alloc < f.minBytes) continue;
            if (f.modifiedBefore && n.mtime >= f.modifiedBefore) continue;
            if (n.parent < goneDirs.size() && goneDirs[n.parent]) continue;
            if (!f.extension.empty() && extensionKey(tree.rawName(i)) != f.extension) continue;
            if (!needle.empty()) {
                name.clear();
                appendWide(name, tree.rawName(i));
                for (auto& c : name) c = foldSearchChar(c);
                if (pattern ? !matchPattern(name, needle) : name.find(needle) == std::wstring::npos) continue;
            }
            ++r.count;
            r.bytes += n.alloc;
            const Item item{n.alloc, {uint16_t(t), i}};
            if (heap.size() < limit) {
                heap.push_back(item);
                std::push_heap(heap.begin(), heap.end(), greater);
            } else if (limit && item.first > heap.front().first) {
                std::pop_heap(heap.begin(), heap.end(), greater);
                heap.back() = item;
                std::push_heap(heap.begin(), heap.end(), greater);
            }
        }
    }
    std::sort_heap(heap.begin(), heap.end(), greater);
    r.top.reserve(heap.size());
    for (const auto& h : heap) r.top.push_back(h.second);
    return r;
}

TypeSummary summarizeTypes(const Forest& forest, size_t maxExtensions) {
    TypeSummary s;
    std::unordered_map<std::string, TypeStat> byExtension;
    for (const FileTree* tree : forest) {
        // Walk instead of iterating, so deleted folders are skipped whole.
        std::vector<NodeId> stack{0};
        while (!stack.empty()) {
            const NodeId dir = stack.back();
            stack.pop_back();
            tree->forChildren(dir, [&](NodeId c) {
                const Node& n = tree->node(c);
                if (n.flags & kDir) return stack.push_back(c);
                if (n.flags & (kLink | kHardLinkDup)) return;
                s.bytes[int(n.category)] += n.alloc;
                ++s.count[int(n.category)];
                auto& e = byExtension[extensionKey(tree->rawName(c))];
                e.category = n.category;
                e.bytes += n.alloc;
                ++e.count;
            });
        }
    }
    for (auto& [ext, stat] : byExtension) {
        stat.extension = ext;
        s.extensions.push_back(std::move(stat));
    }
    std::sort(s.extensions.begin(), s.extensions.end(), [](const auto& a, const auto& b) { return a.bytes != b.bytes ? a.bytes > b.bytes : a.extension < b.extension; });
    if (s.extensions.size() > maxExtensions) s.extensions.resize(maxExtensions);
    return s;
}

}  // namespace atlas
