#include "../src/core/ntfs.h"
#include "support.h"

using namespace test;
using namespace dilim::ntfs;

namespace {
// Writes file records the way NTFS lays them out on disk.
class RecordBuilder {
public:
    RecordBuilder(bool directory, uint64_t base = 0) : r_(1024) {
        std::memcpy(r_.data(), "FILE", 4);
        put<uint16_t>(4, 0x30);
        put<uint16_t>(6, 3);
        put<uint16_t>(0x14, 0x38);
        put<uint16_t>(0x16, uint16_t(directory ? 3 : 1));
        put<uint64_t>(0x20, base ? base | (1ull << 48) : 0);
    }
    RecordBuilder& info(uint32_t attributes, int64_t time) {
        std::vector<uint8_t> v(0x30);
        for (const size_t o : {0, 8, 16, 24}) std::memcpy(v.data() + o, &time, 8);
        std::memcpy(v.data() + 0x20, &attributes, 4);
        return resident(0x10, v);
    }
    RecordBuilder& name(uint64_t parent, std::wstring_view n, uint8_t space = 1) {
        std::vector<uint8_t> v(0x42 + n.size() * 2);
        const uint64_t ref = parent | (5ull << 48);
        std::memcpy(v.data(), &ref, 8);
        v[0x40] = uint8_t(n.size());
        v[0x41] = space;
        std::memcpy(v.data() + 0x42, n.data(), n.size() * 2);
        return resident(0x30, v);
    }
    RecordBuilder& smallData(size_t n) { return resident(0x80, std::vector<uint8_t>(n, 'x')); }
    RecordBuilder& data(uint64_t allocated, uint64_t size, uint16_t flags = 0, uint64_t compressed = 0, bool named = false, uint64_t vcn = 0) {
        const size_t a = at_, header = flags ? 0x48 : 0x40, len = header + 8;
        put<uint32_t>(a, 0x80);
        put<uint32_t>(a + 4, uint32_t(len));
        r_[a + 8] = 1;
        r_[a + 9] = named ? 1 : 0;
        put<uint16_t>(a + 0x0C, flags);
        put<uint64_t>(a + 0x10, vcn);
        put<uint16_t>(a + 0x20, uint16_t(header));
        put<uint64_t>(a + 0x28, allocated);
        put<uint64_t>(a + 0x30, size);
        if (flags) put<uint64_t>(a + 0x40, compressed);
        r_[a + header] = 0x11, r_[a + header + 1] = 4, r_[a + header + 2] = 9;  // 4 clusters at 9
        at_ += len;
        return *this;
    }
    RecordBuilder& reparse(uint32_t tag) {
        std::vector<uint8_t> v(8);
        std::memcpy(v.data(), &tag, 4);
        return resident(0xC0, v);
    }
    std::vector<uint8_t> finish() {
        put<uint32_t>(at_, 0xFFFFFFFF);
        put<uint32_t>(0x18, uint32_t(at_ + 8));
        // Update sequence: the last two bytes of each sector move to the header.
        put<uint16_t>(0x30, 0xBEEF);
        for (int i = 0; i < 2; ++i) {
            std::memcpy(r_.data() + 0x32 + i * 2, r_.data() + (i + 1) * 512 - 2, 2);
            put<uint16_t>((i + 1) * 512 - 2, 0xBEEF);
        }
        return r_;
    }

private:
    template <typename T>
    void put(size_t at, T v) { std::memcpy(r_.data() + at, &v, sizeof v); }
    RecordBuilder& resident(uint32_t type, const std::vector<uint8_t>& v) {
        const size_t len = (0x18 + v.size() + 7) / 8 * 8;
        REQUIRE(at_ + len + 8 <= r_.size());
        put<uint32_t>(at_, type);
        put<uint32_t>(at_ + 4, uint32_t(len));
        put<uint32_t>(at_ + 0x10, uint32_t(v.size()));
        put<uint16_t>(at_ + 0x14, 0x18);
        std::memcpy(r_.data() + at_ + 0x18, v.data(), v.size());
        at_ += len;
        return *this;
    }
    std::vector<uint8_t> r_;
    size_t at_ = 0x38;
};

Record parsed(std::vector<uint8_t> raw) {
    Record r;
    REQUIRE(applyFixups(raw, 512));
    REQUIRE(parseRecord(raw, r, true));
    return r;
}
const int64_t kTime = filetimeFromUnix(kNow);
}  // namespace

