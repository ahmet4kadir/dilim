#include <algorithm>
#include <array>
#include <filesystem>

#include <objbase.h>

#include "../src/core/drivers.h"
#include "../src/core/health.h"
#include "../src/core/memory.h"
#include "../src/platform/drivers.h"
#include "../src/platform/environment.h"
#include "../src/platform/health.h"
#include "../src/platform/memory.h"
#include "../src/platform/startup.h"
#include "support.h"

using namespace test;

TEST_SUITE("memory") {
    constexpr uint64_t M = 1ull << 20;
    TEST_CASE("processes are grouped by program") {
        const std::vector<ProcessInfo> list{
            {10, L"C:\\Apps\\Web\\web.exe", L"Web", 100 * M, true, true},
            {11, L"c:\\apps\\web\\WEB.exe", L"Web", 300 * M, false, true},
            {12, L"C:\\Windows\\explorer.exe", L"Explorer", 90 * M, true, true},
            {13, L"C:\\WindowsTools\\t.exe", L"Tool", 80 * M, true, false},
            {14, L"C:\\Apps\\dilim.exe", L"Dilim", 20 * M, true, true},
            {4, L"", L"System", 1 * M, false, false},
        };
        const auto apps = groupByApp(list, L"C:\\Windows", 14);
        REQUIRE(apps.size() == 5);
        CHECK(apps[0].name == L"Web");
        CHECK(apps[0].bytes == 400 * M);
        CHECK(apps[0].pids.size() == 2);
        CHECK(apps[0].closable);
        CHECK(apps[1].windows);  // never closed or trimmed
        CHECK_FALSE(apps[1].closable);
        CHECK_FALSE(apps[1].trimmable);
        CHECK_FALSE(apps[2].windows);   // only looks like the Windows folder
        CHECK_FALSE(apps[2].closable);  // another user's
        CHECK_FALSE(apps[3].closable);  // ourselves
        CHECK_FALSE(apps[3].trimmable);
        CHECK(apps[4].windows);
    }
    TEST_CASE("advice depends on real shortage") {
        CHECK(judge({100, 60, 40, 200}) == MemoryState::Fine);
        CHECK(judge({100, 20, 40, 200}) == MemoryState::Busy);
        CHECK(judge({100, 5, 40, 200}) == MemoryState::Tight);
        CHECK(judge({100, 60, 190, 200}) == MemoryState::Tight);  // the page file is the limit
    }
    TEST_CASE("reading this PC") {
        const auto s = memoryStatus();
        CHECK(s.total > 500 * M);
        CHECK(s.available > 0);
        CHECK(s.available < s.total);
        CHECK(s.commitLimit >= s.committed);
        std::vector<char> ballast(64 * M, 1);
        MemorySampler sampler;
        sampler.sample();
        const auto apps = sampler.sample();
        const auto me = std::find_if(apps.begin(), apps.end(), [](const auto& a) { return std::find(a.pids.begin(), a.pids.end(), GetCurrentProcessId()) != a.pids.end(); });
        REQUIRE(me != apps.end());
        CHECK(me->bytes > 60 * M);
        CHECK_FALSE(me->trimmable);
        CHECK(ballast[5] == 1);
    }
    TEST_CASE("trimming gives memory back and loses nothing") {
        std::vector<char> ballast(64 * M, 7);  // only this test process is trimmed
        const auto resident = [] {
            MemorySampler sampler;
            for (const auto& a : sampler.sample())
                if (std::find(a.pids.begin(), a.pids.end(), GetCurrentProcessId()) != a.pids.end()) return a.bytes;
            return uint64_t(0);
        };
        const uint64_t before = resident();
        REQUIRE(trimProcess(GetCurrentProcessId()));
        CHECK(resident() + 40 * M < before);
        CHECK(std::count(ballast.begin(), ballast.end(), 7) == ptrdiff_t(ballast.size()));
    }
    TEST_CASE("closing sends WM_CLOSE and nothing harsher") {
        static int closes = 0;
        WNDCLASSW c{};
        c.lpszClassName = L"DilimTestWindow";
        c.hInstance = GetModuleHandleW(nullptr);
        c.lpfnWndProc = [](HWND h, UINT m, WPARAM w, LPARAM l) -> LRESULT {
            if (m == WM_CLOSE) return ++closes, 0;  // like a program with unsaved work
            return DefWindowProcW(h, m, w, l);
        };
        RegisterClassW(&c);
        const HWND h = CreateWindowExW(WS_EX_NOACTIVATE, c.lpszClassName, L"Dilim test", WS_OVERLAPPED, -5000, -5000, 50, 50, nullptr, nullptr, c.hInstance, nullptr);
        REQUIRE(h);
        ShowWindow(h, SW_SHOWNOACTIVATE);
        CHECK_FALSE(askToClose({0xFFFFFFF0}));
        CHECK(askToClose({GetCurrentProcessId()}));
        for (MSG m; PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE);) DispatchMessageW(&m);
        CHECK(closes == 1);
        CHECK(IsWindow(h));
        DestroyWindow(h);
    }
}

