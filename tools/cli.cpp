// Developer tool: scans from the command line and prints measurements.
// It only ever reads. File names are printed only with --top and --suggest.
#include <objbase.h>
#include <cstdio>
#include <thread>

#include <windows.h>
#include <psapi.h>

#include "../src/core/text.h"
#include "../src/platform/drivers.h"
#include "../src/platform/environment.h"
#include "../src/platform/health.h"
#include "../src/platform/memory.h"
#include "../src/platform/scanner.h"
#include "../src/platform/startup.h"

using namespace dilim;

static void printMemory(const char* when) {
    PROCESS_MEMORY_COUNTERS_EX m{};
    GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&m), sizeof m);
    printf("%s: private %.1f MB, peak private %.1f MB, working set %.1f MB\n", when, m.PrivateUsage / 1048576.0,
           m.PeakPagefileUsage / 1048576.0, m.WorkingSetSize / 1048576.0);
}

// Compares a random sample with what Windows reports file by file.
static void verifySample(const FileTree& t, int wanted) {
    uint32_t seed = 12345, checked = 0, sizeDiff = 0, allocDiff = 0, gone = 0;
    uint64_t ours = 0, theirs = 0;
    for (int tries = 0; tries < wanted * 20 && checked < uint32_t(wanted); ++tries) {
        seed = seed * 1664525u + 1013904223u;
        const NodeId id = NodeId((uint64_t(seed) * t.count()) >> 32);
        const Node& n = t.node(id);
        if (n.flags & (kDir | kLink | kHardLinkDup)) continue;
        const std::wstring p = extendedPath(t.path(id));
        WIN32_FILE_ATTRIBUTE_DATA a;
        DWORD hi = 0;
        SetLastError(0);
        const DWORD lo = GetCompressedFileSizeW(p.c_str(), &hi);
        if ((lo == INVALID_FILE_SIZE && GetLastError()) || !GetFileAttributesExW(p.c_str(), GetFileExInfoStandard, &a)) {
            ++gone;
            continue;
        }
        ++checked;
        const uint64_t alloc = (uint64_t(hi) << 32) | lo, size = (uint64_t(a.nFileSizeHigh) << 32) | a.nFileSizeLow;
        // GetCompressedFileSize reports the plain size of ordinary files, so
        // round it up to clusters before comparing.
        const uint64_t rounded = (alloc + 4095) / 4096 * 4096;
        sizeDiff += size != n.size;
        const bool ok = n.alloc == alloc || n.alloc == rounded || (n.alloc == 0 && size < 1024);
        allocDiff += !ok;
        if (!ok && allocDiff <= 5) printf("    differs: size %llu, windows %llu, ours %llu, flags %02x\n", size, alloc, uint64_t(n.alloc), n.flags);
        ours += n.alloc;
        theirs += rounded;
    }
    printf("  verified %u files: %u size and %u on-disk mismatches, %u unreadable; total ours %.3f GB, windows %.3f GB\n", checked, sizeDiff,
           allocDiff, gone, ours / 1073741824.0, theirs / 1073741824.0);
}

// Prints what the cleanup page would show, plus the biggest unknown types.
static void printSuggestions(const Forest& forest) {
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return;
    const Protection protection(loadKnownPaths());
    const UsageIndex usage = loadUsageIndex();
    const auto apps = loadInstalledApps();
    printf("\nusage records %zu, installed apps with a folder %zu\n", usage.size(), apps.size());
    for (const auto* t : forest) printf("access dates alive on %s: %s\n", toWtf8(t->rootPath()).c_str(), accessDatesLookAlive(*t, unixNow()) ? "yes" : "no");
    const RuleInput in{forest, &protection, &usage, apps, loadBins(forest), unixNow(), 180, nullptr};
    int group = -1, shown = 0;
    for (const auto& s : findSuggestions(in)) {
        if (int(s.group) != group) {
            group = int(s.group), shown = 0;
            printf("\n== %s\n", toWtf8(tr(groupName(s.group))).c_str());
        }
        if (++shown > 14) continue;
        printf("%10s  [%s, %s]  %s\n            %s\n", toWtf8(formatSize(s.bytes)).c_str(), toWtf8(tr(riskName(s.risk))).c_str(),
               toWtf8(tr(confidenceName(s.usage.confidence))).c_str(), toWtf8(s.location).c_str(), toWtf8(s.reason.str()).c_str());
    }
    printf("\n== biggest unknown types\n");
    int n = 0;
    for (const auto& e : summarizeTypes(forest).extensions)
        if (e.category == Category::Other && n++ < 40) printf(".%s %s  ", e.extension.c_str(), toWtf8(formatSize(e.bytes)).c_str());
    printf("\n");
}

