// These tests touch the real file system, but only inside a folder with a
// random name that they create under %TEMP% and remove again.
#include <algorithm>
#include <objbase.h>
#include <winioctl.h>

#include <filesystem>
#include <fstream>

#include "../src/mcp/tools.h"
#include "../src/platform/deleter.h"
#include "../src/platform/duplicates.h"
#include "../src/platform/environment.h"
#include "../src/platform/export.h"
#include "../src/platform/mover.h"
#include "../src/platform/scanner.h"
#include "../src/platform/store.h"
#include "support.h"

using namespace test;
namespace fs = std::filesystem;

namespace {

class Sandbox {
public:
    std::wstring root;
    Sandbox() {
        GUID g;
        REQUIRE(SUCCEEDED(CoCreateGuid(&g)));
        wchar_t id[40];
        StringFromGUID2(g, id, 40);
        wchar_t temp[MAX_PATH], full[1024];
        GetTempPathW(MAX_PATH, temp);
        GetLongPathNameW(temp, full, 1024);
        root = std::wstring(full) + L"DilimTest-" + std::wstring(id + 1, 36);
        REQUIRE(fs::create_directory(root));
    }
    ~Sandbox() {
        binned(true);
        std::error_code e;
        fs::remove_all(L"\\\\?\\" + root, e);
    }
    std::wstring write(const std::wstring& name, const std::string& data) const {
        const std::wstring p = root + L"\\" + name;
        fs::create_directories(L"\\\\?\\" + std::wstring(parentPath(p)));
        std::ofstream(fs::path(L"\\\\?\\" + p), std::ios::binary) << data;
        return p;
    }
    // Original paths of our items in the Recycle Bin. With `purge`, removes
    // exactly those items again, so tests leave nothing behind.
    std::vector<std::wstring> binned(bool purge = false) const {
        std::vector<std::wstring> out;
        std::error_code e;
        const std::wstring bin = root.substr(0, 3) + L"$Recycle.Bin";
        for (fs::directory_iterator sid(bin, e), end; !e && sid != end; sid.increment(e)) {
            std::error_code e2;
            for (fs::directory_iterator f(sid->path(), fs::directory_options::skip_permission_denied, e2); !e2 && f != end; f.increment(e2)) {
                const std::wstring name = f->path().filename();
                if (!name.starts_with(L"$I")) continue;
                const std::string info = readFile(f->path(), 8192);
                if (info.size() < 28 || info[0] != 2) continue;
                std::wstring original((info.size() - 28) / 2, L'\0');
                std::memcpy(original.data(), info.data() + 28, original.size() * 2);
                original.resize(std::wcslen(original.c_str()));
                if (!isSameOrUnder(original, root)) continue;
                out.push_back(original);
                if (purge) {
                    std::error_code e3;
                    fs::remove_all(sid->path() / (L"$R" + name.substr(2)), e3);
                    fs::remove(f->path(), e3);
                }
            }
        }
        return out;
    }
};

bool makeJunction(const std::wstring& link, const std::wstring& target) {
    if (!CreateDirectoryW(link.c_str(), nullptr)) return false;
    Handle h(CreateFileW(link.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, nullptr));
    const std::wstring sub = L"\\??\\" + target;
    const USHORT bytes = USHORT(sub.size() * 2);
    std::vector<uint8_t> b(16 + bytes + 4);
    const DWORD tag = IO_REPARSE_TAG_MOUNT_POINT;
    const USHORT length = USHORT(b.size() - 8), printAt = USHORT(bytes + 2);
    std::memcpy(&b[0], &tag, 4);
    std::memcpy(&b[4], &length, 2);
    std::memcpy(&b[10], &bytes, 2);
    std::memcpy(&b[12], &printAt, 2);
    std::memcpy(&b[16], sub.data(), bytes);
    DWORD got;
    return h && DeviceIoControl(h.h, FSCTL_SET_REPARSE_POINT, b.data(), DWORD(b.size()), nullptr, 0, &got, nullptr);
}

DeleteItem itemFor(const std::wstring& path) {
    WIN32_FILE_ATTRIBUTE_DATA a{};
    GetFileAttributesExW(extendedPath(path).c_str(), GetFileExInfoStandard, &a);
    DeleteItem i;
    i.path = path;
    i.folder = a.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY;
    i.size = (uint64_t(a.nFileSizeHigh) << 32) | a.nFileSizeLow;
    i.mtime = unixFromFiletime((int64_t(a.ftLastWriteTime.dwHighDateTime) << 32) | a.ftLastWriteTime.dwLowDateTime);
    return i;
}
bool exists(const std::wstring& p) { return GetFileAttributesW(extendedPath(p).c_str()) != INVALID_FILE_ATTRIBUTES; }

ScanResult scanFolder(const std::wstring& root) {
    ScanProgress p;
    return scan(root, {.allowMft = false, .gentle = false}, p);
}
}  // namespace

