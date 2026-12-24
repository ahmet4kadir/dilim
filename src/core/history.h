// Scan history: folder sizes per scan, and what changed between two scans.
#pragma once
#include <optional>

#include "tree.h"

namespace atlas {

struct Snapshot {
    std::wstring root;
    uint32_t serial = 0;  // volume serial number
    uint32_t time = 0;
    bool mft = false;
    uint64_t total = 0, used = 0, free = 0;
    struct Folder {
        std::wstring path;  // relative to the root, "" = the root
        uint64_t bytes;
    };
    std::vector<Folder> folders;  // sorted by path (ordinal)
};

constexpr uint64_t kSnapshotMinBytes = 8ull << 20;  // smaller folders are left out
Snapshot makeSnapshot(const FileTree& tree, uint32_t time);

std::string serialize(const Snapshot& s);
std::optional<Snapshot> parseSnapshot(std::string_view text, bool headerOnly = false);

struct Change {
    std::wstring path;
    uint64_t before, after;
    bool isNew;  // absent before, or below the recording limit
    int64_t delta() const { return static_cast<int64_t>(after) - static_cast<int64_t>(before); }
};
// Changed folders, biggest change first. A parent is left out when its
// listed children explain (almost) all of its change.
std::vector<Change> compare(const Snapshot& before, const Snapshot& after, uint64_t minDelta = 1ull << 20);

}  // namespace atlas