static int printMemory(bool release) {
    MemorySampler sampler;
    const ULONGLONG t0 = GetTickCount64();
    const auto apps = sampler.sample();
    const ULONGLONG t1 = GetTickCount64();
    sampler.sample();
    const auto m = memoryStatus();
    printf("memory: %s of %s in use, first sample %llu ms, next %llu ms\n", toWtf8(formatSize(m.used())).c_str(), toWtf8(formatSize(m.total)).c_str(), t1 - t0, GetTickCount64() - t1);
    for (size_t i = 0; i < std::min<size_t>(apps.size(), 12); ++i)
        printf("%10s  %3zu  %s%s%s\n", toWtf8(formatSize(apps[i].bytes)).c_str(), apps[i].pids.size(), toWtf8(apps[i].name).c_str(), apps[i].windows ? "  [Windows]" : "", apps[i].closable ? "  [closable]" : "");
    if (release) {
        const auto r = freeMemory(apps, lastUsedProcess(), isElevated());
        printf("available before %s, after %s; %d processes trimmed, file cache dropped: %s\n", toWtf8(formatSize(r.before)).c_str(), toWtf8(formatSize(r.after)).c_str(), r.trimmed, r.cache ? "yes" : "no");
    }
    return 0;
}
static int printDrivers(bool online) {
    const ULONGLONG t0 = GetTickCount64();
    const auto list = listDrivers();
    printf("%zu drivers in %llu ms\n", list.size(), GetTickCount64() - t0);
    for (const auto& d : list)
        if (d.problem || !d.microsoft()) printf("%s  %-10s %-16s %s  (%s)%s\n", toWtf8(formatDate(d.date)).c_str(), toWtf8(d.kind).c_str(), toWtf8(d.version).c_str(), toWtf8(d.device).c_str(), toWtf8(d.provider).c_str(), d.problem ? toWtf8(L"  ! " + explainProblem(d.problem).str()).c_str() : "");
    if (!online) return 0;
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return 1;
    UpdateSearch s;
    const ULONGLONG t1 = GetTickCount64();
    findDriverUpdates(s);
    printf("Windows Update: 0x%08lX, %zu drivers, %.1f s\n", static_cast<unsigned long>(s.error), s.found.size(), double(GetTickCount64() - t1) / 1000);
    for (const auto& u : s.found) printf("  %s  %s\n", toWtf8(formatDate(u.date)).c_str(), toWtf8(u.title).c_str());
    return 0;
}

static int printHealth() {
    for (const auto& d : readDisks()) {
        const auto v = judge(d);
        constexpr const char* names[] = {"unknown", "good", "watch", "bad"};
        printf("disk %u  %-6s %s  %s  %s\n", d.number, names[int(v.condition)], toWtf8(d.letters).c_str(), toWtf8(d.model).c_str(), toWtf8(formatSize(d.size)).c_str());
        if (d.temperature) printf("  %d C", *d.temperature);
        if (d.lifeUsed) printf("  life used %d%%", *d.lifeUsed);
        if (d.hours) printf("  %llu h", *d.hours);
        if (d.written) printf("  written %s", toWtf8(formatSize(*d.written)).c_str());
        printf("  replaced %llu, pending %llu, lost %llu, data errors %llu\n", d.replaced, d.pending, d.lost, d.dataErrors);
        for (const auto& r : v.reasons) printf("  %s\n", toWtf8(r.str()).c_str());
    }
    return 0;
}
static int printStartup() {
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;
    constexpr const char* sources[] = {"user", "machine", "machine32", "folder", "common", "store"};
    for (const auto& e : listStartup(startupPlaces()))
        printf("%-3s  %-9s  %s  (%s)%s\n", e.enabled ? "on" : "off", sources[int(e.source)], toWtf8(e.name).c_str(), toWtf8(e.publisher).c_str(), e.missing ? "  ! missing" : "");
    return 0;
}

