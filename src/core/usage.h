// Estimates when something was last used, and how sure we can be.
#pragma once
#include "strings.h"
#include "tree.h"

namespace atlas {

enum class Confidence : uint8_t { Low, Medium, High };
enum class Source : uint8_t { None, Steam, Program, Recent };

struct UsageRecord {
    std::wstring path;  // folded
    uint32_t time;
    Source source;
};

// Records that Windows or a launcher keeps about things you opened.
class UsageIndex {
public:
    void add(std::wstring_view path, uint32_t time, Source source);
    void finish();  // sort and drop older duplicates
    const UsageRecord* file(std::wstring_view path) const;
    const UsageRecord* newestUnder(std::wstring_view dir) const;
    size_t size() const { return records_.size(); }

private:
    std::vector<UsageRecord> records_;
};

struct UsageEstimate {
    uint32_t lastUsed = 0;  // 0 = unknown
    Confidence confidence = Confidence::Low;
    S evidence = S::Count;
};

struct UsageFacts {
    uint32_t created = 0, modified = 0, accessed = 0;
    bool accessTracked = false;  // access dates are being recorded on this disk
    bool accessBulk = false;     // the whole folder was touched at once
    const UsageRecord* record = nullptr;
};

UsageEstimate estimateUsage(const UsageFacts& facts, uint32_t now);

// Are last-access dates alive on this disk? The Windows setting alone is not
// reliable, so this looks for files that were read recently without being
// written.
bool accessDatesLookAlive(const FileTree& tree, uint32_t now);

// True when nearly all files of a folder share one access time that is not
// their creation time: a virus scan, backup or indexer, not a person.
bool touchedInBulk(const FileTree& tree, NodeId file);

}  // namespace atlas
