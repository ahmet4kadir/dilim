// Parser for NTFS file records ($MFT). Works on byte buffers only, so it can
// be tested without a disk. Every offset is bounds-checked: the input is raw
// disk content and must never be trusted.
#pragma once
#include <memory>
#include <optional>

#include "tree.h"

namespace dilim::ntfs {

struct Run {
    uint64_t vcn, length;  // in clusters
    int64_t lcn;           // -1 = sparse
};

struct NameLink {
    uint64_t parent = 0;  // record number
    std::wstring name;
};

struct Record {
    uint64_t base = 0;  // != 0: extension record of another file
    bool inUse = false, directory = false;
    bool hasInfo = false, hasSize = false, hasAttributeList = false;
    uint32_t attributes = 0;
    int64_t created = 0, modified = 0, accessed = 0;  // FILETIME
    uint64_t size = 0;
    uint64_t alloc = 0;  // all data streams held by this record
    uint32_t reparseTag = 0;
    std::vector<NameLink> names;  // one per hard link, DOS aliases removed
    std::vector<Run> dataRuns;    // only filled when requested
};

// Verifies the signature and undoes the update-sequence protection in place.
bool applyFixups(std::span<uint8_t> record, uint32_t bytesPerSector);
std::optional<std::vector<Run>> decodeRuns(std::span<const uint8_t> bytes, uint64_t firstVcn);
// `record` must already be fixed up. Returns false when it is malformed.
bool parseRecord(std::span<const uint8_t> record, Record& out, bool wantDataRuns = false);

// Collects records in any order and then builds the tree.
class Assembler {
public:
    explicit Assembler(size_t expectedRecords);
    void add(uint64_t number, const Record& r);
    // Returns the number of files placed into the tree.
    uint64_t build(FileTree& tree);

private:
    struct Item {
        uint32_t parent;
        uint32_t name;  // offset into names_, 0 = none
        uint32_t mtime, atime;
        uint64_t size, alloc;
        uint16_t createdDay;
        uint8_t flags;
        bool used;
    };
    struct ExtraLink {
        uint32_t record, parent, name;
    };
    uint32_t storeName(std::wstring_view name);
    std::wstring loadName(uint32_t offset) const;

    std::vector<Item> items_;
    std::vector<ExtraLink> links_;
    std::string names_;
};

}  // namespace dilim::ntfs