TEST_SUITE("drivers") {
    TEST_CASE("order and merging") {
        const auto list = tidyDrivers({{L"Disk", L"", L"Microsoft", L"10", 5}, {L"Sound", L"", L"Maker", L"2", 900}, {L"Card", L"", L"NVIDIA", L"3", 100}, {L"Hub", L"", L"Maker", L"1", 50}, {L"hub", L"", L"Maker", L"1", 50}, {L"Off", L"", L"Maker", L"1", 1, 22}, {L"Broken", L"", L"", L"", 0, 28}});
        REQUIRE(list.size() == 6);
        CHECK(list[0].device == L"Broken");
        CHECK(list[0].broken());
        CHECK(list[1].device == L"Off");
        CHECK_FALSE(list[1].broken());
        CHECK(list[2].device == L"Hub");
        CHECK(list[2].devices == 2);
        CHECK(list[3].device == L"Card");
        CHECK(list[5].microsoft());
    }
    TEST_CASE("only makers are linked") {
        CHECK(std::wstring_view(vendorPage({L"", L"", L"NVIDIA"})).starts_with(L"https://www.nvidia.com/"));
        CHECK(vendorPage({L"", L"", L"Somebody"}) == nullptr);
        CHECK(explainProblem(28).id == S::ProblemNoDriver);
        CHECK(explainProblem(99).args.at(0) == L"99");
    }
    TEST_CASE("reading this PC") {
        const auto list = listDrivers();
        CHECK(list.size() > 5);
        CHECK(std::any_of(list.begin(), list.end(), [](const auto& d) { return !d.version.empty() && d.date != 0; }));
    }
}