TEST_SUITE("ntfs") {
    TEST_CASE("run lists") {
        // 0x18 clusters at 0x342573, then 0x10 clusters 0x20 lower, then a hole
        const uint8_t bytes[] = {0x31, 0x18, 0x73, 0x25, 0x34, 0x11, 0x10, 0xE0, 0x01, 0x05, 0x00};
        const auto runs = decodeRuns(bytes, 0);
        REQUIRE(runs);
        REQUIRE(runs->size() == 3);
        CHECK((*runs)[0].lcn == 0x342573);
        CHECK((*runs)[1].lcn == 0x342573 - 0x20);
        CHECK((*runs)[1].vcn == 0x18);
        CHECK((*runs)[2].lcn == -1);
        const uint8_t cut[] = {0x31, 0x18, 0x73};
        CHECK_FALSE(decodeRuns(cut, 0));
        const uint8_t before[] = {0x11, 0x10, 0xE0, 0x00};  // before the start of the disk
        CHECK_FALSE(decodeRuns(before, 0));
    }
    TEST_CASE("an ordinary file") {
        const auto r = parsed(RecordBuilder(false).info(0x22, kTime).name(5, L"REPORT~1.PDF", 2).name(5, L"report 2026.pdf").data(16384, 15000).finish());
        CHECK(r.inUse);
        CHECK_FALSE(r.directory);
        REQUIRE(r.names.size() == 1);  // the 8.3 alias is dropped
        CHECK(r.names[0].name == L"report 2026.pdf");
        CHECK(r.names[0].parent == 5);
        CHECK(r.size == 15000);
        CHECK(r.alloc == 16384);
        CHECK(unixFromFiletime(r.modified) == kNow);
        REQUIRE(r.dataRuns.size() == 1);
        CHECK(r.dataRuns[0].lcn == 9);
    }
    TEST_CASE("extended attributes do not make a cloud file") {
        CHECK(parsed(RecordBuilder(false).info(0x40020, kTime).finish()).attributes == 0x20);
        CHECK(parsed(RecordBuilder(false).info(0x400020, kTime).finish()).attributes == 0x400020);
    }
    TEST_CASE("resident, sparse and named streams") {
        CHECK(parsed(RecordBuilder(false).smallData(100).finish()).alloc == 0);
        CHECK(parsed(RecordBuilder(false).smallData(100).finish()).size == 100);
        const auto sparse = parsed(RecordBuilder(false).data(1 << 20, 1 << 20, 0x8000, 4096).finish());
        CHECK(sparse.size == 1 << 20);
        CHECK(sparse.alloc == 4096);
        const auto named = parsed(RecordBuilder(false).smallData(10).data(8192, 8000, 0, 0, true).finish());
        CHECK(named.size == 10);
        CHECK(named.alloc == 8192);
        CHECK(parsed(RecordBuilder(false, 40).data(8192, 8000, 0, 0, false, 16).finish()).hasSize == false);  // continuation
    }
    TEST_CASE("damaged records are refused, never read out of bounds") {
        auto good = RecordBuilder(false).info(0, kTime).name(5, L"file.bin").data(4096, 4000).finish();
        auto torn = good;
        torn[1022] ^= 1;
        CHECK_FALSE(applyFixups(torn, 512));
        REQUIRE(applyFixups(good, 512));
        // Flip every byte in turn; the parser may accept or refuse, but must
        // stay inside the buffer (checked by the debug build).
        Record r;
        for (size_t i = 0; i < 0x180; ++i)
            for (const uint8_t v : {uint8_t(0), uint8_t(0x7F), uint8_t(0xFF)}) {
                auto bad = good;
                bad[i] = v;
                parseRecord(bad, r, true);
            }
        for (size_t n = 0; n < good.size(); n += 7) parseRecord(std::span(good).first(n), r, true);
    }
    TEST_CASE("building the tree") {
        Assembler a(4);  // grows on demand
        const auto add = [&](uint64_t n, std::vector<uint8_t> raw) { a.add(n, parsed(std::move(raw))); };
        add(5, RecordBuilder(true).info(0x16, kTime).name(5, L".").finish());
        add(40, RecordBuilder(true).info(0x10, kTime).name(5, L"docs").finish());
        add(41, RecordBuilder(false).info(0x20, kTime).name(40, L"a.txt").name(5, L"hardlink.txt").data(4096, 4000).finish());
        add(43, RecordBuilder(false, 42).data(1 << 20, 1000000).finish());  // extension record comes first
        add(42, RecordBuilder(false).info(0x20, kTime).name(40, L"split.bin").finish());
        add(44, RecordBuilder(true).info(0x410, kTime).name(5, L"junction").reparse(0xA0000003).finish());
        add(45, RecordBuilder(false).info(0x400000 | 0x400, kTime).name(40, L"cloud.mp4").data(1 << 30, 1 << 30, 0x8000, 0).reparse(0x9000601A).finish());
        add(46, RecordBuilder(false).info(0x20, kTime).name(999, L"orphan").data(4096, 10).finish());
        FileTree t(L"C:\\");
        CHECK(a.build(t) == 4);
        t.finish();
        CHECK(t.node(0).alloc == 4096 + (1 << 20));  // hard link once, cloud file not at all
        CHECK(t.node(t.find(L"C:\\docs\\split.bin")).size == 1000000);
        CHECK((t.node(t.find(L"C:\\junction")).flags & kLink) != 0);
        const auto& cloud = t.node(t.find(L"C:\\docs\\cloud.mp4"));
        CHECK((cloud.flags & kCloud) != 0);
        CHECK((cloud.flags & kLink) == 0);
        CHECK(cloud.alloc == 0);
        CHECK(t.find(L"C:\\orphan") == kNoNode);
        const bool one = t.node(t.find(L"C:\\hardlink.txt")).flags & kHardLinkDup, two = t.node(t.find(L"C:\\docs\\a.txt")).flags & kHardLinkDup;
        CHECK(one != two);
    }
}
