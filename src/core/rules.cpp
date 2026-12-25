#include "rules.h"

#include <algorithm>
#include <unordered_map>
#include <unordered_set>

#include "text.h"

namespace dilim {

S groupName(Group g) {
    constexpr S n[] = {S::GroupTemp, S::GroupCache, S::GroupDownloads, S::GroupDuplicates, S::GroupDeveloper, S::GroupUnused, S::GroupGames, S::GroupWindows, S::GroupBin, S::GroupAi};
    return n[int(g)];
}
S riskName(Risk r) {
    constexpr S n[] = {S::RiskSafe, S::RiskLow, S::RiskMedium, S::RiskHigh};
    return n[int(r)];
}
S confidenceName(Confidence c) {
    constexpr S n[] = {S::ConfLow, S::ConfMedium, S::ConfHigh};
    return n[int(c)];
}

UsageEstimate fileUsage(const FileTree& t, NodeId id, bool accessAlive, const UsageIndex* index, uint32_t now) {
    const Node& n = t.node(id);
    UsageFacts f;
    f.created = uint32_t(n.createdDay) * kDay;
    f.modified = n.mtime;
    f.accessed = t.atime(id);
    f.accessTracked = accessAlive;
    f.accessBulk = accessAlive && touchedInBulk(t, id);
    f.record = index ? index->file(t.path(id)) : nullptr;
    return estimateUsage(f, now);
}

namespace {

constexpr uint64_t MB = 1ull << 20, GB = 1ull << 30;
constexpr uint32_t kTempDays = 7, kDownloadDays = 90, kActiveProjectDays = 14;

enum class Base { Local, Roaming, Profile };
struct CacheEntry {
    Base base;
    const wchar_t* path;  // a component "*" matches every folder
    const wchar_t* app;
    S reason;
    Risk risk;
};
constexpr CacheEntry kCaches[] = {
    {Base::Local, L"Google\\Chrome\\User Data\\*\\Cache", L"Chrome", S::ReasonCache, Risk::Safe},
    {Base::Local, L"Google\\Chrome\\User Data\\*\\Code Cache", L"Chrome", S::ReasonCache, Risk::Safe},
    {Base::Local, L"Google\\Chrome\\User Data\\*\\GPUCache", L"Chrome", S::ReasonCache, Risk::Safe},
    {Base::Local, L"Microsoft\\Edge\\User Data\\*\\Cache", L"Edge", S::ReasonCache, Risk::Safe},
    {Base::Local, L"Microsoft\\Edge\\User Data\\*\\Code Cache", L"Edge", S::ReasonCache, Risk::Safe},
    {Base::Local, L"Microsoft\\Edge\\User Data\\*\\GPUCache", L"Edge", S::ReasonCache, Risk::Safe},
    {Base::Local, L"BraveSoftware\\Brave-Browser\\User Data\\*\\Cache", L"Brave", S::ReasonCache, Risk::Safe},
    {Base::Local, L"BraveSoftware\\Brave-Browser\\User Data\\*\\Code Cache", L"Brave", S::ReasonCache, Risk::Safe},
    {Base::Local, L"Opera Software\\*\\Cache", L"Opera", S::ReasonCache, Risk::Safe},
    {Base::Local, L"Mozilla\\Firefox\\Profiles\\*\\cache2", L"Firefox", S::ReasonCache, Risk::Safe},
    {Base::Local, L"Microsoft\\Windows\\INetCache", L"Windows", S::ReasonCache, Risk::Safe},
    {Base::Local, L"NVIDIA\\DXCache", L"NVIDIA", S::ReasonCache, Risk::Safe},
    {Base::Local, L"NVIDIA\\GLCache", L"NVIDIA", S::ReasonCache, Risk::Safe},
    {Base::Local, L"AMD\\DxCache", L"AMD", S::ReasonCache, Risk::Safe},
    {Base::Local, L"D3DSCache", L"DirectX", S::ReasonCache, Risk::Safe},
    {Base::Local, L"Steam\\htmlcache", L"Steam", S::ReasonCache, Risk::Safe},
    {Base::Local, L"EpicGamesLauncher\\Saved\\webcache*", L"Epic Games", S::ReasonCache, Risk::Safe},
    {Base::Local, L"Spotify\\Data", L"Spotify", S::ReasonCache, Risk::Low},
    {Base::Local, L"UnrealEngine\\Common\\DerivedDataCache", L"Unreal Engine", S::ReasonCache, Risk::Low},
    {Base::Local, L"JetBrains\\*\\caches", L"JetBrains", S::ReasonCache, Risk::Low},
    {Base::Local, L"CrashDumps", L"", S::ReasonCrashDumps, Risk::Safe},
    {Base::Roaming, L"discord\\Cache", L"Discord", S::ReasonCache, Risk::Safe},
    {Base::Roaming, L"discord\\Code Cache", L"Discord", S::ReasonCache, Risk::Safe},
    {Base::Roaming, L"Slack\\Cache", L"Slack", S::ReasonCache, Risk::Safe},
    {Base::Roaming, L"Code\\Cache", L"VS Code", S::ReasonCache, Risk::Safe},
    {Base::Roaming, L"Code\\CachedData", L"VS Code", S::ReasonCache, Risk::Safe},
    {Base::Roaming, L"Code\\CachedExtensionVSIXs", L"VS Code", S::ReasonCache, Risk::Safe},
    {Base::Roaming, L"Adobe\\Common\\Media Cache Files", L"Adobe", S::ReasonCache, Risk::Low},
    {Base::Local, L"npm-cache", L"npm", S::ReasonPackageCache, Risk::Low},
    {Base::Local, L"Yarn\\Cache", L"Yarn", S::ReasonPackageCache, Risk::Low},
    {Base::Local, L"pnpm-cache", L"pnpm", S::ReasonPackageCache, Risk::Low},
    {Base::Local, L"pip\\Cache", L"pip", S::ReasonPackageCache, Risk::Low},
    {Base::Local, L"uv\\cache", L"uv", S::ReasonPackageCache, Risk::Low},
    {Base::Local, L"go-build", L"Go", S::ReasonPackageCache, Risk::Low},
    {Base::Local, L"NuGet\\v3-cache", L"NuGet", S::ReasonPackageCache, Risk::Low},
    {Base::Local, L"electron\\Cache", L"Electron", S::ReasonPackageCache, Risk::Low},
    {Base::Local, L"electron-builder\\Cache", L"electron-builder", S::ReasonPackageCache, Risk::Low},
    {Base::Local, L"ms-playwright", L"Playwright", S::ReasonPackageCache, Risk::Low},
    {Base::Profile, L".nuget\\packages", L"NuGet", S::ReasonPackageCache, Risk::Low},
    {Base::Profile, L".gradle\\caches", L"Gradle", S::ReasonPackageCache, Risk::Low},
    {Base::Profile, L".m2\\repository", L"Maven", S::ReasonPackageCache, Risk::Medium},  // may hold locally installed artifacts
    {Base::Profile, L".cargo\\registry", L"Cargo", S::ReasonPackageCache, Risk::Low},
    {Base::Profile, L".bun\\install\\cache", L"Bun", S::ReasonPackageCache, Risk::Low},
    {Base::Profile, L"go\\pkg\\mod", L"Go", S::ReasonPackageCache, Risk::Low},
    {Base::Profile, L".cache\\huggingface", L"Hugging Face", S::ReasonModelCache, Risk::Medium},
    {Base::Profile, L".cache\\torch", L"PyTorch", S::ReasonModelCache, Risk::Medium},
};

std::wstring days(uint32_t n) { return formatCount(n); }

class Engine {
public:
    explicit Engine(const RuleInput& in) : in_(in), known_(in.protection->paths()), claimed_(in.forest.size()) {
        for (const auto* t : in.forest) alive_.push_back(accessDatesLookAlive(*t, in.now));
    }

