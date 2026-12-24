#include "ntfs.h"

#include <algorithm>

#include "scanflags.h"
#include "text.h"

namespace dilim::ntfs {
namespace {
template <typename T>
bool read(std::span<const uint8_t> b, size_t at, T& out) {
    if (at > b.size() || b.size() - at < sizeof(T)) return false;
    std::memcpy(&out, b.data() + at, sizeof(T));
    return true;
}
constexpr uint64_t kRecordMask = 0xFFFFFFFFFFFFull;
constexpr uint64_t kRootRecord = 5;

enum AttributeType : uint32_t {
    kStandardInformation = 0x10,
    kAttributeList = 0x20,
    kFileName = 0x30,
    kData = 0x80,
    kReparsePoint = 0xC0,
    kEnd = 0xFFFFFFFF,
};
}  // namespace

bool applyFixups(std::span<uint8_t> r, uint32_t sector) {
    uint32_t magic;
    uint16_t usaOffset, usaCount;
    if (!read<uint32_t>(r, 0, magic) || magic != 0x454C4946 /* "FILE" */) return false;
    if (!read<uint16_t>(r, 4, usaOffset) || !read<uint16_t>(r, 6, usaCount)) return false;
    if (sector < 2 || usaCount < 2 || size_t(usaCount - 1) * sector > r.size()) return false;
    if (size_t(usaOffset) + usaCount * 2u > r.size()) return false;
    uint16_t expected;
    read<uint16_t>(r, usaOffset, expected);
    for (uint16_t i = 1; i < usaCount; ++i) {
        uint8_t* tail = r.data() + size_t(i) * sector - 2;
        if (std::memcmp(tail, &expected, 2) != 0) return false;  // torn write
        std::memcpy(tail, r.data() + usaOffset + i * 2u, 2);
    }
    return true;
}

std::optional<std::vector<Run>> decodeRuns(std::span<const uint8_t> b, uint64_t vcn) {
    std::vector<Run> runs;
    int64_t lcn = 0;
    size_t at = 0;
    while (at < b.size() && b[at] != 0) {
        const unsigned lenBytes = b[at] & 0xF, offBytes = b[at] >> 4;
        ++at;
        if (lenBytes == 0 || lenBytes > 8 || offBytes > 8 || b.size() - at < size_t(lenBytes) + offBytes) return std::nullopt;
        uint64_t len = 0;
        for (unsigned i = 0; i < lenBytes; ++i) len |= uint64_t(b[at + i]) << (8 * i);
        at += lenBytes;
        int64_t delta = 0;
        if (offBytes) {
            uint64_t raw = 0;
            for (unsigned i = 0; i < offBytes; ++i) raw |= uint64_t(b[at + i]) << (8 * i);
            if (offBytes < 8 && (raw >> (8 * offBytes - 1)) & 1) raw |= ~0ull << (8 * offBytes);  // sign-extend
            delta = static_cast<int64_t>(raw);
            at += offBytes;
            lcn += delta;
            if (lcn < 0) return std::nullopt;
        }
        if (len == 0 || len > (1ull << 48)) return std::nullopt;
        runs.push_back({vcn, len, offBytes ? lcn : -1});
        vcn += len;
    }
    return runs;
}

bool parseRecord(std::span<const uint8_t> r, Record& out, bool wantRuns) {
    out = Record{};
    uint16_t firstAttribute, flags;
    uint32_t used;
    uint64_t base;
    if (!read<uint16_t>(r, 0x14, firstAttribute) || !read<uint16_t>(r, 0x16, flags) || !read<uint32_t>(r, 0x18, used) ||
        !read<uint64_t>(r, 0x20, base))
        return false;
    out.inUse = flags & 1;
    out.directory = flags & 2;
    out.base = base & kRecordMask;
    if (!out.inUse) return true;
    if (used > r.size()) return false;
    r = r.first(used);

    std::wstring dosOnly;
    for (size_t at = firstAttribute;;) {
        uint32_t type, length;
        if (!read<uint32_t>(r, at, type) || type == kEnd) break;
        if (!read<uint32_t>(r, at + 4, length) || length < 0x18 || length > r.size() - at) return false;
        const auto a = r.subspan(at, length);
        const bool nonResident = a[8] != 0;
        const uint8_t nameLength = a[9];

        std::span<const uint8_t> value;
        if (!nonResident) {
            uint32_t size;
            uint16_t offset;
            read<uint32_t>(a, 0x10, size);
            read<uint16_t>(a, 0x14, offset);
            if (offset > a.size() || size > a.size() - offset) return false;
            value = a.subspan(offset, size);
        }

        switch (type) {
        case kStandardInformation:
            if (!nonResident && value.size() >= 0x24) {
                read<int64_t>(value, 0x00, out.created);
                read<int64_t>(value, 0x08, out.modified);
                read<int64_t>(value, 0x18, out.accessed);
                read<uint32_t>(value, 0x20, out.attributes);
                // On disk this bit means "has extended attributes". Only in
                // folder listings does Windows use it for cloud files.
                out.attributes &= ~kAttrRecallOnOpen;
                out.hasInfo = true;
            }
            break;
        case kAttributeList:
            out.hasAttributeList = true;
            break;
        case kFileName:
            if (!nonResident && value.size() >= 0x42) {
                const uint8_t chars = value[0x40], space = value[0x41];
                if (value.size() < 0x42 + size_t(chars) * 2) return false;
                NameLink link;
                read<uint64_t>(value, 0, link.parent);
                link.parent &= kRecordMask;
                link.name.resize(chars);
                std::memcpy(link.name.data(), value.data() + 0x42, size_t(chars) * 2);
                if (space != 2) out.names.push_back(std::move(link));  // 2 = 8.3 alias
            }
            break;
        case kData: {
            if (!nonResident) {
                if (nameLength == 0) {
                    out.size = value.size();
                    out.hasSize = true;
                }
                break;  // resident data lives inside the MFT record itself
            }
            uint64_t startVcn = 0, allocated = 0, real = 0, compressed = 0;
            uint16_t runOffset = 0, attributeFlags = 0;
            read<uint64_t>(a, 0x10, startVcn);
            read<uint16_t>(a, 0x20, runOffset);
            read<uint16_t>(a, 0x0C, attributeFlags);
            if (startVcn == 0) {
                if (!read<uint64_t>(a, 0x28, allocated) || !read<uint64_t>(a, 0x30, real)) return false;
                // Compressed (0x0001) and sparse (0x8000) streams carry the
                // space they really occupy in an extra field.
                if ((attributeFlags & 0x8001) && read<uint64_t>(a, 0x40, compressed)) allocated = compressed;
                out.alloc += allocated;
                if (nameLength == 0) {
                    out.size = real;
                    out.hasSize = true;
                }
            }
            if (wantRuns && nameLength == 0) {
                if (runOffset > a.size()) return false;
                auto runs = decodeRuns(a.subspan(runOffset), startVcn);
                if (!runs) return false;
                out.dataRuns.insert(out.dataRuns.end(), runs->begin(), runs->end());
            }
            break;
        }
        case kReparsePoint:
            if (!nonResident) read<uint32_t>(value, 0, out.reparseTag);
            break;
        }
        at += length;
    }
    return true;
}

Assembler::Assembler(size_t expected) {
    items_.resize(expected);
    names_.reserve(expected * 20);
    names_.push_back('\0');
}

uint32_t Assembler::storeName(std::wstring_view name) {
    const uint32_t at = static_cast<uint32_t>(names_.size());
    const size_t lengthAt = names_.size();
    names_.append(2, '\0');
    appendWtf8(names_, name);
    const size_t len = names_.size() - lengthAt - 2;
    names_[lengthAt] = static_cast<char>(len & 0xFF);
    names_[lengthAt + 1] = static_cast<char>(len >> 8);
    return at;
}
std::wstring Assembler::loadName(uint32_t at) const {
    const size_t len = static_cast<uint8_t>(names_[at]) | (static_cast<uint8_t>(names_[at + 1]) << 8);
    return toWide(std::string_view(names_).substr(at + 2, len));
}

void Assembler::add(uint64_t number, const Record& r) {
    if (!r.inUse) return;
    const uint64_t target = r.base ? r.base : number;
    if (target > 0xFFFFFFF0) return;
    if (target >= items_.size()) items_.resize(std::max<size_t>(target + 1, items_.size() * 5 / 4));
    Item& it = items_[target];
    if (!r.base) {
        it.used = true;
        if (r.directory) it.flags |= kDir;
    }
    if (r.hasInfo) {
        it.mtime = unixFromFiletime(r.modified);
        it.atime = unixFromFiletime(r.accessed);
        it.createdDay = static_cast<uint16_t>(unixFromFiletime(r.created) / kDay);
        it.flags |= flagsFromAttributes(r.attributes);
    }
    if (r.reparseTag) it.flags |= flagsFromReparseTag(r.reparseTag);
    if (r.hasSize) it.size = r.size;
    it.alloc += r.alloc;
    for (const auto& link : r.names) {
        if (link.parent > 0xFFFFFFF0) continue;
        const uint32_t parent = static_cast<uint32_t>(link.parent), name = storeName(link.name);
        if (!it.name) {
            it.parent = parent;
            it.name = name;
        } else {
            links_.push_back({static_cast<uint32_t>(target), parent, name});
        }
    }
}

uint64_t Assembler::build(FileTree& tree) {
    // Group children by parent with a counting sort.
    const size_t n = items_.size();
    std::vector<uint32_t> start(n + 1);
    const auto placeable = [&](uint32_t rec, uint32_t parent) {
        return items_[rec].used && parent < n && items_[parent].used && (items_[parent].flags & kDir) && rec != kRootRecord;
    };
    for (uint32_t i = 0; i < n; ++i)
        if (items_[i].name && placeable(i, items_[i].parent)) ++start[items_[i].parent + 1];
    for (const auto& l : links_)
        if (placeable(l.record, l.parent)) ++start[l.parent + 1];
    for (size_t i = 0; i < n; ++i) start[i + 1] += start[i];
    // The top bit marks an entry of links_ instead of items_.
    constexpr uint32_t kIsLink = 0x80000000;
    std::vector<uint32_t> order(start[n]);
    {
        std::vector<uint32_t> cursor(start.begin(), start.end() - 1);
        for (uint32_t i = 0; i < n; ++i)
            if (items_[i].name && placeable(i, items_[i].parent)) order[cursor[items_[i].parent]++] = i;
        for (uint32_t i = 0; i < links_.size(); ++i)
            if (placeable(links_[i].record, links_[i].parent)) order[cursor[links_[i].parent]++] = i | kIsLink;
    }

    if (n <= kRootRecord || !items_[kRootRecord].used) return 0;
    uint64_t files = 0;
    std::vector<std::pair<uint32_t, NodeId>> pending{{uint32_t(kRootRecord), FileTree::root()}}, next;
    ChildBatch batch;
    while (!pending.empty()) {
        next.clear();
        for (const auto& [record, node] : pending) {
            const uint32_t from = start[record], to = start[record + 1];
            if (from == to) continue;
            batch.clear();
            for (uint32_t k = from; k < to; ++k) {
                const bool extra = order[k] & kIsLink;
                const uint32_t index = order[k] & ~kIsLink;
                const uint32_t rec = extra ? links_[index].record : index;
                const Item& it = items_[rec];
                const std::wstring name = loadName(extra ? links_[index].name : it.name);
                Entry e;
                e.name = name;
                e.mtime = it.mtime;
                e.atime = it.atime;
                e.createdDay = it.createdDay;
                e.flags = it.flags;
                if (!(it.flags & kDir)) {
                    e.size = it.size;
                    e.alloc = it.alloc;
                    e.fileId = rec;  // lets the tree count hard links once
                    ++files;
                } else {
                    if (extra) continue;  // folders cannot have hard links; corrupt data
                    e.flags &= ~kCloud;   // the listing is right here in the MFT
                }
                batch.add(e);
            }
            const NodeId first = tree.addChildren(node, batch);
            for (uint32_t i = 0, k = from; k < to; ++k) {
                const bool extra = order[k] & kIsLink;
                const uint32_t rec = extra ? links_[order[k] & ~kIsLink].record : order[k];
                if (extra && (items_[rec].flags & kDir)) continue;
                if ((items_[rec].flags & kDir) && !(items_[rec].flags & kLink)) next.push_back({rec, first + i});
                ++i;
            }
        }
        pending.swap(next);
    }
    return files;
}

}  // namespace dilim::ntfs
