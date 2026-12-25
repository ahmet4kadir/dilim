#include <algorithm>

#include "../src/core/history.h"
#include "../src/core/treemap.h"
#include "../src/core/vdf.h"
#include "support.h"

using namespace test;

TEST_SUITE("text") {
    TEST_CASE("long paths keep the name") {
        const auto within = [](size_t n) { return [n](std::wstring_view s) { return s.size() <= n; }; };
        const std::wstring p = L"C:\\Users\\alex\\Videos\\trip.mkv";
        CHECK(elidePath(p, within(99)) == p);
        CHECK(elidePath(p, within(23)) == L"C:\\\x2026\\Videos\\trip.mkv");
        CHECK(elidePath(p, within(15)) == L"C:\\\x2026\\trip.mkv");
        CHECK(elidePath(p, within(6)) == L"\x2026p.mkv");
        CHECK(elidePath(p, within(0)).size() == 2);
    }
    TEST_CASE("names survive the 8-bit round trip, even invalid UTF-16") {
        for (const std::wstring s : {L"plain.txt", L"\x15F\x131k\x00F6l.docx", L"\xD83D\xDE00 emoji", L"\xD800 lone high", L"lone low \xDC00", L""}) {
            CHECK(toWide(toWtf8(s)) == s);
        }
    }
    TEST_CASE("sizes") {
        setDecimalComma(false);
        CHECK(formatSize(0) == L"0 B");
        CHECK(formatSize(1023) == L"1023 B");
        CHECK(formatSize(1024) == L"1.00 KB");
        CHECK(formatSize(1536ull << 20) == L"1.50 GB");
        CHECK(formatSize(999ull << 30) == L"999 GB");
        CHECK(formatDelta(-1024) == L"\x2212" L"1.00 KB");
        CHECK(formatDelta(INT64_MIN).size() > 1);
        CHECK(formatCount(1234567) == L"1,234,567");
        setDecimalComma(true);
        CHECK(formatSize(1536) == L"1,50 KB");
        CHECK(formatCount(1234) == L"1.234");
        setDecimalComma(false);
    }
    TEST_CASE("paths") {
        CHECK(isSameOrUnder(L"C:\\Users\\a", L"c:\\users"));
        CHECK(isSameOrUnder(L"C:\\Users", L"C:\\Users\\"));
        CHECK_FALSE(isSameOrUnder(L"C:\\Users2\\a", L"C:\\Users"));
        CHECK(isSameOrUnder(L"C:\\x", L"C:\\"));
        CHECK(parentPath(L"C:\\x") == L"C:\\");
        CHECK(parentPath(L"C:\\x\\y") == L"C:\\x");
        CHECK(joinPath(L"C:\\", L"x") == L"C:\\x");
    }
    TEST_CASE("search folding knows the Turkish i") {
        CHECK(foldSearch(L"\x130STANBUL") == foldSearch(L"istanbul"));
        CHECK(foldSearch(L"\x0131\x015EIK") == foldSearch(L"i\x015Fik"));
    }
    TEST_CASE("every string has both languages and the same placeholders") {
        for (int i = 0; i < int(S::Count); ++i) {
            const std::wstring en = tr(S(i), Language::English), turkish = tr(S(i), Language::Turkish);
            CAPTURE(i);
            CHECK_FALSE(en.empty());
            CHECK_FALSE(turkish.empty());
            for (const wchar_t* p : {L"{0}", L"{1}", L"{2}", L"{3}"})
                CHECK((en.find(p) == std::wstring::npos) == (turkish.find(p) == std::wstring::npos));
        }
    }
    TEST_CASE("categories") {
        CHECK(categoryOf(L"movie.MKV") == Category::Video);
        CHECK(categoryOf(L"archive.tar.gz") == Category::Archives);
        CHECK(categoryOf(L".gitignore") == Category::Other);
        CHECK(categoryOf(L"noext") == Category::Other);
        CHECK(categoryOf(L"x.verylongextension") == Category::Other);
    }
    TEST_CASE("launcher files") {
        std::map<std::string, std::string> seen;
        readVdf("\"AppState\"\n{\n \"appid\" \"42\" // note\n \"Sub\" { \"path\" \"D:\\\\Games\" }\n}", [&](const auto& path, const auto& v) {
            std::string k;
            for (const auto& p : path) k += p + "/";
            seen[k] = v;
        });
        CHECK(seen["AppState/appid/"] == "42");
        CHECK(seen["AppState/Sub/path/"] == "D:\\Games");
        readVdf("\"a\" { { } \"", [](const auto&, const auto&) {});  // must not crash
        CHECK(jsonString(R"({"InstallLocation": "D:\\Games\\\u015Eehir", "x": 1})", "InstallLocation") == toWtf8(L"D:\\Games\\\x15E" L"ehir"));
        CHECK(jsonString(R"({"a": "InstallLocation", "b": "x"})", "InstallLocation").empty());
    }
}

