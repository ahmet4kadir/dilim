#include <algorithm>

#include "../src/core/drivers.h"
#include "../src/core/memory.h"
#include "../src/platform/drivers.h"
#include "../src/platform/memory.h"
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
