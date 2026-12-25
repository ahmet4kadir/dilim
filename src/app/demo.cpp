// Invented data. Nothing here comes from a real computer.
#include <algorithm>
#include <map>

#include "../core/text.h"
#include "session.h"

namespace dilim::demo {
namespace {

constexpr uint64_t KB = 1024, MB = KB * 1024, GB = MB * 1024;

struct Random {
    uint32_t s;
    uint32_t next() {
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        return s;
    }
    double unit() { return next() / 4294967296.0; }
    uint32_t below(uint32_t n) { return next() % n; }
};

struct Builder {
    struct Item {
        uint64_t size = 0;
        uint32_t mtime = 0, atime = 0, created = 0;
        uint8_t flags = 0;
        std::map<std::wstring, Item> kids;
    };
    uint32_t now;
    Item root;
    Random random;

    Item& at(std::wstring_view path) {
        Item* i = &root;
        while (!path.empty()) {
            const size_t end = std::min(path.find(L'\\'), path.size());
            i->flags |= kDir;
            i = &i->kids[std::wstring(path.substr(0, end))];
            if (!i->created) i->created = i->mtime = now - 420 * kDay;
            path.remove_prefix(std::min(end + 1, path.size()));
        }
        return *i;
    }
    Item& file(const std::wstring& path, uint64_t size, uint32_t age, uint32_t unread = 0) {
        Item& i = at(path);
        i.size = size;
        i.created = i.mtime = now - age * kDay - random.below(kDay);
        i.atime = unread ? now - unread * kDay - random.below(kDay) : i.mtime;
        return i;
    }
    // A folder of similar files with varied sizes.
    void many(const std::wstring& folder, const wchar_t* stem, const wchar_t* ext, int count, uint64_t total, uint32_t age, uint32_t spread = 60) {
        std::vector<double> w(size_t(count), 0.0);
        double sum = 0;
        for (auto& x : w) sum += x = 0.15 + random.unit() * random.unit() * 3;
        for (int i = 0; i < count; ++i) {
            wchar_t n[80];
            swprintf_s(n, L"%s%03d.%s", stem, i + 1, ext);
            const uint32_t a = age + random.below(spread + 1);
            file(folder + L"\\" + n, uint64_t(double(total) * w[size_t(i)] / sum), a, 1 + random.below(a + 1));
        }
    }
    std::unique_ptr<FileTree> build(const std::wstring& path) const {
        auto t = std::make_unique<FileTree>(path);
        add(*t, 0, root);
        t->finish();
        return t;
    }

private:
    static void add(FileTree& t, NodeId parent, const Item& i) {
        if (i.kids.empty()) return;
        ChildBatch b;
        for (const auto& [name, k] : i.kids)
            b.add({name, k.size, (k.size + 4095) / 4096 * 4096, k.mtime, k.atime, uint16_t(k.created / kDay), k.flags, 0});
        NodeId id = t.addChildren(parent, b);
        for (const auto& [name, k] : i.kids) add(t, id++, k);
    }
};

const std::wstring kHome = L"Users\\alex\\";
const std::wstring kSteam = L"Program Files (x86)\\Steam\\steamapps\\common\\";

Builder diskC(uint32_t now) {
    Builder b{now, {}, {0x1234567}};
    b.many(L"Windows\\System32", L"component", L"dll", 220, 14 * GB, 30, 400);
    b.many(L"Windows\\WinSxS", L"package", L"cab", 160, 5 * GB, 60, 500);
    b.many(L"Windows\\SoftwareDistribution\\Download", L"update", L"cab", 24, 4 * GB, 20, 60);
    b.file(L"pagefile.sys", 16 * GB, 0).flags = kSystem | kHidden;
    b.file(L"hiberfil.sys", 13 * GB, 0).flags = kSystem | kHidden;
    b.many(L"Program Files\\Photo Studio", L"module", L"dll", 60, 5 * GB, 90);
    b.many(L"Program Files\\Office Suite", L"office", L"dll", 80, 4 * GB, 40);
    b.many(kSteam + L"Starfall Odyssey", L"world", L"pak", 34, 92 * GB, 300, 20);
    b.many(kSteam + L"Kingdom Builder", L"data", L"pak", 18, 23 * GB, 40, 20);
    b.many(kSteam + L"Rally Horizon", L"track", L"pak", 26, 61 * GB, 510, 20);
    b.many(L"ProgramData\\Package Cache", L"setup", L"msi", 30, 3 * GB, 200);

    const std::wstring local = kHome + L"AppData\\Local\\", roaming = kHome + L"AppData\\Roaming\\";
    b.many(local + L"Temp\\installer-7f21", L"part", L"tmp", 60, 4 * GB, 40, 120);
    b.many(local + L"Google\\Chrome\\User Data\\Default\\Cache", L"data_", L"bin", 90, 2 * GB, 1, 10);
    b.many(local + L"Google\\Chrome\\User Data\\Default\\Code Cache", L"js_", L"bin", 40, 700 * MB, 1, 10);
    b.many(local + L"NVIDIA\\DXCache", L"shader", L"bin", 70, 3 * GB, 2, 60);
    b.many(local + L"npm-cache", L"content", L"bin", 110, 6 * GB, 5, 200);
    b.many(local + L"CrashDumps", L"app.exe.", L"dmp", 6, 2 * GB, 60, 100);
    b.many(roaming + L"discord\\Cache", L"f_", L"bin", 50, 900 * MB, 1, 10);
    b.many(kHome + L".nuget\\packages", L"package", L"nupkg", 120, 7 * GB, 20, 300);
    b.many(kHome + L".cache\\huggingface", L"model", L"safetensors", 5, 19 * GB, 150, 40);
    b.file(local + L"Docker\\wsl\\disk\\docker_data.vhdx", 38 * GB, 1);

    b.file(kHome + L"Downloads\\ubuntu-24.04-desktop-amd64.iso", 6 * GB, 260);
    b.file(kHome + L"Downloads\\GraphicsDriver-setup.exe", 780 * MB, 190);
    b.file(kHome + L"Downloads\\VideoEditor-installer.exe", 2300 * MB, 340);
    b.file(kHome + L"Downloads\\holiday-photos.zip", 4 * GB, 210);
    b.many(kHome + L"Downloads\\holiday-photos", L"IMG_", L"jpg", 80, 4 * GB, 210, 5);
    b.file(kHome + L"Downloads\\conference-talk.mp4", 1800 * MB, 6);
    b.file(kHome + L"Videos\\graduation-raw.mov", 24 * GB, 640, 590);
    b.many(kHome + L"Videos\\Screen recordings", L"recording-", L"mp4", 24, 41 * GB, 20, 500);
    b.many(kHome + L"Pictures\\Camera Roll", L"IMG_", L"jpg", 240, 11 * GB, 5, 900);
    b.many(kHome + L"OneDrive\\Documents\\Thesis", L"chapter", L"docx", 12, 90 * MB, 100, 300);
    b.many(kHome + L"OneDrive\\Documents\\Scans", L"scan", L"pdf", 60, 2 * GB, 100, 600);
    return b;
}

Builder diskD(uint32_t now) {
    Builder b{now, {}, {0x7654321}};
    const auto project = [&](const std::wstring& name, const wchar_t* marker, const wchar_t* folder, uint64_t bytes, uint32_t idle) {
        const std::wstring p = L"Projects\\" + name + L"\\";
        b.file(p + marker, 4 * KB, idle);
        b.many(p + L"src", L"module", L"ts", 30, 4 * MB, idle, 100);
        b.many(p + folder, L"file", L"js", 90, bytes, idle, 30);
    };
    project(L"weather-dashboard", L"package.json", L"node_modules", 1400 * MB, 220);
    project(L"recipe-app", L"package.json", L"node_modules", 980 * MB, 12);
    project(L"portfolio-2023", L"package.json", L"node_modules", 640 * MB, 610);
    project(L"ray-tracer", L"Cargo.toml", L"target", 5200 * MB, 130);
    project(L"inventory-api", L"inventory-api.csproj", L"bin", 420 * MB, 75);
    b.file(L"Projects\\space-game\\ProjectSettings\\version.txt", KB, 400);
    b.many(L"Projects\\space-game\\Assets", L"asset", L"psd", 40, 6 * GB, 400, 60);
    b.many(L"Projects\\space-game\\Library", L"artifact", L"bin", 120, 14 * GB, 400, 30);

    b.file(L"Games\\Old Racer\\racer.exe", 60 * MB, 1200, 900);
    b.many(L"Games\\Old Racer\\data", L"track", L"pak", 20, 27 * GB, 1200, 30);
    b.many(L"Films\\Classics", L"film-", L"mkv", 30, 120 * GB, 100, 1200);
    b.many(L"Films\\Series", L"episode-", L"mkv", 80, 95 * GB, 30, 600);
    b.many(L"Music\\Lossless", L"track-", L"flac", 260, 74 * GB, 60, 1500);
    b.many(L"Music\\Samples", L"loop-", L"wav", 160, 22 * GB, 60, 900);
    b.many(L"Photos\\RAW 2024", L"DSC_", L"arw", 280, 88 * GB, 200, 300);
    b.many(L"Photos\\Edited", L"edit-", L"psd", 60, 31 * GB, 20, 300);
    b.file(L"Backups\\laptop-2022.zip", 64 * GB, 1300);
    b.file(L"Backups\\phone-backup.zip", 28 * GB, 500);
    b.file(L"Backups\\graduation-raw.mov", 24 * GB, 640);
    b.file(L"Virtual machines\\windows-test.vhdx", 47 * GB, 380);
    b.file(L"Virtual machines\\ubuntu-24.04-desktop-amd64.iso", 6 * GB, 300);
    return b;
}

}  // namespace

std::vector<Volume> volumes() {
    const auto make = [](const wchar_t* root, const wchar_t* label, uint64_t total, uint64_t used, uint32_t serial) {
        Volume v;
        v.root = root;
        v.label = label;
        v.fileSystem = L"NTFS";
        v.total = total;
        v.free = total - used;
        v.serial = serial;
        return v;
    };
    return {make(L"C:\\", L"System", 476 * GB, 419 * GB, 1), make(L"D:\\", L"Media", 931 * GB, 663 * GB, 2)};
}

std::unique_ptr<FileTree> disk(const std::wstring& root, uint32_t now) {
    return (root == L"C:\\" ? diskC(now) : diskD(now)).build(root);
}

Environment environment(uint32_t now) {
    KnownPaths p;
    p.users = L"C:\\Users";
    p.profile = L"C:\\Users\\alex";
    p.localAppData = L"C:\\Users\\alex\\AppData\\Local";
    p.roamingAppData = L"C:\\Users\\alex\\AppData\\Roaming";
    p.temp = p.localAppData + L"\\Temp";
    p.downloads = L"C:\\Users\\alex\\Downloads";
    p.desktop = L"C:\\Users\\alex\\Desktop";
    p.documents = L"C:\\Users\\alex\\OneDrive\\Documents";
    p.pictures = L"C:\\Users\\alex\\Pictures";
    p.videos = L"C:\\Users\\alex\\Videos";
    p.windows = L"C:\\Windows";
    p.programDirs = {L"C:\\Program Files", L"C:\\Program Files (x86)", L"C:\\ProgramData"};
    p.oneDrives = {L"C:\\Users\\alex\\OneDrive"};
    Environment e{Protection(p), {}, {}, {}, now};
    const std::wstring lib = L"C:\\" + kSteam;
    e.apps = {{L"Starfall Odyssey", lib + L"Starfall Odyssey", L"100001", now - 295 * kDay, false},
              {L"Kingdom Builder", lib + L"Kingdom Builder", L"100002", now - 3 * kDay, false},
              {L"Rally Horizon", lib + L"Rally Horizon", L"100003", 0, false}};
    e.usage.add(L"D:\\Games\\Old Racer\\racer.exe", now - 880 * kDay, Source::Program);
    e.usage.add(L"C:\\Users\\alex\\Videos\\graduation-raw.mov", now - 588 * kDay, Source::Recent);
    e.usage.finish();
    e.bins = {{L"D:\\", 214, 9 * GB}};
    return e;
}

std::vector<Snapshot> history(uint32_t now) {
    std::vector<Snapshot> out;
    const auto vols = volumes();
    for (const auto& v : vols) {
        const auto tree = disk(v.root, now);
        Snapshot latest = makeSnapshot(*tree, now - 3600);
        latest.serial = v.serial;
        latest.mft = true;
        const double steps[] = {0.80, 0.83, 0.84, 0.90, 0.93, 1.0};
        for (int i = 0; i < 6; ++i) {
            Snapshot s = latest;
            s.time = now - uint32_t(5 - i) * 21 * kDay - 3600;
            uint64_t missing = 0;
            // Older snapshots miss part of a few folders, which then "grew".
            const auto shrink = [&](std::wstring_view folder, double keep) {
                uint64_t cut = 0;
                for (auto& f : s.folders)
                    if (f.path == folder) cut = uint64_t(double(f.bytes) * (1 - keep));
                for (auto& f : s.folders)
                    if (std::wstring_view(folder).starts_with(f.path) && (f.path.empty() || f.path.size() == folder.size() || folder[f.path.size()] == L'\\')) f.bytes -= cut;
                missing += cut;
            };
            const double k = steps[i];
            if (k < 1) {
                if (v.root == L"C:\\") {
                    shrink(kSteam + L"Kingdom Builder", (k - 0.75) * 4 * 0.9);
                    shrink(kHome + L"Videos\\Screen recordings", (k - 0.6) * 2);
                    shrink(kHome + L"AppData\\Local\\npm-cache", k - 0.2);
                } else {
                    shrink(L"Films\\Series", (k - 0.6) * 2);
                    shrink(L"Photos\\Edited", k - 0.1);
                }
            }
            s.total = s.folders.front().bytes;
            s.used = v.used() - missing;
            s.free = v.total - s.used;
            out.push_back(std::move(s));
        }
    }
    return out;
}

MemoryStatus memory() { return {32 * GB, 6 * GB + GB / 2, 31 * GB, 40 * GB}; }

std::vector<AppMemory> apps() {
    const auto app = [](const wchar_t* name, double gigabytes, size_t processes, bool windows = false, bool window = true) {
        return AppMemory{name, (windows ? L"C:\\Windows\\System32\\" : L"C:\\Program Files\\") + std::wstring(name), uint64_t(gigabytes * double(GB)), std::vector<uint32_t>(processes, 1), windows, window && !windows, !windows};
    };
    return {app(L"Starfall Odyssey", 9.6, 1), app(L"Example Browser", 5.2, 34), app(L"Code Studio", 2.7, 18), app(L"Photo Workshop", 1.9, 3), app(L"Chat", 0.92, 6), app(L"Memory Compression", 0.71, 1, true),
            app(L"Music Player", 0.52, 5), app(L"Service Host", 0.48, 74, true), app(L"Windows Explorer", 0.31, 2, true), app(L"Desktop Window Manager", 0.24, 1, true), app(L"Cloud Sync", 0.19, 2, false, false),
            app(L"Antimalware Service", 0.18, 1, true), app(L"Keyboard Lights", 0.11, 2, false, false)};
}

std::vector<DriverInfo> drivers(uint32_t now) {
    const auto driver = [now](const wchar_t* device, const wchar_t* kind, const wchar_t* provider, const wchar_t* version, uint32_t age, uint32_t problem = 0) {
        return DriverInfo{device, kind, provider, version, version[0] ? now - age * kDay : 0, problem, 1};
    };
    return tidyDrivers({driver(L"Example RTX Graphics", L"Display", L"NVIDIA", L"32.0.15.6614", 210), driver(L"Studio Audio", L"MEDIA", L"Example Audio Inc.", L"6.0.9612.1", 890),
                        driver(L"Wi-Fi 6E Adapter", L"Net", L"Intel", L"23.40.0.4", 340), driver(L"Bluetooth Radio", L"Bluetooth", L"Intel", L"23.40.0.2", 352), driver(L"Gigabit Network Adapter", L"Net", L"Example Networks", L"10.68.815.2023", 610),
                        driver(L"Drawing Tablet", L"HIDClass", L"Example Pens", L"16.3.2.3", 1240), driver(L"Unknown USB device", L"USB", L"", L"", 0, 28), driver(L"NVMe Controller", L"SCSIAdapter", L"Microsoft", L"10.0.26100.1", 900)});
}
std::vector<Proposal> proposals() {
    return {{L"C:\\Users\\alex\\Videos\\Screen recordings", L"Raw screen recordings. The edited film seems to be finished, so you can probably delete these.", 0},
            {L"D:\\Virtual machines\\ubuntu-24.04-desktop-amd64.iso", L"An installer image. You can download it again from ubuntu.com.", 0}};
}

std::vector<DiskHealth> health() {
    DiskHealth ssd;
    ssd.model = L"Example NVMe SSD 500GB";
    ssd.letters = L"C:";
    ssd.size = 500'107'862'016;
    ssd.nvme = ssd.readable = true;
    ssd.temperature = 41;
    ssd.lifeUsed = 12;
    ssd.hours = 9140;
    ssd.written = 38ull << 40;
    DiskHealth disk;
    disk.number = 1;
    disk.model = L"Example Desktop HDD 1TB";
    disk.letters = L"D:";
    disk.size = 1'000'204'886'016;
    disk.rotational = disk.readable = true;
    disk.temperature = 36;
    disk.hours = 31870;
    disk.replaced = 16;
    return {ssd, disk};
}

std::vector<StartupEntry> startup() {
    const auto entry = [](const wchar_t* name, const wchar_t* publisher, const wchar_t* app, bool on, StartupSource source = StartupSource::User) {
        StartupEntry e;
        e.source = source;
        e.name = e.key = name;
        e.publisher = publisher;
        e.path = std::wstring(L"C:\\Program Files\\") + app;
        e.command = L"\"" + e.path + L"\" --background";
        e.enabled = on;
        return e;
    };
    auto old = entry(L"Old Printer Helper", L"", L"Old Printer Helper", true);
    old.missing = true;
    return {entry(L"Chat", L"Example Chat Ltd.", L"Chat", true), entry(L"Cloud Sync", L"Example Cloud", L"Cloud Sync", true), entry(L"Example Browser", L"Example Browser Project", L"Example Browser", true),
            entry(L"Keyboard Lights", L"Example Devices", L"Keyboard Lights", true, StartupSource::Machine), entry(L"Music Player", L"Example Music", L"Music Player", true, StartupSource::Store), old,
            entry(L"Game Launcher", L"Example Games", L"Game Launcher", false), entry(L"Updater", L"Example Audio Inc.", L"Updater", false, StartupSource::Machine32)};
}

std::vector<DriverUpdate> driverUpdates(uint32_t now) { return {{L"Intel - Net - 23.60.1.2", L"Intel", now - 40 * kDay}}; }

}  // namespace dilim::demo