TEST_SUITE("mcp") {
    TEST_CASE("using every tool on a real folder changes nothing in it") {
        const Sandbox box, data;
        box.write(L"films\\old.mkv", std::string(300'000, 'x'));
        box.write(L"cache\\a.tmp", std::string(70'000, 'y'));
        // Dates are asked of each item itself: a folder listing shows them late.
        const auto state = [&] {
            std::vector<std::tuple<std::wstring, uint64_t, fs::file_time_type, std::string>> out;
            for (const auto& e : fs::recursive_directory_iterator(box.root))
                out.emplace_back(e.path().wstring(), e.is_directory() ? 0 : e.file_size(), fs::last_write_time(e.path()), e.is_directory() ? "" : readFile(e.path(), 1 << 20));
            return out;
        };
        const auto before = state();
        const auto store = std::make_shared<const Store>(data.root);
        mcp::Toolbox tools(mcp::realSources(store));
        const auto args = [&](const char* key, const std::wstring& v) { return Json::object({{key, v}}); };
        const Json scan = tools.call("scan_disk", args("path", box.root));
        REQUIRE(scan.find("status")->string() == "ready");
        CHECK(scan.find("files")->number() == 2);
        CHECK(tools.call("list_folder", args("path", box.root)).find("entries")->items().size() == 2);
        CHECK(tools.call("find_files", args("extension", L"mkv")).find("matches")->number() == 1);
        tools.call("list_disks", Json::object());
        tools.call("file_types", Json::object());
        tools.call("cleanup_suggestions", Json::object());
        tools.call("disk_health", Json::object());
        CHECK_THROWS_AS(tools.call("what_grew", args("disk", box.root.substr(0, 3))), mcp::ToolError);
        Json item = args("path", box.root + L"\\films\\old.mkv"), items = Json::array(), call = Json::object();
        item.set("reason", "old");
        items.add(std::move(item));
        call.set("items", std::move(items));
        CHECK(tools.call("suggest_cleanup", call).find("listed")->items().size() == 1);
        const auto after = state();
        REQUIRE(after.size() == before.size());
        for (size_t i = 0; i < after.size(); ++i) {
            CHECK(std::get<0>(after[i]) == std::get<0>(before[i]));
            CHECK(std::get<1>(after[i]) == std::get<1>(before[i]));
            CHECK_MESSAGE(std::get<2>(after[i]) == std::get<2>(before[i]), toWtf8(std::get<0>(after[i])), " time moved by ", (std::get<2>(after[i]) - std::get<2>(before[i])).count(), " x100 ns");
            CHECK(std::get<3>(after[i]) == std::get<3>(before[i]));
        }
        CHECK(box.binned().empty());
        CHECK(store->proposals().size() == 1);
    }
}

TEST_SUITE("platform") {
    TEST_CASE("scanning a folder with links, long paths and odd names") {
        const Sandbox s;
        const Sandbox outside;
        outside.write(L"secret.bin", std::string(500000, 'x'));
        s.write(L"a\\one.bin", std::string(100000, '1'));
        s.write(L"a\\\x15F\x131k \xD83D\xDE00.txt", "hi");
        std::wstring deep;
        for (int i = 0; i < 12; ++i) deep += std::wstring(40, wchar_t(L'a' + i)) + L"\\";
        s.write(deep + L"deep.bin", std::string(20000, 'd'));
        REQUIRE(CreateHardLinkW((s.root + L"\\hard.bin").c_str(), (s.root + L"\\a\\one.bin").c_str(), nullptr));
        REQUIRE(makeJunction(s.root + L"\\junction", outside.root));
        REQUIRE(makeJunction(s.root + L"\\loop", s.root));

        const auto r = scanFolder(s.root);
        const auto& t = *r.tree;
        CHECK(t.fileCount(0) == 4);
        CHECK(t.node(0).size == 100000 + 2 + 20000);  // hard link once, junctions not followed
        CHECK(t.find(s.root + L"\\" + deep + L"deep.bin") != kNoNode);
        CHECK(t.find(s.root + L"\\a\\\x15F\x131k \xD83D\xDE00.txt") != kNoNode);
        CHECK((t.node(t.find(s.root + L"\\junction")).flags & kLink) != 0);
        CHECK(t.find(s.root + L"\\junction\\secret.bin") == kNoNode);
        CHECK(t.node(t.find(s.root + L"\\a\\one.bin")).alloc % 4096 == 0);
    }
    TEST_CASE("compressed and sparse files count what they occupy") {
        const Sandbox s;
        const std::wstring p = s.write(L"sparse.bin", "x");
        {
            Handle h(CreateFileW(p.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr));
            DWORD got;
            REQUIRE(DeviceIoControl(h.h, FSCTL_SET_SPARSE, nullptr, 0, nullptr, 0, &got, nullptr));
            LARGE_INTEGER end;
            end.QuadPart = 64 << 20;
            REQUIRE(SetFilePointerEx(h.h, end, nullptr, FILE_BEGIN));
            REQUIRE(SetEndOfFile(h.h));
        }
        const auto r = scanFolder(s.root);
        const auto& n = r.tree->node(r.tree->find(p));
        CHECK(n.size == 64 << 20);
        CHECK(n.alloc < 1 << 20);
    }
    TEST_CASE("cancelling stops the scan") {
        ScanProgress p;
        p.cancel = true;
        const auto r = scan(L"C:\\", {.allowMft = false}, p);
        CHECK(r.cancelled);
        CHECK(r.seconds < 2);
    }
    TEST_CASE("a missing folder is reported, not fatal") {
        const Sandbox s;
        CHECK(scanFolder(s.root + L"\\nope").tree->deniedCount() == 1);
    }
    TEST_CASE("duplicates are compared by content and access dates stay") {
        const Sandbox s;
        std::string big(300000, 'a'), other = big;
        other[150000] = 'b';  // differs only in the middle
        const auto a = s.write(L"a.bin", big);
        s.write(L"sub\\b.bin", big);
        s.write(L"c.bin", other);
        const uint32_t old = 1'600'000'000;
        {
            Handle h(CreateFileW(a.c_str(), FILE_WRITE_ATTRIBUTES, 0, nullptr, OPEN_EXISTING, 0, nullptr));
            const int64_t f = filetimeFromUnix(old);
            const FILETIME ft{DWORD(f), DWORD(f >> 32)};
            REQUIRE(SetFileTime(h.h, nullptr, &ft, nullptr));
        }
        const auto r = scanFolder(s.root);
        KnownPaths known = fakePaths();
        const Protection protection(known);
        RuleInput in;
        in.forest = {r.tree.get()};
        in.protection = &protection;
        // The sandbox lies in another user's folder as far as the fake paths go,
        // so build the candidate group by hand.
        const std::vector<std::vector<NodeRef>> group{{{0, r.tree->find(a)}, {0, r.tree->find(s.root + L"\\sub\\b.bin")}, {0, r.tree->find(s.root + L"\\c.bin")}}};
        DuplicateProgress p;
        const auto sets = confirmDuplicates(in.forest, group, false, p);
        REQUIRE(sets.size() == 1);
        CHECK(sets[0].size() == 2);
        CHECK(p.bytesRead > 600000);
        WIN32_FILE_ATTRIBUTE_DATA d{};
        REQUIRE(GetFileAttributesExW(a.c_str(), GetFileExInfoStandard, &d));
        CHECK(unixFromFiletime((int64_t(d.ftLastAccessTime.dwHighDateTime) << 32) | d.ftLastAccessTime.dwLowDateTime) == old);
    }
    TEST_CASE("settings and history on disk") {
        const Sandbox s;
        const Store store(s.root + L"\\data");
        Settings x = store.loadSettings();
        CHECK(x.unusedDays == 180);
        x.theme = 2;
        x.unusedDays = 365;
        x.excluded = {L"D:\\Aile = \x015Fema", L"C:\\x"};
        store.saveSettings(x);
        CHECK(store.loadSettings().theme == 2);
        CHECK(store.loadSettings().unusedDays == 365);
        CHECK(store.loadSettings().excluded == x.excluded);
        for (uint32_t i = 0; i < 45; ++i) {
            Snapshot n;
            n.root = L"D:\\";
            n.serial = 7;
            n.time = 1000 + i;
            n.folders = {{L"", i}};
            store.saveSnapshot(n);
        }
        const auto list = store.snapshots();
        REQUIRE(list.size() == 40);
        CHECK(list[0].header.time == 1044);
        CHECK(store.load(list[0])->folders[0].bytes == 44);
        store.clearHistory();
        CHECK(store.snapshots().empty());
        CHECK(store.loadSettings().theme == 2);
    }
    TEST_CASE("this PC can be described") {
        const auto known = loadKnownPaths();
        CHECK_FALSE(known.profile.empty());
        CHECK_FALSE(known.windows.empty());
        CHECK(isSameOrUnder(known.temp, known.localAppData));
        const Protection p(known);
        CHECK(p.check(known.windows) == S::WhyProtected);
        CHECK_FALSE(p.allowed(known.profile));
        CHECK(p.check(known.self) == S::WhyProtected);
        CHECK_FALSE(listVolumes().empty());
    }
    // Needs administrator rights and a scratch NTFS volume; CI provides both.
    TEST_CASE("the MFT scan agrees with the folder scan") {
        wchar_t volume[8] = {};
        if (!GetEnvironmentVariableW(L"DILIM_TEST_VOLUME", volume, 8)) {
            MESSAGE("skipped: DILIM_TEST_VOLUME is not set");
            return;
        }
        ScanProgress p1, p2;
        const auto mft = scan(volume, {.allowMft = true}, p1);
        INFO(toWtf8(mft.fallbackReason));
        REQUIRE(mft.mode == ScanMode::Mft);
        const auto dir = scan(volume, {.allowMft = false}, p2);
        size_t compared = 0;
        for (NodeId i = 1; i < dir.tree->count(); ++i) {
            const auto path = dir.tree->path(i);
            // Windows creates and fills these whenever it likes, also between
            // the two scans.
            if (path.find(L"$RECYCLE.BIN") != std::wstring::npos || path.find(L"System Volume Information") != std::wstring::npos) continue;
            const NodeId m = mft.tree->find(path);
            CAPTURE(path);
            REQUIRE(m != kNoNode);
            const Node &a = dir.tree->node(i), &b = mft.tree->node(m);
            CHECK((a.flags & (kDir | kLink | kCloud)) == (b.flags & (kDir | kLink | kCloud)));
            if ((a.flags & kDir) || ((a.flags | b.flags) & kHardLinkDup)) continue;
            CHECK(uint64_t(a.size) == uint64_t(b.size));
            CHECK(uint64_t(a.alloc) == uint64_t(b.alloc));
            CHECK(a.mtime == b.mtime);
            ++compared;
        }
        CHECK(compared > 100);
        MESSAGE("compared " << compared << " files");
    }
}

TEST_SUITE("delete") {
    // The sandbox is inside the real profile, so the real protection applies
    // on top of the sandbox limit.
    TEST_CASE("the default is the Recycle Bin") {
        const Sandbox s;
        const Protection protection(loadKnownPaths());
        const auto file = s.write(L"junk.bin", std::string(5000, 'x'));
        s.write(L"folder\\inner\\a.txt", "a");
        const auto keep = s.write(L"keep.txt", "keep me");
        const std::vector<DeleteItem> items{itemFor(file), itemFor(s.root + L"\\folder")};
        size_t steps = 0;
        const auto results = deleteItems(items, protection, {.onlyUnder = s.root}, [&](size_t) { ++steps; });
        CHECK(steps == 2);
        CHECK(results[0] == S::Count);
        CHECK(results[1] == S::Count);
        CHECK_FALSE(exists(file));
        CHECK_FALSE(exists(s.root + L"\\folder"));
        CHECK(exists(keep));
        CHECK(s.binned().size() == 2);  // really in the bin, not gone
    }
    TEST_CASE("permanent only on request, and links are not followed") {
        const Sandbox s;
        const Sandbox outside;
        const auto precious = outside.write(L"precious.txt", "do not touch");
        const Protection protection(loadKnownPaths());
        s.write(L"folder\\a.txt", "a");
        REQUIRE(makeJunction(s.root + L"\\folder\\link", outside.root));
        const auto r = deleteItems({itemFor(s.root + L"\\folder")}, protection, {.permanent = true, .onlyUnder = s.root});
        CHECK(r[0] == S::Count);
        CHECK_FALSE(exists(s.root + L"\\folder"));
        CHECK(exists(precious));
        CHECK(s.binned().empty());
    }
    TEST_CASE("the checks right before deleting") {
        const Sandbox s;
        const Sandbox outside;
        const Protection protection(loadKnownPaths());
        const DeleteOptions options{.onlyUnder = s.root};
        const auto file = s.write(L"data.bin", "original");
        const auto item = itemFor(file);
        CHECK(precheck(item, protection, options) == S::Count);

        s.write(L"data.bin", "changed after the scan");
        CHECK(precheck(item, protection, options) == S::WhyChanged);
        CHECK(precheck({.path = s.root + L"\\gone.bin"}, protection, options) == S::WhyMissing);

        const auto elsewhere = outside.write(L"x.bin", "x");
        CHECK(precheck(itemFor(elsewhere), protection, options) == S::WhyProtected);
        CHECK(precheck({.path = s.root, .folder = true}, protection, options) == S::WhyProtected);

        REQUIRE(makeJunction(s.root + L"\\link", outside.root));
        CHECK(precheck({.path = s.root + L"\\link", .folder = true}, protection, options) == S::WhyLink);
        auto through = itemFor(elsewhere);
        through.path = s.root + L"\\link\\x.bin";  // looks like ours, is not
        CHECK(precheck(through, protection, options) == S::WhyLink);

        auto copy = itemFor(s.write(L"copy.bin", "same"));
        const auto kept = itemFor(s.write(L"kept.bin", "same"));
        copy.mustExist = DeleteItem::Copy{kept.path, kept.size, kept.mtime};
        CHECK(precheck(copy, protection, options) == S::Count);
        REQUIRE(DeleteFileW(kept.path.c_str()));
        CHECK(precheck(copy, protection, options) == S::WhyLastCopy);
        const auto r = deleteItems({copy}, protection, options);
        CHECK(r[0] == S::WhyLastCopy);
        CHECK(exists(copy.path));
        for (const auto* p : {L"C:\\Windows\\notepad.exe", L"C:\\", L"C:\\Program Files"})
            CHECK(precheck(itemFor(p), protection, {}) != S::Count);  // no sandbox limit needed
    }
    TEST_CASE("a file in use is reported and stays") {
        const Sandbox s;
        const Protection protection(loadKnownPaths());
        const auto file = s.write(L"open.bin", "busy");
        const auto item = itemFor(file);
        Handle lock(CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr));
        REQUIRE(lock);
        CHECK(deleteItems({item}, protection, {.onlyUnder = s.root})[0] == S::WhyInUse);
        CHECK(exists(file));
    }
}

namespace {
MoveItem moveOf(const std::wstring& from, const std::wstring& to) {
    const auto i = itemFor(from);
    return {from, to, i.folder, i.size, i.mtime};
}
// Every name and byte below a folder, to compare before and after.
std::map<std::wstring, std::string> contents(const std::wstring& root) {
    std::map<std::wstring, std::string> m;
    for (const auto& e : fs::recursive_directory_iterator(L"\\\\?\\" + root)) {
        const std::wstring p = e.path();
        m[p.substr(root.size() + 4)] = e.is_directory() ? "<folder>" : readFile(p.substr(4)) + std::to_string(e.last_write_time().time_since_epoch().count());
    }
    return m;
}
void fill(const Sandbox& s) {
    s.write(L"game\\game.exe", std::string(3'000'001, 'g'));
    s.write(L"game\\empty.txt", "");
    s.write(L"game\\data\\level 1\\map.bin", std::string(1u << 20, 'm'));
    s.write(L"game\\data\\" + std::wstring(200, L'n') + L"\\" + std::wstring(100, L'x') + L".txt", "long path");
    fs::create_directories(s.root + L"\\game\\empty folder");
}
}  // namespace

TEST_SUITE("move") {
    TEST_CASE("a folder arrives complete and leaves a link") {
        for (const bool permanent : {false, true}) {
            const Sandbox s;
            const Protection protection(loadKnownPaths());
            fill(s);
            const std::wstring from = s.root + L"\\game", to = s.root + L"\\other disk\\Games\\game";
            const auto before = contents(from);
            MoveProgress p;
            const auto r = moveItem(moveOf(from, to), protection, {.permanent = permanent, .onlyUnder = s.root}, p);
            CHECK(r.why == S::Count);
            CHECK(r.linked);
            CHECK(r.leftover.empty());
            CHECK(contents(to) == before);
            CHECK(p.done == p.total);
            CHECK((GetFileAttributesW(from.c_str()) & FILE_ATTRIBUTE_REPARSE_POINT));
            CHECK(readFile(from + L"\\data\\level 1\\map.bin").size() == 1u << 20);  // still found at the old place
            CHECK(s.binned().size() == (permanent ? 0u : 1u));
            CHECK_FALSE(exists(from + L".dilim-old"));
            CHECK_FALSE(exists(to + L".dilim-moving"));
        }
    }
    TEST_CASE("a single file, without a link") {
        const Sandbox s;
        const Protection protection(loadKnownPaths());
        const auto from = s.write(L"film.mkv", std::string(5'000'000, 'f'));
        MoveProgress p;
        const auto r = moveItem(moveOf(from, s.root + L"\\to\\film.mkv"), protection, {.permanent = true, .onlyUnder = s.root}, p);
        CHECK(r.why == S::Count);
        CHECK_FALSE(r.linked);
        CHECK_FALSE(exists(from));
        CHECK(readFile(s.root + L"\\to\\film.mkv").size() == 5'000'000);
    }
    TEST_CASE("when it does not work out, nothing has changed") {
        const Sandbox s;
        const Sandbox outside;
        const Protection protection(loadKnownPaths());
        fill(s);
        const std::wstring from = s.root + L"\\game", to = s.root + L"\\target\\game";
        const auto before = contents(from);
        const auto attempt = [&](const std::wstring& target, bool permanent = true, bool cancel = false) {
            MoveProgress p;
            p.cancel = cancel;
            const auto r = moveItem(moveOf(from, target), protection, {.permanent = permanent, .onlyUnder = s.root}, p);
            CHECK(r.why != S::Count);
            CHECK(contents(from) == before);
            CHECK_FALSE(exists(s.root + L"\\target"));  // no copy and no empty folders left behind
            CHECK(s.binned().empty());
            return r.why;
        };
        CHECK(attempt(to, true, true) == S::WhyCancelled);
        CHECK(attempt(outside.root + L"\\game") == S::WhyProtected);
        CHECK(attempt(from + L"\\inside") == S::WhyExists);
        CHECK(attempt(L"C:\\Windows\\game") == S::WhyProtected);
        {
            const auto taken = s.write(L"taken\\game", "already here");
            CHECK(attempt(taken) == S::WhyExists);
            CHECK(readFile(taken) == "already here");
        }
        {   // open for writing: could change while it is copied
            Handle lock(CreateFileW((from + L"\\game.exe").c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr));
            REQUIRE(lock);
            CHECK(attempt(to) == S::WhyInUse);
        }
        for (const bool permanent : {false, true}) {  // open for reading: it can be copied, but not replaced
            Handle lock(CreateFileW((from + L"\\game.exe").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr));
            REQUIRE(lock);
            CHECK(attempt(to, permanent) == S::WhyInUse);
        }
    }
    TEST_CASE("links inside or on the way are refused") {
        const Sandbox s;
        const Sandbox outside;
        const auto precious = outside.write(L"precious.txt", "do not touch");
        const Protection protection(loadKnownPaths());
        s.write(L"game\\a.txt", "a");
        REQUIRE(makeJunction(s.root + L"\\game\\link", outside.root));
        REQUIRE(makeJunction(s.root + L"\\door", outside.root));
        const auto plain = s.write(L"b.txt", "b");
        MoveProgress p;
        const MoveOptions o{.permanent = true, .onlyUnder = s.root};
        CHECK(moveItem(moveOf(s.root + L"\\game", s.root + L"\\t\\game"), protection, o, p).why == S::WhyHasLinks);
        CHECK(moveItem(moveOf(plain, s.root + L"\\door\\b.txt"), protection, o, p).why == S::WhyLink);
        CHECK(exists(plain));
        CHECK(exists(precious));
        CHECK_FALSE(exists(outside.root + L"\\b.txt"));
    }
    TEST_CASE("changed since the scan") {
        const Sandbox s;
        const Protection protection(loadKnownPaths());
        const auto f = s.write(L"a.bin", "one");
        const auto item = moveOf(f, s.root + L"\\t\\a.bin");
        s.write(L"a.bin", "another");
        MoveProgress p;
        CHECK(moveItem(item, protection, {.permanent = true, .onlyUnder = s.root}, p).why == S::WhyChanged);
        CHECK(readFile(f) == "another");
    }
    TEST_CASE("really to another disk") {
        wchar_t drive[16];
        if (!GetEnvironmentVariableW(L"DILIM_TEST_VOLUME", drive, 16)) return;
        const Sandbox s;
        const Protection protection(loadKnownPaths());
        fill(s);
        const auto before = contents(s.root + L"\\game");
        const std::wstring to = std::wstring(drive) + L"moved here\\game";
        MoveProgress p;
        const auto r = moveItem(moveOf(s.root + L"\\game", to), protection, {.permanent = true}, p);
        CHECK(r.why == S::Count);
        CHECK(r.linked);
        CHECK(contents(to) == before);
        // Far more than the 400 MB volume holds.
        const auto big = s.write(L"big.bin", "");
        fs::resize_file(big, 600ull << 20);
        CHECK(moveItem(moveOf(big, std::wstring(drive) + L"big.bin"), protection, {.permanent = true}, p).why == S::WhyNoSpace);
        CHECK(exists(big));
        fs::remove_all(L"\\\\?\\" + std::wstring(drive) + L"moved here");
    }
    TEST_CASE("targets") {
        const auto k = fakePaths();
        CHECK(moveTarget(L"C:\\Users\\alex\\Videos\\a.mkv", k, L"D:\\") == L"D:\\Videos\\a.mkv");
        CHECK(moveTarget(L"C:\\Games\\Racer", k, L"D:\\Old") == L"D:\\Old\\Games\\Racer");
        CHECK(moveTarget(L"C:\\Users\\alexa\\x", k, L"D:\\") == L"D:\\Users\\alexa\\x");
    }
}

TEST_SUITE("export") {
    TEST_CASE("rows Excel can read") {
        std::string out;
        appendCsvRow(out, {L"C:\\a;b", L"say \"hi\"", L"plain, comma", L"\x015F"}, L';');
        CHECK(out == "\"C:\\a;b\";\"say \"\"hi\"\"\";plain, comma;\xC5\x9F\r\n");
    }
    TEST_CASE("folders and files") {
        const Sandbox s;
        s.write(L"big\\inner\\a.bin", std::string(50'000, 'a'));
        s.write(L"small\\b.bin", "b");
        const auto scan = scanFolder(s.root);
        const Forest forest{scan.tree.get()};
        const auto folders = foldersBelow(*scan.tree, {0, 0});
        REQUIRE(folders.size() == 4);
        CHECK(scan.tree->name(folders[1].node) == L"big");
        CHECK(scan.tree->name(folders[2].node) == L"inner");
        const std::wstring file = s.root + L"\\out.csv";
        REQUIRE(exportCsv(forest, folders, file));
        const std::string text = readFile(file);
        CHECK(std::count(text.begin(), text.end(), '\n') == 5);
        CHECK(text.starts_with("\xEF\xBB\xBF"));
        CHECK(text.find(toWtf8(s.root + L"\\big\\inner")) != std::string::npos);
        CHECK_FALSE(exists(file + L".tmp"));
        CHECK_FALSE(exportCsv(forest, folders, s.root + L"\\no such folder\\out.csv"));
    }
}
