#include "query.h"

#include <algorithm>
#include <string>
#include <unordered_map>

#include "text.h"

namespace dilim {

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

Matcher::Matcher(const Filter& f) : f_(f), needle_(foldSearch(f.text)), pattern_(needle_.find_first_of(L"*?") != std::wstring::npos) {}

bool Matcher::operator()(const FileTree& tree, NodeId i) const {
    const Node& n = tree.node(i);
    if (n.flags & (kDir | kLink | kHardLinkDup | kDeleted)) return false;
    if (f_.category >= 0 && int(n.category) != f_.category) return false;
    if (n.alloc < f_.minBytes) return false;
    if (f_.modifiedBefore && n.mtime >= f_.modifiedBefore) return false;
    if (!f_.extension.empty() && extensionKey(tree.rawName(i)) != f_.extension) return false;
    if (needle_.empty()) return true;
    name_.clear();
    appendWide(name_, tree.rawName(i));
    for (auto& c : name_) c = foldSearchChar(c);
    return pattern_ ? matchPattern(name_, needle_) : name_.find(needle_) != std::wstring::npos;
}

QueryResult query(const Forest& forest, const Filter& f, size_t limit, const std::atomic<bool>* cancel, bool folders) {
    QueryResult r;
    r.filter = f;
    const Matcher matches(f);
    folders = folders && f.narrows();
    if (folders) r.folders.resize(forest.size());
    using Item = std::pair<uint64_t, NodeRef>;
    const auto greater = [](const Item& a, const Item& b) { return a.first > b.first; };
    std::vector<Item> heap;  // min-heap of the largest matches
    for (size_t t = 0; t < forest.size(); ++t) {
        if (f.tree >= 0 && size_t(f.tree) != t) continue;
        if (f.under.node != kNoNode && f.under.tree != t) continue;
        const FileTree& tree = *forest[t];
        FolderTotals* totals = folders ? &r.folders[t] : nullptr;
        if (totals) totals->bytes.resize(tree.dirCount()), totals->count.resize(tree.dirCount());
        // Folders whose files do not count: deleted since the scan, or outside
        // `under`. A folder always comes after its parent.
        std::vector<bool> skipped;
        const auto skip = [&](NodeId dir) {
            if (skipped.size() <= dir) skipped.resize(size_t(dir) + 1);
            skipped[dir] = true;
        };
        if (f.under.node != kNoNode && f.under.node != 0) skip(0);
        for (NodeId i = 1; i < tree.count(); ++i) {
            if ((i & 0xFFFF) == 0 && cancel && *cancel) return r;
            const Node& n = tree.node(i);
            const bool out = n.parent < skipped.size() && skipped[n.parent];
            if (n.flags & kDir) {
                if ((n.flags & kDeleted) || (out && i != f.under.node)) skip(i);
                continue;
            }
            if (out || !matches(tree, i)) continue;
            ++r.count;
            r.bytes += n.alloc;
            if (totals) totals->bytes[tree.dirIndex(n.parent)] += n.alloc, ++totals->count[tree.dirIndex(n.parent)];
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
        if (totals)
            for (NodeId i = NodeId(tree.count()); i-- > 1;)
                if (tree.isDir(i)) {
                    const uint32_t from = tree.dirIndex(i), to = tree.dirIndex(tree.node(i).parent);
                    totals->bytes[to] += totals->bytes[from];
                    totals->count[to] += totals->count[from];
                }
    }
    std::sort_heap(heap.begin(), heap.end(), greater);
    r.top.reserve(heap.size());
    for (const auto& h : heap) r.top.push_back(h.second);
    return r;
}

std::vector<NodeId> browse(const Forest& forest, const QueryResult& result, NodeRef folder) {
    const FileTree& tree = *forest[folder.tree];
    const bool narrow = result.filter.narrows();
    const FolderTotals* totals = narrow && folder.tree < result.folders.size() ? &result.folders[folder.tree] : nullptr;
    const Matcher matches(result.filter);
    const auto bytes = [&](NodeId id) { return totals && tree.isDir(id) ? totals->bytes[tree.dirIndex(id)] : uint64_t(tree.node(id).alloc); };
    std::vector<NodeId> out;
    if (narrow && (!totals || totals->count.empty())) return out;
    tree.forChildren(folder.node, [&](NodeId c) {
        if (!narrow || (tree.isDir(c) ? totals->count[tree.dirIndex(c)] != 0 : matches(tree, c))) out.push_back(c);
    });
    std::sort(out.begin(), out.end(), [&](NodeId a, NodeId b) {
        if (tree.isDir(a) != tree.isDir(b)) return tree.isDir(a);
        const uint64_t x = bytes(a), y = bytes(b);
        return x != y ? x > y : a < b;
    });
    return out;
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

}  // namespace dilim
