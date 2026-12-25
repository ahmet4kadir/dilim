// Compact in-memory file tree. One 32-byte node per entry plus its name.
#pragma once
#include <atomic>
#include <functional>
#include <memory>
#include <mutex>

#include "category.h"
#include "common.h"

namespace dilim {

using NodeId = uint32_t;
constexpr NodeId kNoNode = 0xFFFFFFFF;

enum NodeFlag : uint8_t {
    kDir = 1,
    kLink = 2,         // symlink, junction or mount point: never followed
    kCloud = 4,        // content lives only in the cloud
    kHardLinkDup = 8,  // another name of a file already counted
    kDenied = 16,      // folder could not be read
    kSystem = 32,
    kDeleted = 64,     // removed since the scan
    kHidden = 128,
};

#pragma pack(push, 2)
struct Uint48 {
    uint32_t lo;
    uint16_t hi;
    operator uint64_t() const { return (uint64_t(hi) << 32) | lo; }
    Uint48& operator=(uint64_t v) {
        if (v > 0xFFFFFFFFFFFFull) v = 0xFFFFFFFFFFFFull;
        lo = static_cast<uint32_t>(v);
        hi = static_cast<uint16_t>(v >> 32);
        return *this;
    }
};
struct Node {
    NodeId parent;
    uint32_t name;         // offset into the name pool
    uint32_t mtime;        // last write
    uint32_t atimeOrDir;   // files: last access; folders: index into the folder table
    Uint48 size;           // logical size (folders: total)
    Uint48 alloc;          // size on disk (folders: total)
    uint16_t createdDay;   // days since 1970
    Category category;
    uint8_t flags;
};
#pragma pack(pop)
static_assert(sizeof(Node) == 32);

struct DirInfo {
    NodeId firstChild;
    uint32_t childCount;
    uint32_t fileCount;  // files in the whole subtree
    uint32_t newest;     // latest write in the whole subtree
};

struct Entry {
    std::wstring_view name;
    uint64_t size = 0, alloc = 0;
    uint32_t mtime = 0, atime = 0;
    uint16_t createdDay = 0;
    uint8_t flags = 0;
    uint64_t fileId = 0;  // 0 = unknown; used to count hard links once
};

// Children of one folder, encoded by a scanner thread outside the tree lock.
class ChildBatch {
public:
    void add(const Entry& e);
    void clear();
    size_t size() const { return nodes_.size(); }
    uint8_t flags(size_t i) const { return nodes_[i].flags; }
    std::wstring name(size_t i) const;

private:
    friend class FileTree;
    std::vector<Node> nodes_;
    std::vector<uint64_t> ids_;
    std::string names_;  // length-prefixed
};

class FileTree {
public:
    explicit FileTree(std::wstring rootPath);

    // --- building -------------------------------------------------------
    // Thread-safe. Children of a folder are stored next to each other and
    // always after the folder itself. Returns the id of the first child.
    NodeId addChildren(NodeId parent, ChildBatch& batch);
    void markDenied(NodeId dir);
    void finish();  // computes folder totals; call once when the scan ends

    // --- reading ----------------------------------------------------------
    static constexpr NodeId root() { return 0; }
    size_t count() const { return nodes_.size(); }
    const Node& node(NodeId id) const { return nodes_[id]; }
    bool isDir(NodeId id) const { return nodes_[id].flags & kDir; }
    bool alive(NodeId id) const { return !(nodes_[id].flags & kDeleted); }
    const DirInfo& dir(NodeId id) const { return dirs_[nodes_[id].atimeOrDir]; }
    uint32_t dirIndex(NodeId id) const { return nodes_[id].atimeOrDir; }  // dense, folders only
    size_t dirCount() const { return dirs_.size(); }
    uint32_t fileCount(NodeId id) const { return isDir(id) ? dir(id).fileCount : 1; }
    uint32_t newest(NodeId id) const { return isDir(id) ? dir(id).newest : nodes_[id].mtime; }
    uint32_t atime(NodeId id) const { return isDir(id) ? 0 : nodes_[id].atimeOrDir; }
    uint32_t deniedCount() const { return denied_; }

    template <typename F>  // F(NodeId)
    void forChildren(NodeId id, F&& f) const {
        if (!isDir(id)) return;
        const DirInfo& d = dir(id);
        for (NodeId c = d.firstChild, e = c + d.childCount; c < e; ++c)
            if (alive(c)) f(c);
    }
    std::vector<NodeId> childrenBySize(NodeId id) const;

    std::string_view rawName(NodeId id) const;
    std::wstring name(NodeId id) const;
    std::wstring path(NodeId id) const;
    const std::wstring& rootPath() const { return rootPath_; }
    NodeId find(std::wstring_view path) const;  // kNoNode when absent
    NodeId child(NodeId dir, std::wstring_view name) const;
    bool isUnder(NodeId id, NodeId ancestor) const;

    // --- after a deletion ---------------------------------------------------
    void remove(NodeId id);

    size_t memoryBytes() const { return nodes_.committedBytes() + dirs_.committedBytes() + names_.committedBytes(); }

private:
    uint32_t storeName(std::string_view prefixed);
    bool firstSighting(uint64_t fileId);

    std::wstring rootPath_;
    std::mutex lock_;
    GrowArray<Node> nodes_;
    GrowArray<DirInfo> dirs_;
    GrowArray<char> names_;
    std::unique_ptr<uint32_t[]> nameCache_;  // recently stored names, freed by finish()
    std::vector<uint64_t> seenIds_;          // bitmap by file record number, freed by finish()
    uint32_t denied_ = 0;
};

struct NodeRef {
    uint16_t tree = 0;
    NodeId node = kNoNode;
    bool operator==(const NodeRef&) const = default;
};

}  // namespace dilim