    std::vector<Suggestion> run() {
        findAppRoots();
        temp();
        caches();
        bins();
        windows();
        games();
        for (size_t t = 0; t < in_.forest.size(); ++t) walk(uint16_t(t));
        downloads();
        std::stable_sort(out_.begin(), out_.end(), [](const auto& a, const auto& b) { return a.group != b.group ? a.group < b.group : a.bytes > b.bytes; });
        return std::move(out_);
    }

private:
    const FileTree& tree(const NodeRef& r) const { return *in_.forest[r.tree]; }
    bool cancelled() const { return in_.cancel && *in_.cancel; }
    uint32_t ageDays(uint32_t t) const { return t == 0 || t >= in_.now ? 0 : (in_.now - t) / kDay; }

    NodeRef locate(std::wstring_view path) const {
        if (path.empty()) return {};
        for (size_t t = 0; t < in_.forest.size(); ++t) {
            const NodeId id = in_.forest[t]->find(path);
            if (id != kNoNode) return {uint16_t(t), id};
        }
        return {};
    }
    bool claimed(NodeRef r) const { return claimed_[r.tree].contains(r.node); }
    void claim(NodeRef r) { claimed_[r.tree].insert(r.node); }

    // The single exit for suggestions that delete something. Items that the
    // protection refuses are dropped here no matter which rule found them.
    void emit(Suggestion s) {
        if (in_.protection->excluded(s.location)) return;
        if (s.action == Action::Recycle) {
            std::erase_if(s.items, [&](const NodeRef& r) {
                const auto& t = tree(r);
                return (t.node(r.node).flags & (kLink | kDeleted)) || !in_.protection->allowed(t.path(r.node));
            });
            if (s.items.empty()) return;
            s.bytes = 0;
            for (const auto& r : s.items) s.bytes += tree(r).node(r.node).alloc;
            for (const auto& r : s.items) {
                if (!in_.protection->inOneDrive(tree(r).path(r.node))) continue;
                s.note = {S::NoteCloud, {}};
                if (s.risk < Risk::Medium) s.risk = Risk::Medium;
                break;
            }
        }
        if (s.bytes == 0) return;
        for (const auto& r : s.items) claim(r);
        out_.push_back(std::move(s));
    }

