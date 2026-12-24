#include "tree.h"

#include <algorithm>

#include "text.h"

namespace dilim {
namespace {
constexpr size_t kNameCacheSlots = 1u << 16;

// Names are stored as: length byte + bytes, or 0xFF + 16-bit length + bytes.
void encodeName(std::string& out, std::wstring_view name) {
    const size_t start = out.size();
    out.push_back(0);
    appendWtf8(out, name);
    const size_t len = out.size() - start - 1;
    if (len < 0xFF) {
        out[start] = static_cast<char>(len);
    } else {
        const char ext[2] = {static_cast<char>(len & 0xFF), static_cast<char>(len >> 8)};
        out[start] = static_cast<char>(0xFF);
        out.insert(start + 1, ext, 2);
    }
}
std::string_view decodeName(const char* p, size_t* total = nullptr) {
    size_t len = static_cast<uint8_t>(*p), header = 1;
    if (len == 0xFF) {
        len = static_cast<uint8_t>(p[1]) | (static_cast<uint8_t>(p[2]) << 8);
        header = 3;
    }
    if (total) *total = header + len;
    return {p + header, len};
}
}  // namespace

void ChildBatch::add(const Entry& e) {
    Node n{};
    n.name = static_cast<uint32_t>(names_.size());
    n.mtime = e.mtime;
    n.atimeOrDir = e.atime;
    n.size = e.size;
    n.alloc = e.alloc;
    n.createdDay = e.createdDay;
    n.category = (e.flags & kDir) ? Category::Other : categoryOf(e.name);
    n.flags = e.flags;
    encodeName(names_, e.name);
    nodes_.push_back(n);
    ids_.push_back(e.fileId);
}
void ChildBatch::clear() {
    nodes_.clear();
    ids_.clear();
    names_.clear();
}
std::wstring ChildBatch::name(size_t i) const { return toWide(decodeName(names_.data() + nodes_[i].name)); }

FileTree::FileTree(std::wstring rootPath)
    : rootPath_(std::move(rootPath)), nodes_(200'000'000), dirs_(50'000'000), names_(0xFFFF0000u),
      nameCache_(std::make_unique<uint32_t[]>(kNameCacheSlots)) {
    while (rootPath_.size() > 3 && rootPath_.back() == L'\\') rootPath_.pop_back();
    names_.grow(1);  // offset 0 is the "empty slot" marker of the name cache
    std::string n;
    encodeName(n, rootPath_);
    nodes_.grow(1);
    dirs_.grow(1);
    nodes_[0].parent = kNoNode;
    nodes_[0].flags = kDir;
    nodes_[0].name = static_cast<uint32_t>(names_.append(n.data(), n.size()));
}

uint32_t FileTree::storeName(std::string_view s) {
    // FNV-1a into a small direct-mapped cache: names such as "index.js" or
    // "package.json" repeat constantly and are then stored once.
    uint32_t h = 2166136261u;
    for (const char c : s) h = (h ^ static_cast<uint8_t>(c)) * 16777619u;
    uint32_t& slot = nameCache_[(h ^ (h >> 16)) & (kNameCacheSlots - 1)];
    if (slot && slot + s.size() <= names_.size() && std::memcmp(&names_[slot], s.data(), s.size()) == 0) return slot;
    return slot = static_cast<uint32_t>(names_.append(s.data(), s.size()));
}

bool FileTree::firstSighting(uint64_t fileId) {
    // On NTFS the low 48 bits are the file record number, which is dense, so a
    // bitmap is far smaller than a hash set. Other file systems are skipped.
    const uint64_t record = fileId & 0xFFFFFFFFFFFFull;
    if (record == 0 || record > 0x3FFFFFFF) return true;
    const size_t word = record / 64;
    if (word >= seenIds_.size()) seenIds_.resize(std::max(word + 1, seenIds_.size() * 3 / 2));
    const uint64_t bit = 1ull << (record % 64);
    if (seenIds_[word] & bit) return false;
    seenIds_[word] |= bit;
    return true;
}

NodeId FileTree::addChildren(NodeId parent, ChildBatch& batch) {
    std::lock_guard guard(lock_);
    const NodeId first = static_cast<NodeId>(nodes_.append(batch.nodes_.data(), batch.nodes_.size()));
    for (size_t i = 0; i < batch.nodes_.size(); ++i) {
        Node& n = nodes_[first + i];
        const char* p = batch.names_.data() + n.name;
        size_t len = 0;
        decodeName(p, &len);
        n.name = storeName({p, len});
        n.parent = parent;
        if (n.flags & kDir) {
            n.atimeOrDir = static_cast<uint32_t>(dirs_.grow(1));
        } else if (batch.ids_[i] && !firstSighting(batch.ids_[i])) {
            n.flags |= kHardLinkDup;
            n.size = 0;
            n.alloc = 0;
        }
    }
    DirInfo& d = dirs_[nodes_[parent].atimeOrDir];
    d.firstChild = first;
    d.childCount = static_cast<uint32_t>(batch.nodes_.size());
    return first;
}

void FileTree::markDenied(NodeId dir) {
    std::lock_guard guard(lock_);
    nodes_[dir].flags |= kDenied;
    ++denied_;
}

void FileTree::finish() {
    nameCache_.reset();
    std::vector<uint64_t>().swap(seenIds_);
    // Children always come after their parent, so one backwards pass is enough.
    for (size_t i = nodes_.size(); i-- > 1;) {
        const Node& n = nodes_[i];
        Node& p = nodes_[n.parent];
        DirInfo& pd = dirs_[p.atimeOrDir];
        p.size = p.size + n.size;
        p.alloc = p.alloc + n.alloc;
        if (n.flags & kDir) {
            const DirInfo& d = dirs_[n.atimeOrDir];
            pd.fileCount += d.fileCount;
            pd.newest = std::max(pd.newest, d.newest);
        } else {
            pd.fileCount += 1;
            pd.newest = std::max(pd.newest, n.mtime);
        }
    }
}

std::vector<NodeId> FileTree::childrenBySize(NodeId id) const {
    std::vector<NodeId> v;
    forChildren(id, [&](NodeId c) { v.push_back(c); });
    std::sort(v.begin(), v.end(), [&](NodeId a, NodeId b) {
        const uint64_t x = nodes_[a].alloc, y = nodes_[b].alloc;
        return x != y ? x > y : a < b;
    });
    return v;
}

std::string_view FileTree::rawName(NodeId id) const { return decodeName(&names_[nodes_[id].name]); }
std::wstring FileTree::name(NodeId id) const { return toWide(rawName(id)); }

std::wstring FileTree::path(NodeId id) const {
    NodeId chain[512];
    size_t n = 0;
    for (; id != 0 && n < std::size(chain); id = nodes_[id].parent) chain[n++] = id;
    std::wstring p = rootPath_;
    while (n) {
        if (p.back() != L'\\') p += L'\\';
        appendWide(p, rawName(chain[--n]));
    }
    return p;
}

NodeId FileTree::child(NodeId dirId, std::wstring_view wanted) const {
    NodeId found = kNoNode;
    std::wstring tmp;
    forChildren(dirId, [&](NodeId c) {
        if (found != kNoNode) return;
        tmp.clear();
        appendWide(tmp, rawName(c));
        if (equalsIgnoreCase(tmp, wanted)) found = c;
    });
    return found;
}

NodeId FileTree::find(std::wstring_view p) const {
    if (!isSameOrUnder(p, rootPath_)) return kNoNode;
    p.remove_prefix(std::min(p.size(), rootPath_.size()));
    NodeId at = 0;
    while (!p.empty()) {
        if (p.front() == L'\\') {
            p.remove_prefix(1);
            continue;
        }
        const size_t end = std::min(p.find(L'\\'), p.size());
        at = child(at, p.substr(0, end));
        if (at == kNoNode) return kNoNode;
        p.remove_prefix(end);
    }
    return at;
}

bool FileTree::isUnder(NodeId id, NodeId ancestor) const {
    while (id != kNoNode && id > ancestor) id = nodes_[id].parent;
    return id == ancestor;
}

void FileTree::remove(NodeId id) {
    if (id == 0 || !alive(id)) return;
    const uint64_t size = nodes_[id].size, alloc = nodes_[id].alloc;
    const uint32_t files = fileCount(id);
    nodes_[id].flags |= kDeleted;
    for (NodeId p = nodes_[id].parent; p != kNoNode; p = nodes_[p].parent) {
        nodes_[p].size = nodes_[p].size - size;
        nodes_[p].alloc = nodes_[p].alloc - alloc;
        dirs_[nodes_[p].atimeOrDir].fileCount -= files;
    }
}

}  // namespace dilim
