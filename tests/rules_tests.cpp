#include <algorithm>

#include "support.h"

using namespace test;

namespace {
constexpr uint64_t M = 1ull << 20, G = 1ull << 30;

struct World {
    FakeDisk c{L"C:\\"}, d{L"D:\\"};
    Protection protection{fakePaths()};
    UsageIndex usage;
    std::vector<InstalledApp> apps;
    std::vector<BinInfo> bins;
    std::unique_ptr<FileTree> tc, td;
    RuleInput input;
    std::vector<Suggestion> found;

    const std::vector<Suggestion>& run() {
        tc = c.build();
        td = d.build();
        usage.finish();
        input = {{tc.get(), td.get()}, &protection, &usage, apps, bins, kNow, 180};
        return found = findSuggestions(input);
    }
    const Suggestion* at(std::wstring_view location) const {
        for (const auto& s : found)
            if (equalsIgnoreCase(s.location, location)) return &s;
        return nullptr;
    }
    // Files read recently without being written: access dates are alive.
    void aliveAccessDates(FakeDisk& disk) {
        for (int i = 0; i < 60; ++i) disk.file(L"readings\\d" + std::to_wstring(i) + L"\\f", 10, 300).atime = daysAgo(2);
    }
};
}  // namespace

TEST_SUITE("protect") {
    TEST_CASE("what must never be deleted") {
        const Protection p(fakePaths());
        for (const auto* path : {
                 L"C:\\Windows", L"c:\\windows\\Temp\\x", L"C:\\Program Files\\App\\a.dll", L"C:\\PROGRAM FILES (X86)\\Steam\\steamapps\\common\\Game",
                 L"C:\\ProgramData\\x", L"D:\\Windows\\System32", L"D:\\$RECYCLE.BIN\\S-1", L"C:\\pagefile.sys", L"C:\\hiberfil.sys",
                 L"C:\\System Volume Information", L"C:\\Windows.old", L"C:\\$WINDOWS.~BT\\x", L"C:\\Users\\alex\\.ssh\\id_rsa",
                 L"C:\\Users\\alex\\NTUSER.DAT", L"C:\\Users\\alex\\AppData\\Roaming\\Microsoft\\Protect", L"C:\\Users\\alex\\AppData\\Local\\Microsoft\\Windows\\UsrClass.dat",
                 L"D:\\Tools\\Dilim.exe", L"D:\\Tools"}) {
            CAPTURE(std::wstring(path));
            CHECK(p.check(path) == S::WhyProtected);
        }
        for (const auto* path : {L"C:\\", L"D:\\", L"C:\\Users", L"C:\\Users\\alex", L"C:\\Users\\alex\\Downloads", L"C:\\Users\\alex\\AppData",
                                 L"C:\\Users\\alex\\AppData\\Local", L"C:\\Users\\alex\\AppData\\Local\\Temp", L"C:\\Users\\alex\\OneDrive", L"C:\\Users\\alex\\OneDrive\\Documents"}) {
            CAPTURE(std::wstring(path));
            CHECK(p.check(path) == S::WhyContainer);
        }
        CHECK(p.check(L"C:\\Users\\sam\\file.txt") == S::WhyOtherUser);
        CHECK(p.check(L"C:\\Users\\alexander\\file.txt") == S::WhyOtherUser);
    }
    TEST_CASE("paths Windows would reinterpret are refused") {
        const Protection p(fakePaths());
        for (const auto* path : {L"", L"C:", L"C:x", L"\\\\server\\share\\x", L"\\\\?\\C:\\x", L"D:\\a\\..\\..\\Windows", L"D:\\a\\.", L"D:\\a\\", L"D:\\a\\\\b", L"D:/a",
                                 L"D:\\a.", L"D:\\a ", L"D:\\a:stream", L"D:\\*", L"D:\\a\\?", L"relative\\x"}) {
            CAPTURE(std::wstring(path));
            CHECK(p.check(path) == S::WhyInvalid);
        }
    }
    TEST_CASE("ordinary files are allowed") {
        const Protection p(fakePaths());
        for (const auto* path : {L"C:\\Users\\alex\\Downloads\\x.zip", L"D:\\Films\\a.mkv", L"C:\\Users\\alex\\AppData\\Local\\Temp\\abc", L"D:\\ProgramFilesBackup\\x",
                                 L"C:\\Users\\Public\\x.txt", L"C:\\Users\\alex\\AppData\\Local\\Microsoft\\Windows\\INetCache", L"C:\\WindowsNotes\\x"}) {
            CAPTURE(std::wstring(path));
            CHECK(p.allowed(path));
        }
    }
}