    // --- installed programs ---------------------------------------------------
    void findAppRoots() {
        for (const auto& a : in_.apps) {
            const NodeRef r = locate(a.path);
            if (r.node == kNoNode || r.node == 0 || !tree(r).isDir(r.node)) continue;
            // Some installers register "C:\\Program Files" or "D:\\Games" itself.
            const std::wstring path = tree(r).path(r.node);
            if (in_.protection->check(path) == S::WhyContainer) continue;
            bool shared = false;
            for (const auto& d : known_.programDirs) shared |= isSameOrUnder(d, path);
            for (const auto& other : in_.apps) shared |= other.path.size() > path.size() && isSameOrUnder(other.path, path) && other.steamId != a.steamId;
            if (!shared) appRoots_[key(r)] = &a;
        }
    }
    static uint64_t key(NodeRef r) { return (uint64_t(r.tree) << 32) | r.node; }

    void games() {
        for (const auto& [k, app] : appRoots_) {
            const NodeRef r{uint16_t(k >> 32), NodeId(k)};
            const auto& t = tree(r);
            const uint64_t bytes = t.node(r.node).alloc;
            if (bytes < GB) continue;
            Suggestion s;
            s.group = Group::Games;
            s.title = app->name;
            s.location = t.path(r.node);
            s.bytes = bytes;
            s.items = {r};
            s.note = {S::NoteWhole, {}};
            if (!app->steamId.empty()) {
                s.action = Action::SteamUninstall;
                s.argument = app->steamId;
                s.risk = Risk::Low;
                // Steam only counts sessions it started itself. Programs that
                // run at sign-in leave their trace in the Windows records.
                const auto* rec = in_.usage ? in_.usage->newestUnder(t.path(r.node)) : nullptr;
                const uint32_t last = std::max(app->lastPlayed, rec && rec->time <= in_.now ? rec->time : 0);
                if (last) {
                    s.usage = {last, Confidence::High, last == app->lastPlayed ? S::EvidenceSteam : S::EvidenceProgram};
                    if (ageDays(last) < in_.unusedDays) continue;
                    s.reason = {S::ReasonGame, {days(ageDays(last))}};
                } else {
                    const uint32_t installed = uint32_t(t.node(r.node).createdDay) * kDay;
                    if (ageDays(std::max(installed, t.node(r.node).mtime)) < 30) continue;  // just installed
                    s.usage = {0, Confidence::Medium, S::EvidenceSteam};
                    s.reason = {S::ReasonGameNever, {}};
                }
            } else {
                s.action = Action::OpenApps;
                s.risk = Risk::Medium;
                s.usage = folderUsage(r);
                const bool recorded = s.usage.evidence == S::EvidenceProgram;
                if (!recorded && app->microsoft) continue;  // tools that are started indirectly
                if (!s.usage.lastUsed || ageDays(s.usage.lastUsed) < in_.unusedDays) continue;
                s.reason = {S::ReasonApp, {days(ageDays(s.usage.lastUsed))}};
            }
            emit(std::move(s));
        }
    }

    // When was a program folder last used? A usage record of anything inside
    // wins; otherwise the most recent sign of life of its .exe files.
    UsageEstimate folderUsage(NodeRef r) const {
        const auto& t = tree(r);
        const uint32_t newest = t.newest(r.node) <= in_.now ? t.newest(r.node) : 0;
        const uint32_t created = uint32_t(t.node(r.node).createdDay) * kDay;
        if (const auto* rec = in_.usage ? in_.usage->newestUnder(t.path(r.node)) : nullptr)
            return {std::max(rec->time, created), Confidence::High, S::EvidenceProgram};
        uint32_t last = 0;
        std::vector<std::pair<NodeId, int>> stack{{r.node, 0}};
        while (!stack.empty()) {
            const auto [id, depth] = stack.back();
            stack.pop_back();
            t.forChildren(id, [&, d = depth](NodeId c) {
                if (t.isDir(c)) {
                    if (d < 4) stack.push_back({c, d + 1});
                } else if (std::string_view(t.rawName(c)).ends_with(".exe") && !touchedInBulk(t, c)) {
                    last = std::max(last, t.atime(c) <= in_.now ? t.atime(c) : 0);
                }
            });
        }
        if (alive_[r.tree] && last) return {std::max({last, newest, created}), Confidence::Medium, S::EvidenceAccess};
        return {std::max(newest, created), Confidence::Low, S::EvidenceNoTracking};
    }

    // --- temp, caches, recycle bin ----------------------------------------------
    void temp() {
        const NodeRef dir = locate(known_.temp);
        if (dir.node == kNoNode) return;
        const auto& t = tree(dir);
        Suggestion s;
        s.group = Group::Temp;
        s.risk = Risk::Safe;
        s.title = tr(S::GroupTemp);
        s.location = known_.temp;
        s.reason = {S::ReasonTemp, {days(kTempDays)}};
        uint32_t newest = 0;
        t.forChildren(dir.node, [&](NodeId c) {
            const uint32_t last = std::max({t.newest(c), t.node(c).mtime, uint32_t(t.node(c).createdDay) * kDay});
            if (ageDays(last) < kTempDays) return;
            s.items.push_back({dir.tree, c});
            newest = std::max(newest, last);
        });
        s.usage = {newest, Confidence::High, S::ColModified};
        emit(std::move(s));
        claim(dir);  // no other rule looks in here
    }