TEST_SUITE("tree") {
    TEST_CASE("totals, paths and lookup") {
        FakeDisk d(L"D:\\");
        d.file(L"a\\one.bin", 100, 10);
        d.file(L"a\\b\\two.bin", 50, 5);
        d.file(L"three.bin", 7, 20);
        const auto t = d.build();
        CHECK(t->node(0).alloc == 157);
        CHECK(t->fileCount(0) == 3);
        CHECK(t->newest(0) == daysAgo(5));
        const NodeId two = t->find(L"d:\\A\\b\\TWO.bin");
        REQUIRE(two != kNoNode);
        CHECK(t->path(two) == L"D:\\a\\b\\two.bin");
        CHECK(t->find(L"D:\\a\\nope") == kNoNode);
        CHECK(t->find(L"E:\\a") == kNoNode);
        CHECK(t->isUnder(two, t->find(L"D:\\a")));
        CHECK_FALSE(t->isUnder(two, t->find(L"D:\\three.bin")));
    }
    TEST_CASE("hard links count once") {
        FakeDisk d(L"D:\\");
        d.file(L"x\\a.bin", 100).id = 77;
        d.file(L"y\\b.bin", 100).id = 77;
        d.file(L"y\\c.bin", 100).id = 78;
        CHECK(d.build()->node(0).alloc == 200);
    }
    TEST_CASE("removing a folder updates its parents") {
        FakeDisk d(L"D:\\");
        d.file(L"a\\b\\x", 10);
        d.file(L"a\\b\\y", 20);
        d.file(L"a\\z", 5);
        const auto t = d.build();
        const NodeId b = t->find(L"D:\\a\\b");
        t->remove(b);
        t->remove(b);  // twice is harmless
        CHECK(t->node(0).alloc == 5);
        CHECK(t->fileCount(0) == 1);
        CHECK(t->find(L"D:\\a\\b") == kNoNode);
    }
    TEST_CASE("very long names and sizes beyond 4 GB") {
        FakeDisk d(L"D:\\");
        const std::wstring name(255, L'\x15F');  // 510 bytes
        d.file(name, 0x123456789ABull);
        const auto t = d.build();
        CHECK(t->name(1) == name);
        CHECK(uint64_t(t->node(1).size) == 0x123456789ABull);
    }
}