TEST_SUITE("usage") {
    TEST_CASE("confidence follows the evidence") {
        UsageFacts f;
        f.created = daysAgo(900);
        f.modified = daysAgo(800);
        f.accessed = daysAgo(500);
        CHECK(estimateUsage(f, kNow).confidence == Confidence::Low);  // tracking is off
        CHECK(estimateUsage(f, kNow).lastUsed == daysAgo(800));
        f.accessTracked = true;
        CHECK(estimateUsage(f, kNow).confidence == Confidence::Medium);
        CHECK(estimateUsage(f, kNow).lastUsed == daysAgo(500));
        f.accessBulk = true;  // a virus scan touched everything
        CHECK(estimateUsage(f, kNow).lastUsed == daysAgo(800));
        CHECK(estimateUsage(f, kNow).confidence == Confidence::Low);
        f.accessBulk = false;
        const UsageRecord opened{L"x", daysAgo(490), Source::Recent};
        f.record = &opened;
        CHECK(estimateUsage(f, kNow).confidence == Confidence::High);
        f.accessed = daysAgo(3);  // read much later than the record says
        CHECK(estimateUsage(f, kNow).lastUsed == daysAgo(3));
        CHECK(estimateUsage(f, kNow).confidence == Confidence::Medium);
        f.accessed = kNow + 5 * kDay;  // broken clock
        CHECK(estimateUsage(f, kNow).lastUsed == daysAgo(490));
    }
    TEST_CASE("record lookup") {
        UsageIndex u;
        u.add(L"C:\\Games\\X\\x.exe", 100, Source::Program);
        u.add(L"c:\\games\\x\\X.EXE", 200, Source::Program);
        u.add(L"C:\\Games\\XY\\y.exe", 900, Source::Program);
        u.finish();
        CHECK(u.size() == 2);
        CHECK(u.file(L"C:\\GAMES\\x\\x.exe")->time == 200);
        CHECK(u.newestUnder(L"C:\\Games\\X")->time == 200);
        CHECK(u.newestUnder(L"C:\\Games")->time == 900);
        CHECK(u.newestUnder(L"C:\\Other") == nullptr);
    }
    TEST_CASE("bulk access and live access dates") {
        FakeDisk d(L"D:\\");
        for (int i = 0; i < 20; ++i) d.file(L"scanned\\f" + std::to_wstring(i), 10, 400).atime = daysAgo(3) + i;
        for (int i = 0; i < 20; ++i) d.file(L"read\\f" + std::to_wstring(i), 10, 400).atime = daysAgo(3 + i);
        auto t = d.build();
        CHECK(touchedInBulk(*t, t->find(L"D:\\scanned\\f3")));
        CHECK_FALSE(touchedInBulk(*t, t->find(L"D:\\read\\f3")));
        CHECK_FALSE(accessDatesLookAlive(*t, kNow));  // 40 is below the bar
        for (int i = 0; i < 20; ++i) d.file(L"more\\f" + std::to_wstring(i), 10, 400).atime = daysAgo(1 + i);
        t = d.build();
        CHECK(accessDatesLookAlive(*t, kNow));
    }
}