    void expand(NodeRef at, std::wstring_view path, std::vector<NodeRef>& found) const {
        const auto& t = tree(at);
        const size_t cut = std::min(path.find(L'\\'), path.size());
        const auto part = path.substr(0, cut);
        const auto rest = path.substr(std::min(cut + 1, path.size()));
        const auto visit = [&](NodeId c) {
            if (!t.isDir(c) || (t.node(c).flags & kLink)) return;
            if (rest.empty()) found.push_back({at.tree, c});
            else expand({at.tree, c}, rest, found);
        };
        if (part.find(L'*') != std::wstring_view::npos) {
            const std::wstring pattern = fold(part);
            t.forChildren(at.node, [&](NodeId c) {
                if (matchPattern(fold(t.name(c)), pattern)) visit(c);
            });
        } else if (const NodeId c = t.child(at.node, part); c != kNoNode) {
            visit(c);
        }
    }

    void caches() {
        const NodeRef bases[] = {locate(known_.localAppData), locate(known_.roamingAppData), locate(known_.profile)};
        // One line per program, even when its cache has several folders.
        std::vector<Suggestion> merged;
        for (const auto& c : kCaches) {
            const NodeRef base = bases[int(c.base)];
            if (base.node == kNoNode) continue;
            std::vector<NodeRef> found;
            expand(base, c.path, found);
            if (found.empty()) continue;
            const bool dumps = c.reason == S::ReasonCrashDumps;
            const std::wstring title = dumps ? L"CrashDumps" : c.app;
            auto it = std::find_if(merged.begin(), merged.end(), [&](const auto& s) { return s.title == title && s.reason.id == c.reason; });
            if (it == merged.end()) {
                Suggestion s;
                s.group = Group::Cache;
                s.risk = c.risk;
                s.title = title;
                s.location = tree(found.front()).path(found.front().node);
                s.reason = {c.reason, dumps ? std::vector<std::wstring>{} : std::vector<std::wstring>{c.app}};
                merged.push_back(std::move(s));
                it = merged.end() - 1;
            }
            it->items.insert(it->items.end(), found.begin(), found.end());
        }
        for (auto& s : merged) {
            uint64_t bytes = 0;
            for (const auto& r : s.items) bytes += tree(r).node(r.node).alloc;
            if (bytes >= 5 * MB) emit(std::move(s));
        }
    }

    void bins() {
        for (const auto& b : in_.bins) {
            if (!b.items || !b.bytes) continue;
            Suggestion s;
            s.group = Group::Bin;
            s.risk = Risk::Medium;
            s.action = Action::EmptyBin;
            s.title = std::wstring(tr(S::GroupBin)) + L" " + b.root.substr(0, 2);
            s.location = b.root;
            s.bytes = b.bytes;
            s.reason = {S::ReasonBin, {formatCount(b.items), b.root.substr(0, 2)}};
            s.argument = b.root;
            emit(std::move(s));
        }
    }

    // What Windows leaves behind after updates. Only Windows itself removes
    // these, through its own Disk Cleanup; here they are measured and shown.
    void windows() {
        struct Leftover {
            const wchar_t* path;
            S reason;
            Risk risk;
        };
        constexpr Leftover leftovers[] = {
            {L"Windows.old", S::ReasonWindowsOld, Risk::Medium},
            {L"$WINDOWS.~BT", S::ReasonWindowsSetup, Risk::Low},
            {L"$Windows.~WS", S::ReasonWindowsSetup, Risk::Low},
            {L"Windows\\SoftwareDistribution\\Download", S::ReasonWindowsUpdate, Risk::Low},
            {L"Windows\\MEMORY.DMP", S::ReasonWindowsDump, Risk::Low},
        };
        if (known_.windows.size() < 3) return;
        const std::wstring drive = known_.windows.substr(0, 3);
        for (const auto& l : leftovers) {
            const NodeRef r = locate(drive + l.path);
            if (r.node == kNoNode || tree(r).node(r.node).alloc < 50 * MB) continue;
            Suggestion s;
            s.group = Group::Windows;
            s.risk = l.risk;
            s.action = Action::WindowsCleanup;
            s.title = tree(r).name(r.node) == L"Download" ? L"Windows Update" : tree(r).name(r.node);
            s.location = tree(r).path(r.node);
            s.items = {r};
            s.bytes = tree(r).node(r.node).alloc;
            s.reason = {l.reason, {}};
            s.note = {S::NoteWindows, {}};
            s.argument = drive.substr(0, 2);
            emit(std::move(s));
        }
    }