TEST_SUITE("treemap") {
    TEST_CASE("squarify fills the area without overlap") {
        const std::vector<double> w{60, 30, 30, 20, 10, 5, 5, 1};
        const RectF area{10, 20, 400, 250};
        const auto r = squarify(w, area);
        REQUIRE(r.size() == w.size());
        double total = 0;
        for (size_t i = 0; i < r.size(); ++i) {
            total += double(r[i].w) * r[i].h;
            CHECK(r[i].x >= area.x - 0.01f);
            CHECK(r[i].y >= area.y - 0.01f);
            CHECK(r[i].x + r[i].w <= area.x + area.w + 0.01f);
            CHECK(r[i].y + r[i].h <= area.y + area.h + 0.01f);
            CHECK(double(r[i].w) * r[i].h == doctest::Approx(w[i] / 161 * 400 * 250).epsilon(0.001));
            for (size_t j = 0; j < i; ++j) {
                const float ox = std::min(r[i].x + r[i].w, r[j].x + r[j].w) - std::max(r[i].x, r[j].x);
                const float oy = std::min(r[i].y + r[i].h, r[j].y + r[j].h) - std::max(r[i].y, r[j].y);
                CHECK_FALSE((ox > 0.01f && oy > 0.01f));
            }
        }
        CHECK(total == doctest::Approx(400.0 * 250).epsilon(0.001));
        CHECK(squarify({}, area).empty());
        CHECK(squarify({1, 2}, {0, 0, 0, 0}).size() == 2);
    }
    TEST_CASE("nested layout and hit test") {
        FakeDisk d(L"D:\\");
        d.file(L"big\\movie.mkv", 700);
        d.file(L"big\\song.mp3", 200);
        d.file(L"small.txt", 100);
        const auto t = d.build();
        std::vector<TreemapCell> cells;
        layoutTreemap(*t, 0, 0, {0, 0, 500, 400}, {}, cells);
        CHECK(cells.size() == 4);
        const NodeId movie = t->find(L"D:\\big\\movie.mkv");
        const auto it = std::find_if(cells.begin(), cells.end(), [&](const auto& c) { return c.ref.node == movie; });
        REQUIRE(it != cells.end());
        const auto* hit = hitTest(cells, it->rect.x + it->rect.w / 2, it->rect.y + it->rect.h / 2);
        REQUIRE(hit);
        CHECK(hit->ref.node == movie);
        CHECK(hitTest(cells, 900, 900) == nullptr);
    }
    TEST_CASE("the cell budget holds") {
        FakeDisk d(L"D:\\");
        for (int i = 0; i < 3000; ++i) d.file(L"d" + std::to_wstring(i % 30) + L"\\f" + std::to_wstring(i), 1000);
        TreemapOptions o;
        o.maxCells = 200;
        o.minSide = 1;
        std::vector<TreemapCell> cells;
        layoutTreemap(*d.build(), 0, 0, {0, 0, 2000, 1500}, o, cells);
        CHECK(cells.size() <= 200 + 101);  // may finish the folder it is in
    }
}

