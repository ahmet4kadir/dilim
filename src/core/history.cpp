#include "history.h"

#include <algorithm>
#include <charconv>

#include "text.h"

namespace atlas {
namespace {
constexpr size_t kMaxFolders = 6000;
constexpr int kMaxDepth = 10;

std::string_view nextLine(std::string_view& s) {
    const size_t end = std::min(s.find('\n'), s.size());
    const auto line = s.substr(0, end);
    s.remove_prefix(std::min(end + 1, s.size()));
    return line;
}
bool number(std::string_view s, uint64_t& out) {
    const auto r = std::from_chars(s.data(), s.data() + s.size(), out);
    return r.ec == std::errc() && r.ptr == s.data() + s.size();
}
}  // namespace

Snapshot makeSnapshot(const FileTree& t, uint32_t time) {
    Snapshot s;
    s.root = t.rootPath();
    s.time = time;
    s.total = t.node(0).alloc;
    struct Item {
        NodeId id;
        int depth;
    };
    std::vector<Item> stack{{0, 0}};
    std::vector<NodeId> keep;
    while (!stack.empty()) {
        const Item it = stack.back();
        stack.pop_back();
        keep.push_back(it.id);
        if (it.depth >= kMaxDepth) continue;
        t.forChildren(it.id, [&](NodeId c) {
            if (t.isDir(c) && t.node(c).alloc >= kSnapshotMinBytes) stack.push_back({c, it.depth + 1});
        });
    }
    if (keep.size() > kMaxFolders) {  // keep the biggest; parents are never smaller than children
        std::nth_element(keep.begin(), keep.begin() + kMaxFolders, keep.end(), [&](NodeId a, NodeId b) {
            const uint64_t x = t.node(a).alloc, y = t.node(b).alloc;
            return x != y ? x > y : a < b;
        });
        keep.resize(kMaxFolders);
    }
    const size_t skip = t.rootPath().size();
    for (const NodeId id : keep) {
        std::wstring p = id ? t.path(id).substr(skip) : std::wstring();
        if (!p.empty() && p.front() == L'\\') p.erase(0, 1);
        s.folders.push_back({std::move(p), t.node(id).alloc});
    }
    std::sort(s.folders.begin(), s.folders.end(), [](const auto& a, const auto& b) { return a.path < b.path; });
    return s;
}

std::string serialize(const Snapshot& s) {
    std::string out = "DiskAtlas 1\n";
    out += toWtf8(s.root) + '\n';
    for (const uint64_t v : {uint64_t(s.serial), uint64_t(s.time), uint64_t(s.mft), s.total, s.used, s.free}) out += std::to_string(v) + ' ';
    out += '\n';
    for (const auto& f : s.folders) {
        out += std::to_string(f.bytes) + '\t';
        appendWtf8(out, f.path);
        out += '\n';
    }
    return out;
}

std::optional<Snapshot> parseSnapshot(std::string_view text, bool headerOnly) {
    if (nextLine(text) != "DiskAtlas 1") return std::nullopt;
    Snapshot s;
    s.root = toWide(nextLine(text));
    auto header = nextLine(text);
    uint64_t v[6];
    for (auto& x : v) {
        const size_t end = header.find(' ');
        if (end == std::string_view::npos || !number(header.substr(0, end), x)) return std::nullopt;
        header.remove_prefix(end + 1);
    }
    s.serial = static_cast<uint32_t>(v[0]);
    s.time = static_cast<uint32_t>(v[1]);
    s.mft = v[2] != 0;
    s.total = v[3];
    s.used = v[4];
    s.free = v[5];
    while (!headerOnly && !text.empty()) {
        const auto line = nextLine(text);
        const size_t tab = line.find('\t');
        uint64_t bytes;
        if (tab == std::string_view::npos || !number(line.substr(0, tab), bytes)) return std::nullopt;
        s.folders.push_back({toWide(line.substr(tab + 1)), bytes});
    }
    return s;
}

std::vector<Change> compare(const Snapshot& a, const Snapshot& b, uint64_t minDelta) {
    std::vector<Change> all;
    size_t i = 0, j = 0;
    while (i < a.folders.size() || j < b.folders.size()) {
        const int order = i == a.folders.size() ? 1 : j == b.folders.size() ? -1 : a.folders[i].path.compare(b.folders[j].path);
        if (order < 0) {
            all.push_back({a.folders[i].path, a.folders[i].bytes, 0, false});
            ++i;
        } else if (order > 0) {
            all.push_back({b.folders[j].path, 0, b.folders[j].bytes, true});
            ++j;
        } else {
            all.push_back({a.folders[i].path, a.folders[i].bytes, b.folders[j].bytes, false});
            ++i, ++j;
        }
    }
    const auto magnitude = [](const Change& c) { return static_cast<uint64_t>(c.delta() < 0 ? -c.delta() : c.delta()); };
    // Largest same-direction change among the direct children of each folder.
    std::vector<std::pair<std::wstring_view, uint64_t>> best;
    for (const auto& c : all) {
        if (c.path.empty()) continue;
        const size_t cut = c.path.rfind(L'\\');
        best.emplace_back(cut == std::wstring::npos ? std::wstring_view() : std::wstring_view(c.path).substr(0, cut),
                          magnitude(c) * 2 + (c.delta() < 0));
    }
    std::sort(best.begin(), best.end(), [](const auto& x, const auto& y) { return x.first != y.first ? x.first < y.first : x.second > y.second; });
    std::vector<Change> out;
    for (const auto& c : all) {
        const uint64_t m = magnitude(c);
        if (m < minDelta || c.path.empty()) continue;
        const auto it = std::lower_bound(best.begin(), best.end(), std::wstring_view(c.path), [](const auto& x, std::wstring_view k) { return x.first < k; });
        if (it != best.end() && it->first == c.path && (it->second & 1) == uint64_t(c.delta() < 0) && double(it->second / 2) >= 0.9 * double(m))
            continue;
        out.push_back(c);
    }
    std::sort(out.begin(), out.end(), [&](const Change& x, const Change& y) {
        return magnitude(x) != magnitude(y) ? magnitude(x) > magnitude(y) : x.path < y.path;
    });
    return out;
}

}  // namespace atlas