TEST_SUITE("rules") {
    TEST_CASE("temp and caches") {
        World w;
        const std::wstring local = L"Users\\alex\\AppData\\Local\\";
        w.c.file(local + L"Temp\\old\\x.tmp", 50 * M, 30);
        w.c.file(local + L"Temp\\fresh.tmp", 50 * M, 1);
        w.c.file(local + L"Google\\Chrome\\User Data\\Default\\Cache\\f", 30 * M, 1);
        w.c.file(local + L"Google\\Chrome\\User Data\\Profile 1\\Code Cache\\f", 20 * M, 1);
        w.c.file(local + L"Google\\Chrome\\User Data\\Default\\History", 40 * M, 1);
        w.c.file(L"Users\\alex\\.nuget\\packages\\p\\f", 100 * M, 1);
        w.run();
        const auto* temp = w.at(L"C:\\Users\\alex\\AppData\\Local\\Temp");
        REQUIRE(temp);
        CHECK(temp->bytes == 50 * M);
        CHECK(temp->risk == Risk::Safe);
        const auto chrome = std::find_if(w.found.begin(), w.found.end(), [](const auto& s) { return s.title == L"Chrome"; });
        REQUIRE(chrome != w.found.end());
        CHECK(chrome->bytes == 50 * M);  // both profiles, but never the history file
        CHECK(w.at(L"C:\\Users\\alex\\.nuget\\packages"));
    }
    TEST_CASE("system locations never appear as deletions") {
        World w;
        for (const auto* p : {L"Windows\\Temp\\a.iso", L"Program Files\\X\\movie.mkv", L"Program Files (x86)\\Y\\node_modules\\a", L"ProgramData\\b.zip",
                              L"Users\\sam\\Downloads\\c.zip", L"$Recycle.Bin\\S-1\\d.mkv", L"Windows.old\\e.iso"})
            w.c.file(p, 5 * G, 2000);
        w.c.file(L"Program Files (x86)\\Y\\package.json", 10, 2000);
        w.run();
        // Windows.old is shown, but only Windows' own cleaner may remove it.
        REQUIRE(w.found.size() == 1);
        CHECK(w.found[0].action == Action::WindowsCleanup);
        CHECK(w.found[0].argument == L"C:");
        CHECK(planItems(w.input.forest, {&w.found[0]}).items.empty());
        CHECK(duplicateCandidates(w.input, M).empty());
    }
    TEST_CASE("excluded folders are never suggested") {
        World w;
        w.d.file(L"Films\\old.mkv", 5 * G, 900);
        w.d.file(L"Backups\\a.zip", 5 * G, 900);
        w.d.file(L"Backups2\\b.zip", 6 * G, 900);
        w.bins = {{L"D:\\", 3, G}};
        w.run();
        CHECK(w.at(L"D:\\Backups\\a.zip"));
        auto paths = fakePaths();
        paths.excluded = {L"d:\\backups"};
        w.protection = Protection(paths);
        w.run();
        CHECK_FALSE(w.at(L"D:\\Backups\\a.zip"));
        CHECK(w.at(L"D:\\Backups2\\b.zip"));  // only starts with the same letters
        CHECK(w.at(L"D:\\Films\\old.mkv"));
        CHECK(w.at(L"D:\\"));
        CHECK(w.protection.check(L"D:\\Backups\\a.zip") == S::WhyExcluded);
        CHECK(w.protection.check(L"D:\\Backups") == S::WhyExcluded);
    }
    TEST_CASE("developer leftovers") {
        World w;
        w.d.file(L"code\\shop\\package.json", 10, 200);
        w.d.file(L"code\\shop\\node_modules\\a\\index.js", 200 * M, 5);
        w.d.file(L"code\\shop\\node_modules\\a\\node_modules\\b\\index.js", 90 * M, 5);
        w.d.file(L"code\\api\\api.csproj", 10, 3);
        w.d.file(L"code\\api\\bin\\Debug\\x.dll", 60 * M, 3);
        w.d.file(L"code\\paused\\paused.csproj", 10, 20);
        w.d.file(L"code\\paused\\obj\\x.dll", 60 * M, 20);
        w.d.file(L"code\\rust\\Cargo.toml", 10, 90);
        w.d.file(L"code\\rust\\target\\debug\\x", 300 * M, 90);
        w.d.file(L"photos\\bin\\x.raw", 60 * M, 3);                       // just a folder called bin
        w.d.file(L"Apps\\Editor\\resources\\app\\package.json", 10, 90);  // part of a program
        w.d.file(L"Apps\\Editor\\resources\\app\\node_modules\\x", 60 * M, 90);
        w.d.file(L"Apps\\Editor\\editor.exe", 60 * M, 90);
        w.c.file(L"Users\\alex\\.vscode\\extensions\\x\\package.json", 10, 90);
        w.c.file(L"Users\\alex\\.vscode\\extensions\\x\\node_modules\\y", 60 * M, 90);
        w.run();
        const auto* modules = w.at(L"D:\\code\\shop\\node_modules");
        REQUIRE(modules);
        CHECK(modules->bytes == 290 * M);
        CHECK(modules->risk == Risk::Low);
        CHECK(modules->reason.args[1] == L"200");  // age of the project, not of the packages
        CHECK_FALSE(w.at(L"D:\\code\\api\\bin"));  // being worked on
        REQUIRE(w.at(L"D:\\code\\paused\\obj"));
        CHECK(w.at(L"D:\\code\\paused\\obj")->risk == Risk::Medium);
        CHECK(w.at(L"D:\\code\\rust\\target"));
        CHECK(std::count_if(w.found.begin(), w.found.end(), [](const auto& s) { return s.group == Group::Developer; }) == 3);
    }
    TEST_CASE("unused files, with a warning for OneDrive") {
        World w;
        w.aliveAccessDates(w.c);
        w.aliveAccessDates(w.d);
        w.d.file(L"Films\\holiday.mkv", 2 * G, 700);
        w.d.file(L"Films\\watched.mkv", 2 * G, 700).atime = daysAgo(10);
        w.d.file(L"Engine\\engine.exe", M, 700);
        w.d.file(L"Engine\\data\\intro.mp4", 500 * M, 700);  // belongs to a program
        w.c.file(L"Users\\alex\\OneDrive\\Documents\\thesis.zip", 300 * M, 700);
        w.c.file(L"Users\\alex\\AppData\\Local\\App\\pack.zip", 300 * M, 700);
        w.run();
        const auto* film = w.at(L"D:\\Films\\holiday.mkv");
        REQUIRE(film);
        CHECK(film->group == Group::Unused);
        CHECK(film->usage.confidence == Confidence::Medium);
        CHECK_FALSE(film->note);
        CHECK(film->risk == Risk::High);  // might be the only copy
        CHECK_FALSE(w.at(L"D:\\Films\\watched.mkv"));
        CHECK_FALSE(w.at(L"D:\\Engine\\data\\intro.mp4"));
        CHECK_FALSE(w.at(L"C:\\Users\\alex\\AppData\\Local\\App\\pack.zip"));
        const auto* thesis = w.at(L"C:\\Users\\alex\\OneDrive\\Documents\\thesis.zip");
        REQUIRE(thesis);
        CHECK(thesis->note.id == S::NoteCloud);
    }
    TEST_CASE("games go through their launcher") {
        World w;
        w.c.file(L"Program Files (x86)\\Steam\\steamapps\\common\\Old\\g.pak", 40 * G, 500);
        w.c.file(L"Program Files (x86)\\Steam\\steamapps\\common\\New\\g.pak", 40 * G, 500);
        w.c.file(L"Program Files (x86)\\Steam\\steamapps\\common\\Tray\\tray.exe", 2 * G, 500);
        w.d.file(L"Games\\Loose\\game.exe", 10 * M, 600);
        w.d.file(L"Games\\Loose\\data.pak", 8 * G, 600);
        w.d.file(L"Games\\Played\\game.exe", 10 * M, 600);
        w.d.file(L"Games\\Played\\data.pak", 8 * G, 600);
        const std::wstring lib = L"C:\\Program Files (x86)\\Steam\\steamapps\\common\\";
        w.apps = {{L"Old Game", lib + L"Old", L"10", daysAgo(400)}, {L"New Game", lib + L"New", L"20", daysAgo(4)}, {L"Runs by itself", lib + L"Tray", L"30", daysAgo(400)}, {L"Broken", L"C:\\Program Files (x86)", L"", 0}};
        w.usage.add(lib + L"Tray\\tray.exe", daysAgo(0), Source::Program);  // started by Windows, unknown to Steam
        w.usage.add(L"D:\\Games\\Played\\game.exe", daysAgo(5), Source::Program);
        w.run();
        const auto* old = w.at(lib + L"Old");
        REQUIRE(old);
        CHECK(old->action == Action::SteamUninstall);
        CHECK(old->argument == L"10");
        CHECK(old->usage.confidence == Confidence::High);
        CHECK_FALSE(w.at(lib + L"New"));
        CHECK_FALSE(w.at(lib + L"Tray"));
        const auto* loose = w.at(L"D:\\Games\\Loose");
        REQUIRE(loose);
        CHECK(loose->risk == Risk::High);
        CHECK_FALSE(w.at(L"D:\\Games\\Played"));
        CHECK_FALSE(w.at(L"C:\\Program Files (x86)"));
        CHECK(planItems(w.input.forest, {old}).items.empty());  // an uninstall never becomes a file deletion
    }
    TEST_CASE("downloads") {
        World w;
        const std::wstring d = L"Users\\alex\\Downloads\\";
        w.c.file(d + L"setup.exe", 80 * M, 200);
        w.c.file(d + L"photos.zip", 70 * M, 200);
        w.c.file(d + L"photos\\a.jpg", 30 * M, 200);
        w.c.file(d + L"new.zip", 90 * M, 5);
        w.c.file(d + L"note.txt", M, 200);
        w.run();
        const std::wstring base = L"C:\\" + d;
        REQUIRE(w.at(base + L"setup.exe"));
        CHECK(w.at(base + L"setup.exe")->reason.id == S::ReasonInstaller);
        CHECK(w.at(base + L"photos.zip")->reason.id == S::ReasonExtracted);
        CHECK_FALSE(w.at(base + L"new.zip"));
        CHECK(w.at(L"C:\\Users\\alex\\Downloads")->reason.id == S::ReasonSmallDownloads);
    }
    TEST_CASE("duplicates keep one copy") {
        World w;
        w.d.file(L"Archive\\a.iso", 20 * M, 900);
        w.c.file(L"Users\\alex\\Downloads\\a.iso", 20 * M, 100);
        w.d.file(L"Archive\\other.iso", 21 * M, 900);
        w.d.file(L"Archive\\cloud.iso", 20 * M, 900).flags = kCloud;
        w.run();
        const auto groups = duplicateCandidates(w.input, M);
        REQUIRE(groups.size() == 1);
        REQUIRE(groups[0].size() == 2);
        const Suggestion s = duplicateSuggestion(w.input, groups[0]);
        CHECK(w.input.forest[s.keep.tree]->path(s.keep.node) == L"D:\\Archive\\a.iso");
        CHECK(s.location == L"C:\\Users\\alex\\Downloads\\a.iso");
        CHECK(s.items.size() == 1);

        SUBCASE("even when another choice deletes the kept copy") {
            Suggestion folder;
            folder.group = Group::Unused;
            folder.items = {{1, w.td->find(L"D:\\Archive")}};
            const Plan p = planItems(w.input.forest, {&s, &folder});
            CHECK(p.items.size() == 1);
            CHECK(p.items[0].tree == 1);
            CHECK(p.lastCopies.size() == 1);
        }
    }
    TEST_CASE("overlapping choices are counted once") {
        World w;
        w.d.file(L"a\\b\\x", 10 * M);
        w.d.file(L"a\\y", 5 * M);
        w.run();
        Suggestion outer, inner;
        outer.items = {{1, w.td->find(L"D:\\a")}};
        inner.items = {{1, w.td->find(L"D:\\a\\b")}, {1, w.td->find(L"D:\\a\\b\\x")}};
        const Plan p = planItems(w.input.forest, {&inner, &outer});
        CHECK(p.items.size() == 1);
        CHECK(p.bytes == 15 * M);
    }
}