    // --- one walk for developer folders, portable programs and big files -----------
    struct DirFacts {
        bool exe = false, dll = false, code = false;
    };
    DirFacts look(const FileTree& t, NodeId dir) const {
        DirFacts f;
        t.forChildren(dir, [&](NodeId c) {
            const auto n = t.rawName(c);
            if (t.isDir(c)) {
                f.code |= n == ".git";
                return;
            }
            if (n.size() < 4) return;
            const auto ext = n.substr(n.size() - 4);
            f.exe |= _strnicmp(ext.data(), ".exe", 4) == 0;
            f.dll |= _strnicmp(ext.data(), ".dll", 4) == 0;
            f.code |= n.ends_with(".sln") || n.ends_with(".slnx") || n == "package.json" || n == "CMakeLists.txt" || n == "Cargo.toml" || n == ".git";
        });
        return f;
    }

    void walk(uint16_t ti) {
        const FileTree& t = *in_.forest[ti];
        struct Item {
            NodeId id;
            uint8_t depth;
            bool inApp;       // inside a program: single files belong to it
            bool noPersonal;  // AppData and dot-folders: never suggest single files
        };
        std::vector<Item> stack{{0, 0, false, false}};
        while (!stack.empty() && !cancelled()) {
            const Item it = stack.back();
            stack.pop_back();
            const std::wstring path = t.path(it.id);
            if (in_.protection->isSystemTree(path)) continue;
            if (!known_.users.empty() && isSameOrUnder(path, known_.users) && in_.protection->check(path) == S::WhyOtherUser) continue;
            const bool personalRoot = equalsIgnoreCase(path, known_.downloads) || equalsIgnoreCase(path, known_.desktop) || equalsIgnoreCase(path, known_.documents);
            Item next{0, uint8_t(std::min(it.depth + 1, 250)), it.inApp, it.noPersonal};
            next.noPersonal |= isAppData(path);
            next.inApp |= appRoots_.contains(key({ti, it.id}));
            if (equalsIgnoreCase(path, known_.downloads)) continue;  // has its own rule

            const DirFacts facts = look(t, it.id);
            const bool program = facts.exe && !personalRoot && it.id != 0 && !facts.code;
            if (program && !next.inApp && !next.noPersonal && it.depth <= 5 && portable({ti, it.id})) continue;
            next.inApp |= program || (facts.dll && it.id != 0 && !facts.code);

            const bool profileRoot = equalsIgnoreCase(path, known_.profile);
            t.forChildren(it.id, [&](NodeId c) {
                const Node& n = t.node(c);
                if (n.flags & kLink || claimed({ti, c})) return;
                if (n.flags & kDir) {
                    if (n.alloc < 10 * MB) return;
                    if (!next.noPersonal && !next.inApp && developer({ti, it.id}, {ti, c})) return;
                    Item child = next;
                    child.id = c;
                    // Editors and tools keep their own data in ~/.name
                    if (profileRoot && t.rawName(c).starts_with('.')) child.noPersonal = true;
                    stack.push_back(child);
                } else if (n.alloc >= 100 * MB) {
                    if (n.size && endsWithIgnoreCase(t.name(c), L".vhdx") && docker({ti, c}, path)) return;
                    if (!next.inApp && !next.noPersonal) unusedFile({ti, c});
                }
            });
        }
    }
    bool isAppData(std::wstring_view path) const {
        return !known_.profile.empty() && equalsIgnoreCase(path, joinPath(known_.profile, L"AppData"));
    }

    bool has(const FileTree& t, NodeId dir, std::wstring_view name) const { return t.child(dir, name) != kNoNode; }
    bool hasExtension(const FileTree& t, NodeId dir, std::initializer_list<std::string_view> list) const {
        bool found = false;
        t.forChildren(dir, [&](NodeId c) {
            if (found || t.isDir(c)) return;
            for (const auto e : list) found |= t.rawName(c).ends_with(e);
        });
        return found;
    }

    bool developer(NodeRef parent, NodeRef dir) {
        const auto& t = tree(dir);
        const NodeId p = parent.node, d = dir.node;
        const std::string name(t.rawName(d));
        const wchar_t *command = nullptr, *project = nullptr;
        bool cmakeRoot = false;
        if (name == "node_modules" && has(t, p, L"package.json")) command = L"npm install";
        else if ((name == "bin" || name == "obj") && hasExtension(t, p, {".csproj", ".vbproj", ".fsproj", ".vcxproj"})) project = L".NET";
        else if (name == "target" && has(t, p, L"Cargo.toml")) project = L"Rust";
        else if (name == "target" && has(t, p, L"pom.xml")) project = L"Maven";
        else if ((name == "build" || name == ".gradle") && (has(t, p, L"build.gradle") || has(t, p, L"build.gradle.kts"))) project = L"Gradle";
        else if ((name == ".next" || name == ".nuxt" || name == ".parcel-cache" || name == ".turbo") && has(t, p, L"package.json")) project = L"JavaScript";
        else if (name == "Library" && has(t, p, L"Assets") && has(t, p, L"ProjectSettings")) project = L"Unity";
        else if ((name == "Intermediate" || name == "DerivedDataCache") && hasExtension(t, p, {".uproject"})) project = L"Unreal";
        else if (name == ".vs" && hasExtension(t, p, {".sln", ".slnx"})) project = L"Visual Studio";
        else if (has(t, d, L"pyvenv.cfg")) command = L"python -m venv";
        else if (has(t, d, L"CMakeCache.txt") && !has(t, d, L"CMakeLists.txt")) project = L"CMake", cmakeRoot = true;
        if (!command && !project) return false;

        // The project counts as touched when anything besides the generated
        // folders changed.
        uint32_t touched = 0;
        t.forChildren(p, [&](NodeId c) {
            const auto n = t.rawName(c);
            if (c == d || n == "node_modules" || n == "bin" || n == "obj" || n == "target" || n == "build" || n == ".vs") return;
            if (t.newest(c) <= in_.now) touched = std::max(touched, t.newest(c));
        });
        if (!touched || cmakeRoot) touched = std::max(touched, std::min(t.newest(d), in_.now));
        const uint32_t idle = ageDays(touched);
        if (idle < kActiveProjectDays) return true;  // in use: rebuilding would only cost time
        Suggestion s;
        s.group = Group::Developer;
        s.risk = idle >= 30 ? Risk::Low : Risk::Medium;
        s.title = std::wstring(p ? t.name(p) : t.rootPath()) + L" \x203A " + t.name(d);
        s.location = t.path(d);
        s.items = {dir};
        s.reason = {command ? S::ReasonDevRestore : S::ReasonDevBuild, {command ? command : project, days(idle)}};
        s.usage = {touched, Confidence::Medium, S::EvidenceProject};
        emit(std::move(s));
        return true;
    }