int wmain(int argc, wchar_t** argv) {
    std::vector<std::wstring> roots;
    ScanOptions options;
    int top = 0, verify = 0;
    bool suggest = false;
    for (int i = 1; i < argc; ++i) {
        const std::wstring_view a = argv[i];
        if (a == L"--fast") options.gentle = false;
        else if (a == L"--no-mft") options.allowMft = false;
        else if (a == L"--suggest") suggest = true;
        else if (a == L"--memory") return printMemory(false);
        else if (a == L"--free-memory") return printMemory(true);
        else if (a == L"--health") return printHealth();
        else if (a == L"--startup") return printStartup();
        else if (a == L"--drivers") return printDrivers(false);
        else if (a == L"--driver-updates") return printDrivers(true);
        else if (a == L"--verify" && i + 1 < argc) verify = _wtoi(argv[++i]);
        else if (a == L"--top" && i + 1 < argc) top = _wtoi(argv[++i]);
        else if (a.starts_with(L"--")) return printf("unknown option\n"), 2;
        else roots.emplace_back(a);
    }
    if (roots.empty()) return printf("usage: dilim-cli [--fast] [--no-mft] [--top N] [--verify N] [--suggest] C:\\ [D:\\ ...]\n       dilim-cli --health | --startup | --memory | --free-memory | --drivers | --driver-updates\n"), 2;
    exposeCloudPlaceholders();
    printMemory("start");

    std::vector<ScanResult> results(roots.size());
    std::vector<ScanProgress> progress(roots.size());
    std::vector<std::thread> threads;
    const ULONGLONG t0 = GetTickCount64();
    for (size_t i = 0; i < roots.size(); ++i) threads.emplace_back([&, i] { results[i] = scan(roots[i], options, progress[i]); });
    for (auto& t : threads) t.join();
    const double wall = (GetTickCount64() - t0) / 1000.0;

    FILETIME c, e, k, u;
    GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u);
    const auto sec = [](FILETIME f) { return ((uint64_t(f.dwHighDateTime) << 32) | f.dwLowDateTime) / 1e7; };
    printf("all scans: %.1f s wall, %.1f s CPU (%.0f%% of one core)\n", wall, sec(k) + sec(u), (sec(k) + sec(u)) / wall * 100);
    printMemory("after scan");
    for (const auto& r : results) {
        const auto& t = *r.tree;
        const uint64_t alloc = t.node(0).alloc, logical = t.node(0).size;
        uint64_t links = 0, cloud = 0, hard = 0, cloudBytes = 0, cloudAlloc = 0;
        for (NodeId i = 1; i < t.count(); ++i) {
            const Node& n = t.node(i);
            links += (n.flags & kLink) != 0;
            hard += (n.flags & kHardLinkDup) != 0;
            if ((n.flags & kCloud) && !(n.flags & kDir)) ++cloud, cloudBytes += n.size, cloudAlloc += n.alloc;
        }
        printf("\n%ls  %s  %.1f s  entries %zu  files %u  denied %u\n", t.rootPath().c_str(), r.mode == ScanMode::Mft ? "MFT" : "folders",
               r.seconds, t.count(), t.fileCount(0), t.deniedCount());
        if (!r.fallbackReason.empty()) printf("  MFT not used: %ls\n", r.fallbackReason.c_str());
        printf("  on disk %.2f GB, logical %.2f GB, volume used %.2f GB (%.1f%% explained)\n", alloc / 1073741824.0,
               logical / 1073741824.0, r.volume.used() / 1073741824.0, r.volume.used() ? 100.0 * alloc / r.volume.used() : 0);
        printf("  links not followed %llu, extra hard links %llu, cloud-only files %llu (%.2f GB logical, %.2f GB on disk)\n", links,
               hard, cloud, cloudBytes / 1073741824.0, cloudAlloc / 1073741824.0);
        printf("  tree memory %.1f MB = %.0f bytes per entry\n", t.memoryBytes() / 1048576.0, double(t.memoryBytes()) / t.count());
        if (verify) verifySample(t, verify);
        int shown = 0;
        for (const NodeId id : t.childrenBySize(0)) {
            if (shown++ >= top) break;
            printf("  %10ls  %ls\n", formatSize(t.node(id).alloc).c_str(), t.name(id).c_str());
        }
    }
    if (suggest) {
        Forest forest;
        for (const auto& r : results) forest.push_back(r.tree.get());
        printSuggestions(forest);
    }
    return 0;
}