TEST_SUITE("query") {
    TEST_CASE("wildcards") {
        CHECK(matchPattern(L"movie.mp4", L"*.mp4"));
        CHECK(matchPattern(L"a.b.c", L"a*c"));
        CHECK(matchPattern(L"abc", L"a?c"));
        CHECK_FALSE(matchPattern(L"abc", L"a?"));
        CHECK_FALSE(matchPattern(L"movie.mp4", L"*.mp3"));
        CHECK(matchPattern(L"", L"*"));
    }
    TEST_CASE("filters and top list") {
        FakeDisk c(L"C:\\"), d(L"D:\\");
        c.file(L"Users\\Backup.zip", 500, 800);
        c.file(L"Users\\new.zip", 900, 1);
        d.file(L"films\\backup.mkv", 700, 800);
        d.file(L"link.bin", 5000).flags = kLink;
        const auto tc = c.build();
        const auto td = d.build();
        const Forest f{tc.get(), td.get()};
        CHECK(query(f, {}, 10).count == 3);
        Filter q;
        q.text = L"BACKUP";
        auto r = query(f, q, 10);
        REQUIRE(r.top.size() == 2);
        CHECK(r.top[0].tree == 1);  // larger first, across disks
        CHECK(r.bytes == 1200);
        q.text = L"*.zip";
        q.modifiedBefore = daysAgo(365);
        CHECK(query(f, q, 10).count == 1);
        q = {};
        q.extension = "mkv";
        CHECK(query(f, q, 10).count == 1);
        CHECK(query(f, {}, 1).top.size() == 1);
        tc->remove(tc->find(L"C:\\Users"));
        CHECK(query(f, {}, 10).count == 1);  // contents of a removed folder are gone too
        const auto types = summarizeTypes(f);
        CHECK(types.bytes[int(Category::Archives)] == 0);
        CHECK(types.bytes[int(Category::Video)] == 700);
    }
    TEST_CASE("inside one folder, and as a tree") {
        FakeDisk c(L"C:\\"), d(L"D:\\");
        c.file(L"a\\deep\\one.zip", 500);
        c.file(L"a\\two.zip", 300);
        c.file(L"a\\note.txt", 900);
        c.file(L"b\\three.zip", 2000);
        c.file(L"c\\big.iso", 9000);
        d.file(L"four.zip", 100);
        const auto tc = c.build();
        const auto td = d.build();
        const Forest f{tc.get(), td.get()};
        const auto names = [&](const QueryResult& r, const wchar_t* folder) {
            std::wstring out;
            for (const NodeId id : browse(f, r, {0, tc->find(folder)})) out += std::wstring(tc->name(id)) + L" ";
            return out;
        };
        Filter q;
        q.under = {0, tc->find(L"C:\\a")};
        CHECK(query(f, q, 10).count == 3);
        q.text = L"zip";
        CHECK(query(f, q, 10).bytes == 800);
        q.under = {};
        const auto r = query(f, q, 10, nullptr, true);
        REQUIRE(r.folders.size() == 2);
        CHECK(r.folders[0].bytes[tc->dirIndex(0)] == 2800);
        CHECK(r.folders[0].count[tc->dirIndex(tc->find(L"C:\\a"))] == 2);
        CHECK(r.folders[1].bytes[td->dirIndex(0)] == 100);
        CHECK(names(r, L"C:\\") == L"b a ");  // largest match first; "c" has none
        CHECK(names(r, L"C:\\a") == L"deep two.zip ");
        const auto all = query(f, {}, 10, nullptr, true);
        CHECK(all.folders.empty());  // the tree itself has these totals
        CHECK(names(all, L"C:\\") == L"c b a ");
        CHECK(names(all, L"C:\\a") == L"deep note.txt two.zip ");
    }
}

TEST_SUITE("history") {
    TEST_CASE("snapshots survive saving") {
        FakeDisk d(L"D:\\");
        d.file(L"\x15F" L"ark\x131lar\\a.flac", 50ull << 20);
        d.file(L"tiny\\x", 10);
        Snapshot s = makeSnapshot(*d.build(), kNow);
        s.serial = 0xABCD1234;
        s.mft = true;
        s.used = 123;
        CHECK(s.folders.size() == 2);  // the root and one folder above the limit
        const auto back = parseSnapshot(serialize(s));
        REQUIRE(back);
        CHECK(back->serial == s.serial);
        CHECK(back->time == kNow);
        CHECK(back->mft);
        CHECK(back->folders[1].path == L"\x15F" L"ark\x131lar");
        CHECK(back->folders[1].bytes == 50ull << 20);
        CHECK(parseSnapshot(serialize(s), true)->folders.empty());
        for (const char* bad : {"", "Dilim 1\n", "Dilim 1\nC:\\\n1 2 3\n", "Dilim 2\nC:\\\n1 2 3 4 5 6 \n"}) CHECK_FALSE(parseSnapshot(bad));
    }
    TEST_CASE("growth is attributed to the folder that caused it") {
        constexpr uint64_t M = 1ull << 20;
        Snapshot a, b;
        a.folders = {{L"", 1000 * M}, {L"Users", 500 * M}, {L"Users\\Games", 100 * M}, {L"Users\\Old", 90 * M}};
        b.folders = {{L"", 1900 * M}, {L"Users", 1400 * M}, {L"Users\\Games", 1090 * M}, {L"Users\\Video", 20 * M}};
        const auto c = compare(a, b);
        REQUIRE(c.size() == 3);
        CHECK(c[0].path == L"Users\\Games");
        CHECK(c[0].delta() == int64_t(990 * M));
        CHECK(c[1].path == L"Users\\Old");
        CHECK(c[1].after == 0);
        CHECK(c[2].isNew);
        CHECK(compare(a, a).empty());
    }
}