    bool docker(NodeRef file, std::wstring_view folder) {
        const auto& t = tree(file);
        const std::wstring name = fold(t.name(file.node));
        const bool isDocker = containsFolded(folder, L"docker");
        if (!isDocker && name != fold(L"ext4.vhdx")) return false;
        Suggestion s;
        s.group = Group::Developer;
        s.risk = Risk::High;
        s.action = Action::CopyCommand;
        s.argument = isDocker ? L"docker system prune" : L"wsl --list --verbose";
        s.title = isDocker ? L"Docker" : L"WSL";
        s.location = t.path(file.node);
        s.items = {file};
        s.bytes = t.node(file.node).alloc;
        s.reason = {S::ReasonDocker, {}};
        emit(std::move(s));
        return true;
    }
    static bool containsFolded(std::wstring_view text, std::wstring_view part) { return fold(text).find(fold(part)) != std::wstring::npos; }

    bool portable(NodeRef dir) {
        const auto& t = tree(dir);
        if (t.node(dir.node).alloc < 2 * GB) return false;
        if (in_.protection->check(t.path(dir.node)) != S::Count) return false;
        const UsageEstimate u = folderUsage(dir);
        if (!u.lastUsed || ageDays(u.lastUsed) < in_.unusedDays) return false;
        Suggestion s;
        s.group = Group::Games;
        s.risk = Risk::High;
        s.title = t.name(dir.node);
        s.location = t.path(dir.node);
        s.items = {dir};
        s.usage = u;
        s.reason = {S::ReasonPortable, {days(ageDays(u.lastUsed))}};
        emit(std::move(s));
        return true;
    }

    void unusedFile(NodeRef r) {
        const auto& t = tree(r);
        const Node& n = t.node(r.node);
        if (n.flags & (kHardLinkDup | kSystem)) return;
        switch (n.category) {
        case Category::Video: case Category::Images: case Category::Archives: case Category::Audio:
        case Category::Documents: case Category::DiskImages:
            break;
        default: {
            // Installers are fine; other program data belongs to something.
            const std::wstring name = t.name(r.node);
            if (!endsWithIgnoreCase(name, L".msi")) return;
        }
        }
        const UsageEstimate u = fileUsage(t, r.node, alive_[r.tree], in_.usage, in_.now);
        if (!u.lastUsed || ageDays(u.lastUsed) < in_.unusedDays) return;
        Suggestion s;
        s.group = Group::Unused;
        // Unused is not the same as unwanted: a home video or a backup may be
        // the only copy there is. Only installers can be downloaded again.
        const bool replaceable = endsWithIgnoreCase(t.name(r.node), L".msi");
        s.risk = replaceable ? Risk::Medium : Risk::High;
        s.title = t.name(r.node);
        s.location = t.path(r.node);
        s.items = {r};
        s.usage = u;
        s.reason = {replaceable ? S::ReasonInstaller : S::ReasonUnused, {days(ageDays(u.lastUsed))}};
        emit(std::move(s));
    }