TEST_SUITE("health") {
    TEST_CASE("NVMe report") {
        std::vector<uint8_t> b(512);
        const auto put = [&](size_t at, uint64_t v, int n) { for (int i = 0; i < n; ++i) b[at + size_t(i)] = uint8_t(v >> (8 * i)); };
        put(1, 273 + 41, 2);
        b[3] = 100, b[4] = 10, b[5] = 21;
        put(48, 100'000'000, 8);
        put(128, 9000, 8);
        DiskHealth d;
        REQUIRE(parseNvme(b, d));
        CHECK(*d.temperature == 41);
        CHECK(*d.lifeUsed == 21);
        CHECK(*d.written == 51'200'000'000'000);
        CHECK(*d.hours == 9000);
        CHECK(judge(d).condition == Condition::Good);
        CHECK(judge(d).reasons.empty());
        b[0] = 2;  // only the temperature warning: not a failing disk
        d = {};
        REQUIRE(parseNvme(b, d));
        CHECK(judge(d).condition == Condition::Good);
        b[0] = 8;  // became read-only
        d = {};
        REQUIRE(parseNvme(b, d));
        CHECK(judge(d).condition == Condition::Bad);
        d = {};
        CHECK_FALSE(parseNvme(std::vector<uint8_t>(512), d));
        CHECK_FALSE(parseNvme(std::vector<uint8_t>(100, 1), d));
        CHECK(judge(d).condition == Condition::Unknown);
    }
    TEST_CASE("SATA report") {
        const auto table = [](std::initializer_list<std::array<uint64_t, 3>> rows) {
            std::vector<uint8_t> b(512);
            size_t at = 2;
            for (const auto& [id, value, raw] : rows) {
                b[at] = uint8_t(id), b[at + 3] = uint8_t(value);
                for (int i = 0; i < 6; ++i) b[at + 5 + size_t(i)] = uint8_t(raw >> (8 * i));
                at += 12;
            }
            return b;
        };
        DiskHealth ssd;
        REQUIRE(parseAta(table({{5, 100, 0}, {9, 99, 0x0000'1234'0000'16BCull}, {194, 67, 0x0012'0000'0021ull}, {231, 93, 0}}), ssd));
        CHECK(*ssd.hours == 0x16BC);  // the maker's minutes are ignored
        CHECK(*ssd.temperature == 33);
        CHECK(*ssd.lifeUsed == 7);
        CHECK(judge(ssd).condition == Condition::Good);
        DiskHealth disk;
        disk.rotational = true;
        REQUIRE(parseAta(table({{5, 90, 24}, {197, 100, 8}, {202, 50, 0}}), disk));
        CHECK_FALSE(disk.lifeUsed);  // means something else on a hard disk
        const auto v = judge(disk);
        CHECK(v.condition == Condition::Watch);
        CHECK(v.reasons.size() == 2);
        disk.failing = true;
        CHECK(judge(disk).condition == Condition::Bad);
        CHECK_FALSE(parseAta(std::vector<uint8_t>(512), disk));
    }
    TEST_CASE("reading this PC") {
        const auto disks = readDisks();
        REQUIRE_FALSE(disks.empty());
        CHECK(std::any_of(disks.begin(), disks.end(), [](const auto& d) { return d.letters.find(L"C:") != std::wstring::npos && d.size > 0; }));
    }
}

TEST_SUITE("startup") {
    TEST_CASE("the program in a command line") {
        CHECK(commandProgram(L"\"C:\\A b\\c.exe\" --tray") == L"C:\\A b\\c.exe");
        CHECK(commandProgram(L"C:\\A b\\c.exe --tray") == L"C:\\A b\\c.exe");
        CHECK(commandProgram(L"C:\\my.exe tools\\c.EXE") == L"C:\\my.exe");
        CHECK(commandProgram(L"rundll32 x,y") == L"rundll32");
        CHECK(commandProgram(L"") == L"");
    }
    TEST_CASE("turning off and on") {
        // A private registry file and folder. The real ones are not touched.
        wchar_t temp[MAX_PATH];
        GetTempPathW(MAX_PATH, temp);
        const std::wstring folder = std::wstring(temp) + L"DilimStartup-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64());
        REQUIRE(CreateDirectoryW(folder.c_str(), nullptr));
        const std::wstring hiveFile = folder + L"\\hive.dat";
        HKEY hive = nullptr;
        REQUIRE(RegLoadAppKeyW(hiveFile.c_str(), &hive, KEY_ALL_ACCESS, 0, 0) == ERROR_SUCCESS);
        const auto set = [&](const wchar_t* key, const wchar_t* name, std::wstring_view v) { REQUIRE(RegSetKeyValueW(hive, key, name, REG_SZ, v.data(), DWORD(v.size() * 2 + 2)) == ERROR_SUCCESS); };
        set(L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", L"Notes", L"\"C:\\Windows\\System32\\notepad.exe\" /min");
        set(L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", L"Ghost", L"C:\\No such folder\\ghost.exe");
        const wchar_t* store = L"Software\\Classes\\Local Settings\\Software\\Microsoft\\Windows\\CurrentVersion\\AppModel\\SystemAppData\\Maker.Player_abc\\PlayerStart";
        const DWORD on = 2;
        REQUIRE(RegSetKeyValueW(hive, store, L"State", REG_DWORD, &on, 4) == ERROR_SUCCESS);
        const std::wstring links = folder + L"\\links";
        REQUIRE(CreateDirectoryW(links.c_str(), nullptr));
        REQUIRE(writeFile(links + L"\\tool.cmd", "exit"));

        const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        const StartupPlaces places{hive, nullptr, links, L""};
        auto all = listStartup(places);
        REQUIRE(all.size() == 4);
        const auto find = [&](std::wstring_view name) -> StartupEntry& { return *std::find_if(all.begin(), all.end(), [&](const auto& e) { return e.name == name; }); };
        CHECK(find(L"Ghost").missing);
        CHECK_FALSE(find(L"Notes").missing);
        CHECK(find(L"Notes").publisher.starts_with(L"Microsoft"));
        CHECK(find(L"Player").source == StartupSource::Store);
        for (const auto* name : {L"Notes", L"Player", L"tool"}) {
            CHECK(find(name).enabled);
            REQUIRE(setStartup(places, find(name), false));
            all = listStartup(places);
            CHECK_FALSE(find(name).enabled);
            REQUIRE(setStartup(places, find(name), true));
            all = listStartup(places);
            CHECK(find(name).enabled);
        }
        CHECK(all.size() == 4);  // entries are switched, never removed
        StartupEntry policy = find(L"Player");
        policy.locked = true;
        CHECK_FALSE(setStartup(places, policy, false));
        if (SUCCEEDED(com)) CoUninitialize();
        RegCloseKey(hive);
        std::error_code e;
        std::filesystem::remove_all(folder, e);
    }
}