    // --- downloads -----------------------------------------------------------------
    void downloads() {
        const NodeRef dir = locate(known_.downloads);
        if (dir.node == kNoNode) return;
        const auto& t = tree(dir);
        Suggestion small;
        small.group = Group::Downloads;
        small.risk = Risk::Medium;
        t.forChildren(dir.node, [&](NodeId c) {
            const NodeRef r{dir.tree, c};
            const Node& n = t.node(c);
            if ((n.flags & kLink) || claimed(r) || n.alloc == 0 || equalsIgnoreCase(t.name(c), L"desktop.ini")) return;
            UsageEstimate u;
            if (t.isDir(c)) {
                const uint32_t newest = t.newest(c) <= in_.now ? t.newest(c) : 0;
                u = {std::max(newest, uint32_t(n.createdDay) * kDay), Confidence::Medium, S::ColModified};
                if (const auto* rec = in_.usage ? in_.usage->newestUnder(t.path(c)) : nullptr; rec && rec->time >= u.lastUsed)
                    u = {rec->time, Confidence::High, rec->source == Source::Recent ? S::EvidenceRecent : S::EvidenceProgram};
            } else {
                u = fileUsage(t, c, alive_[r.tree], in_.usage, in_.now);
            }
            if (ageDays(u.lastUsed) < kDownloadDays) return;
            if (n.alloc < 20 * MB) {
                small.items.push_back(r);
                small.usage.lastUsed = std::max(small.usage.lastUsed, u.lastUsed);
                return;
            }
            Suggestion s;
            s.group = Group::Downloads;
            s.risk = Risk::Medium;
            s.title = t.name(c);
            s.location = t.path(c);
            s.items = {r};
            s.usage = u;
            s.reason = {S::ReasonDownload, {days(ageDays(u.lastUsed))}};
            if (!t.isDir(c)) {
                const std::wstring name = t.name(c);
                if (endsWithIgnoreCase(name, L".exe") || endsWithIgnoreCase(name, L".msi")) {
                    s.reason.id = S::ReasonInstaller;
                    s.risk = Risk::Low;
                } else if (n.category == Category::Archives) {
                    const NodeId twin = t.child(dir.node, name.substr(0, name.rfind(L'.')));
                    if (twin != kNoNode && t.isDir(twin)) {
                        s.reason = {S::ReasonExtracted, {}};
                        s.risk = Risk::Low;
                    }
                }
            }
            emit(std::move(s));
        });
        if (!small.items.empty()) {
            small.title = trf(S::ReasonSmallDownloads, {formatCount(small.items.size()), days(kDownloadDays)});
            small.location = known_.downloads;
            small.reason = {S::ReasonSmallDownloads, {formatCount(small.items.size()), days(kDownloadDays)}};
            small.usage.evidence = S::ColModified;
            emit(std::move(small));
        }
    }

    const RuleInput& in_;
    const KnownPaths& known_;
    std::vector<bool> alive_;
    std::vector<std::unordered_set<NodeId>> claimed_;
    std::unordered_map<uint64_t, const InstalledApp*> appRoots_;
    std::vector<Suggestion> out_;
};

}  // namespace

std::vector<Suggestion> findSuggestions(const RuleInput& in) { return Engine(in).run(); }

std::vector<std::vector<NodeRef>> duplicateCandidates(const RuleInput& in, uint64_t minBytes) {
    struct Item {
        uint64_t size;
        NodeRef ref;
    };
    std::vector<Item> files;
    for (size_t ti = 0; ti < in.forest.size(); ++ti) {
        const auto& t = *in.forest[ti];
        struct Dir {
            NodeId id;
            bool skipFiles;
        };
        std::vector<Dir> stack{{0, false}};
        while (!stack.empty()) {
            const Dir d = stack.back();
            stack.pop_back();
            const std::wstring path = t.path(d.id);
            // Programs and AppData are full of identical files that must all stay.
            if (in.protection->isSystemTree(path) || in.protection->check(path) == S::WhyOtherUser) continue;
            const auto& known = in.protection->paths();
            if (!known.profile.empty() && equalsIgnoreCase(path, joinPath(known.profile, L"AppData"))) continue;
            bool program = false;
            for (const auto& a : in.apps) program |= !a.path.empty() && equalsIgnoreCase(path, a.path);
            if (program) continue;
            bool exe = false, dll = false;
            t.forChildren(d.id, [&](NodeId c) {
                const auto n = t.rawName(c);
                exe |= n.ends_with(".exe");
                dll |= n.ends_with(".dll");
            });
            if (exe && dll && !equalsIgnoreCase(path, known.downloads)) continue;
            t.forChildren(d.id, [&](NodeId c) {
                const Node& n = t.node(c);
                if (n.flags & (kLink | kCloud | kHardLinkDup | kSystem)) return;
                if (n.flags & kDir) {
                    const auto name = t.rawName(c);
                    if (n.alloc >= minBytes && name != "node_modules" && name != ".git" && !name.starts_with('$')) stack.push_back({c, false});
                } else if (n.size >= minBytes) {
                    files.push_back({n.size, {uint16_t(ti), c}});
                }
            });
        }
    }
    std::sort(files.begin(), files.end(), [](const Item& a, const Item& b) {
        return a.size != b.size ? a.size > b.size : std::pair(a.ref.tree, a.ref.node) < std::pair(b.ref.tree, b.ref.node);
    });
    std::vector<std::vector<NodeRef>> groups;
    for (size_t i = 0; i < files.size();) {
        size_t j = i + 1;
        while (j < files.size() && files[j].size == files[i].size) ++j;
        if (j - i > 1) {
            auto& g = groups.emplace_back();
            for (size_t k = i; k < j; ++k) g.push_back(files[k].ref);
        }
        i = j;
    }
    return groups;
}

Suggestion duplicateSuggestion(const RuleInput& in, std::vector<NodeRef> same) {
    const auto rank = [&](const NodeRef& r) {
        const auto& t = *in.forest[r.tree];
        const std::wstring p = t.path(r.node);
        const bool temporaryPlace = isSameOrUnder(p, in.protection->paths().downloads) || isSameOrUnder(p, in.protection->paths().desktop);
        const bool untouchable = !in.protection->allowed(p);
        return std::tuple(!untouchable, temporaryPlace, t.node(r.node).createdDay, p.size(), p);
    };
    std::sort(same.begin(), same.end(), [&](const NodeRef& a, const NodeRef& b) { return rank(a) < rank(b); });
    Suggestion s;
    s.group = Group::Duplicates;
    s.risk = Risk::Medium;
    s.keep = same.front();
    const auto& kt = *in.forest[s.keep.tree];
    s.title = kt.name(s.keep.node);
    s.reason = {S::ReasonDuplicate, {formatCount(same.size()), kt.path(s.keep.node)}};
    for (size_t i = 1; i < same.size(); ++i) {
        const auto& t = *in.forest[same[i].tree];
        const std::wstring p = t.path(same[i].node);
        if (!in.protection->allowed(p)) continue;
        if (in.protection->inOneDrive(p)) s.note = {S::NoteCloud, {}};
        if (s.location.empty()) s.location = p;
        s.items.push_back(same[i]);
        s.bytes += t.node(same[i].node).alloc;
    }
    return s;
}

S whyNotProposable(const Protection& protection, const std::vector<InstalledApp>& apps, std::wstring_view path) {
    if (const S why = protection.check(path); why != S::Count) return why;
    for (const auto& a : apps)
        if (!a.path.empty() && (isSameOrUnder(path, a.path) || isSameOrUnder(a.path, path))) return S::WhyInstalled;
    return S::Count;
}

std::vector<Suggestion> fromProposals(const RuleInput& in, const std::vector<Proposal>& proposals) {
    std::vector<Suggestion> out;
    std::vector<int> alive(in.forest.size(), -1);  // looked up only when needed
    for (const auto& p : proposals) {
        if (whyNotProposable(*in.protection, in.apps, p.path) != S::Count) continue;
        for (size_t i = 0; i < in.forest.size(); ++i) {
            const FileTree& t = *in.forest[i];
            if (!isSameOrUnder(p.path, t.rootPath())) continue;
            const NodeId id = t.find(p.path);
            if (id == kNoNode || (t.node(id).flags & kLink)) continue;
            Suggestion s;
            s.group = Group::Ai;
            // The assistant saw names and dates, not the contents.
            s.risk = Risk::High;
            s.title = t.name(id);
            s.location = t.path(id);
            s.items = {{uint16_t(i), id}};
            s.bytes = t.node(id).alloc;
            s.reason = {S::ReasonAi, {p.reason}};
            if (in.protection->inOneDrive(s.location)) s.note = {S::NoteCloud, {}};
            if (!t.isDir(id)) {
                if (alive[i] < 0) alive[i] = accessDatesLookAlive(t, in.now);
                s.usage = fileUsage(t, id, alive[i] > 0, in.usage, in.now);
            }
            out.push_back(std::move(s));
            break;
        }
    }
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.bytes > b.bytes; });
    return out;
}

Plan planItems(const Forest& forest, const std::vector<const Suggestion*>& chosen) {
    const auto key = [](const NodeRef& r) { return (uint64_t(r.tree) << 32) | r.node; };
    const auto order = [&](const NodeRef& a, const NodeRef& b) { return key(a) < key(b); };
    Plan plan;
    std::unordered_set<uint64_t> kept;
    const auto covered = [&](const NodeRef& r, bool self) {
        const auto& t = *forest[r.tree];
        for (NodeId p = self ? r.node : t.node(r.node).parent; p != kNoNode; p = t.node(p).parent)
            if (!t.alive(p) || kept.contains(key({r.tree, p}))) return true;
        return false;
    };
    // Ancestors have smaller ids, so in sorted order they are already kept
    // when one of their descendants is examined.
    const auto take = [&](std::vector<NodeRef> all) {
        std::sort(all.begin(), all.end(), order);
        for (const auto& r : all) {
            const auto& t = *forest[r.tree];
            if (!t.alive(r.node) || covered(r, true)) continue;
            kept.insert(key(r));
            plan.bytes += t.node(r.node).alloc;
            plan.items.push_back(r);
        }
    };
    std::vector<NodeRef> plain;
    for (const auto* s : chosen)
        if (s->action == Action::Recycle && s->keep.node == kNoNode) plain.insert(plain.end(), s->items.begin(), s->items.end());
    take(std::move(plain));
    // Duplicates last: only now is it known which copies the rest removes.
    for (const auto* s : chosen) {
        if (s->action != Action::Recycle || s->keep.node == kNoNode) continue;
        if (covered(s->keep, true)) {
            for (const auto& r : s->items)
                if (!covered(r, true)) plan.lastCopies.push_back(r);
        } else {
            take(s->items);
        }
    }
    return plan;
}

}  // namespace dilim
