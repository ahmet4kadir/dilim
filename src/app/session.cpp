#include "session.h"

#include <objbase.h>
#include <shlobj.h>

#include <algorithm>

#include "../core/text.h"
#include "../platform/environment.h"

namespace dilim {
namespace {

std::wstring environmentVariable(const wchar_t* name) {
    wchar_t buf[1024];
    const DWORD n = GetEnvironmentVariableW(name, buf, 1024);
    return n && n < 1024 ? std::wstring(buf, n) : std::wstring();
}
std::wstring dataFolder() {
    if (auto d = environmentVariable(L"DILIM_DATA"); !d.empty()) return d;  // development
    PWSTR p = nullptr;
    std::wstring r;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &p))) r = std::wstring(p) + L"\\Dilim";
    CoTaskMemFree(p);
    return r;
}
std::shared_ptr<const Environment> loadEnvironment(const Forest& forest) {
    struct Com {
        HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        ~Com() {
            if (SUCCEEDED(hr)) CoUninitialize();
        }
    } com;
    return std::make_shared<const Environment>(Environment{Protection(loadKnownPaths()), loadUsageIndex(), loadInstalledApps(), loadBins(forest), unixNow()});
}

}  // namespace

Session::Session(bool isDemo, std::function<void()> wake)
    : demo(isDemo), elevated(isElevated()), store(dataFolder()), settings(isDemo ? Settings{} : store.loadSettings()), wake_(std::move(wake)),
      sandbox_(environmentVariable(L"DILIM_SANDBOX")) {
    refreshVolumes();
    for (const auto& v : volumes)
        if (!v.removable) chosen.insert(v.root);
    if (demo)
        for (auto& s : demo::history(unixNow())) demoSnapshots_[std::to_wstring(demoSnapshots_.size())] = std::move(s);
}

Session::~Session() {
    cancelScans();
    cancelDuplicates();
    if (updateSearch) updateSearch->cancel = true;
    if (stopAnalysis_) *stopAnalysis_ = true;
    if (stopQuery_) *stopQuery_ = true;
    for (auto& j : jobs_) j.thread.join();  // a running deletion finishes its item list
}

void Session::post(std::function<void()> f) {
    {
        std::lock_guard guard(lock_);
        done_.push_back(std::move(f));
    }
    wake_();
}
void Session::pump() {
    std::vector<std::function<void()>> work;
    {
        std::lock_guard guard(lock_);
        work.swap(done_);
    }
    for (auto& f : work) f();
}
void Session::start(std::function<void()> work) {
    jobs_.remove_if([](Job& j) {
        if (!*j.finished) return false;
        j.thread.join();
        return true;
    });
    auto finished = std::make_shared<std::atomic<bool>>(false);
    jobs_.push_back({std::thread([this, finished, work = std::move(work)] {
                         try {
                             work();
                         } catch (const std::exception&) {
                             // Typically out of memory: the result is missing, the window lives on.
                             post([this] {
                                 analyzing = querying = false;
                                 duplicateSearch.reset();
                                 updateSearch.reset();
                                 sampling_ = freeing = driversLoading = false;
                             });
                         }
                         *finished = true;
                     }),
                     finished});
}

void Session::refreshVolumes() { volumes = demo ? demo::volumes() : listVolumes(); }

Trees Session::trees() const {
    Trees t;
    for (const auto* d : ready) t.push_back(d->tree);
    return t;
}
Forest Session::raw(const Trees& t) {
    Forest f;
    for (const auto& p : t) f.push_back(p.get());
    return f;
}
Forest Session::forest() const { return raw(trees()); }

Disk* Session::diskOf(uint32_t id) {
    for (auto& d : disks)
        if (d.id == id) return &d;
    return nullptr;
}
Disk* Session::diskByRoot(std::wstring_view root) {
    for (auto& d : disks)
        if (equalsIgnoreCase(d.root, root)) return &d;
    return nullptr;
}
bool Session::scanning() const {
    return std::any_of(disks.begin(), disks.end(), [](const Disk& d) { return d.scanning(); });
}

void Session::scan(const std::vector<std::wstring>& roots) {
    if (deleting || roots.empty()) return;
    if (duplicateSearch) cancelDuplicates();
    for (const auto& root : roots) {
        if (Disk* old = diskByRoot(root)) {
            if (old->scanning()) continue;
            disks.remove_if([&](const Disk& d) { return &d == old; });
        }
        Disk& d = disks.emplace_back();
        d.id = nextId_++;
        d.root = root;
        d.progress = std::make_shared<ScanProgress>();
        if (demo) {
            d.volume = *std::find_if(volumes.begin(), volumes.end(), [&](const auto& v) { return v.root == root; });
            d.tree = demo::disk(root, unixNow());
            d.progress.reset();
            d.mode = ScanMode::Mft;
            d.seconds = d.tree->rootPath() == L"C:\\" ? 6.4 : 2.1;
            d.finishedAt = unixNow();
            continue;
        }
        d.volume = describeVolume(root);
        start([this, id = d.id, root, progress = d.progress, options = ScanOptions{.allowMft = true, .gentle = settings.gentle}] {
            auto result = std::make_shared<ScanResult>();
            try {
                *result = dilim::scan(root, options, *progress);
            } catch (const std::exception&) {
                result->cancelled = true;  // out of memory: drop the partial tree
            }
            if (!result->cancelled && root.size() == 3) {
                Snapshot s = makeSnapshot(*result->tree, result->finishedAt);
                s.serial = result->volume.serial;
                s.mft = result->mode == ScanMode::Mft;
                s.used = result->volume.used();
                s.free = result->volume.free;
                store.saveSnapshot(s);
            }
            post([this, id, result] {
                Disk* disk = diskOf(id);
                if (!disk) return;
                disk->progress.reset();
                if (result->cancelled) {
                    disks.remove_if([&](const Disk& x) { return x.id == id; });
                } else {
                    disk->tree = std::move(result->tree);
                    disk->volume = result->volume;
                    disk->mode = result->mode;
                    disk->seconds = result->seconds;
                    disk->finishedAt = result->finishedAt;
                }
                snapshots.clear();
                refreshVolumes();
                rebuild();
            });
        });
    }
    // Drive order, whatever order they were scanned in.
    disks.sort([](const Disk& a, const Disk& b) { return a.root < b.root; });
    rebuild();
}

void Session::cancelScans() {
    for (auto& d : disks)
        if (d.progress) d.progress->cancel = true;
}

void Session::rebuild() {
    ready.clear();
    for (auto& d : disks)
        if (d.tree && !d.scanning()) ready.push_back(&d);
    ++generation;
    suggestions.clear();
    selected.clear();
    types = {};
    files = {};
    filter.tree = -1;
    duplicatesDone = false;
    if (duplicateSearch) cancelDuplicates();
    analyze();
    runQuery();
}

void Session::analyze() {
    if (stopAnalysis_) *stopAnalysis_ = true;
    analyzing = !ready.empty();
    if (!analyzing) return;
    stopAnalysis_ = std::make_shared<std::atomic<bool>>(false);
    start([this, trees = trees(), stop = stopAnalysis_, days = settings.unusedDays, gen = generation, isDemo = demo] {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
        const Forest forest = raw(trees);
        auto summary = std::make_shared<TypeSummary>(summarizeTypes(forest));
        post([this, summary, gen] {
            if (gen == generation) types = std::move(*summary);
        });
        const auto env = isDemo ? std::make_shared<const Environment>(demo::environment(unixNow())) : loadEnvironment(forest);
        if (*stop) return;
        const RuleInput in{forest, &env->protection, &env->usage, env->apps, env->bins, env->now, days, stop.get()};
        auto found = std::make_shared<std::vector<Suggestion>>(findSuggestions(in));
        post([this, found, env, gen] {
            if (gen != generation) return;
            environment_ = env;
            suggestions = std::move(*found);
            selected.assign(suggestions.size(), 0);
            analyzing = false;
        });
    });
}

uint64_t Session::groupBytes(Group g) const {
    uint64_t sum = 0;
    for (const auto& s : suggestions)
        if (s.group == g && s.action != Action::CopyCommand) sum += s.bytes;
    return sum;
}
uint64_t Session::bytesUpTo(Risk worst) const {
    uint64_t sum = 0;
    for (const auto& s : suggestions)
        if (s.risk <= worst && s.action != Action::CopyCommand) sum += s.bytes;
    return sum;
}
std::vector<const Suggestion*> Session::selection() const {
    std::vector<const Suggestion*> v;
    for (size_t i = 0; i < suggestions.size(); ++i)
        if (selected[i]) v.push_back(&suggestions[i]);
    return v;
}

void Session::runQuery() {
    if (stopQuery_) *stopQuery_ = true;
    querying = !ready.empty();
    if (!querying) return;
    stopQuery_ = std::make_shared<std::atomic<bool>>(false);
    start([this, trees = trees(), stop = stopQuery_, f = filter] {
        auto r = std::make_shared<QueryResult>(query(raw(trees), f, 2000, stop.get()));
        post([this, r, stop] {
            if (*stop) return;
            files = std::move(*r);
            querying = false;
        });
    });
}

void Session::findDuplicates() {
    if (duplicateSearch || ready.empty() || analyzing || !environment_) return;
    duplicateSearch = std::make_shared<DuplicateProgress>();
    start([this, trees = trees(), progress = duplicateSearch, env = environment_, gentle = settings.gentle, gen = generation, isDemo = demo] {
        RuleInput in;
        in.forest = raw(trees);
        in.protection = &env->protection;
        in.apps = env->apps;
        in.now = env->now;
        const auto candidates = duplicateCandidates(in, 1u << 20);
        const auto sets = isDemo ? candidates : confirmDuplicates(in.forest, candidates, gentle, *progress);
        auto found = std::make_shared<std::vector<Suggestion>>();
        for (const auto& s : sets) {
            Suggestion d = duplicateSuggestion(in, s);
            if (!d.items.empty()) found->push_back(std::move(d));
        }
        std::sort(found->begin(), found->end(), [](const auto& a, const auto& b) { return a.bytes > b.bytes; });
        post([this, found, progress, gen] {
            if (duplicateSearch == progress) duplicateSearch.reset();
            if (gen != generation || progress->cancel) return;
            duplicatesDone = true;
            for (size_t i = suggestions.size(); i-- > 0;)
                if (suggestions[i].group == Group::Duplicates) {
                    suggestions.erase(suggestions.begin() + ptrdiff_t(i));
                    selected.erase(selected.begin() + ptrdiff_t(i));
                }
            for (auto& s : *found) suggestions.push_back(std::move(s));
            selected.resize(suggestions.size(), 0);
        });
    });
}
void Session::cancelDuplicates() {
    if (duplicateSearch) duplicateSearch->cancel = true;
    duplicateSearch.reset();
}

S Session::whyProtected(const NodeRef& r) const {
    if (!environment_) return S::WhyProtected;
    if (tree(r).node(r.node).flags & kLink) return S::WhyLink;
    return environment_->protection.check(path(r));
}

void Session::askDelete(const std::vector<const Suggestion*>& chosenOnes) {
    if (!canDelete() || !environment_) return;
    const Plan plan = planItems(forest(), chosenOnes);
    PendingDelete p;
    p.refs = plan.items;
    p.bytes = plan.bytes;
    p.lastCopies = plan.lastCopies.size();
    std::map<std::pair<uint16_t, NodeId>, NodeRef> keepers;
    for (const auto* s : chosenOnes)
        if (s->keep.node != kNoNode)
            for (const auto& r : s->items) keepers[{r.tree, r.node}] = s->keep;
    for (const auto& r : plan.items) {
        const auto& t = tree(r);
        const Node& n = t.node(r.node);
        DeleteItem i{t.path(r.node), t.isDir(r.node), n.size, n.mtime, {}};
        if (const auto k = keepers.find({r.tree, r.node}); k != keepers.end()) {
            const Node& kn = tree(k->second).node(k->second.node);
            i.mustExist = DeleteItem::Copy{path(k->second), kn.size, kn.mtime};
        }
        p.cloud |= environment_->protection.inOneDrive(i.path);
        p.items.push_back(std::move(i));
    }
    if (!p.items.empty()) pending = std::move(p);
}
void Session::askDelete(const NodeRef& r) {
    if (!environment_ || whyProtected(r) != S::Count) return;
    Suggestion s{};
    s.action = Action::Recycle;
    s.items = {r};
    askDelete({&s});
}

void Session::confirmDelete(HWND owner) {
    if (!pending || deleting || !canDelete()) return;
    auto job = std::make_shared<PendingDelete>(std::move(*pending));
    pending.reset();
    deleting = true;
    deleteDone = 0;
    deleteTotal = job->items.size();
    start([this, job, owner, env = environment_, isDemo = demo, sandbox = sandbox_] {
        std::vector<S> results;
        if (isDemo) {
            results.assign(job->items.size(), S::Count);  // never touches the disk
        } else {
            const DeleteOptions options{job->permanent, sandbox, owner};
            results = deleteItems(job->items, env->protection, options, [this](size_t n) { post([this, n] { deleteDone = n; }); });
        }
        post([this, job, results] {
            DeleteReport r;
            r.permanent = job->permanent;
            for (size_t i = 0; i < results.size(); ++i) {
                const NodeRef& ref = job->refs[i];
                if (results[i] == S::Count) {
                    ++r.removed;
                    r.bytes += tree(ref).node(ref.node).alloc;
                    ready[ref.tree]->tree->remove(ref.node);
                } else {
                    r.skipped.emplace_back(job->items[i].path, results[i]);
                }
            }
            report = std::move(r);
            deleting = false;
            refreshVolumes();
            rebuild();
        });
    });
}

void Session::confirmBin(HWND owner) {
    if (!pendingBin || deleting) return;
    const std::wstring root = pendingBin->argument;
    pendingBin.reset();
    if (demo || !sandbox_.empty()) return;
    deleting = true;
    deleteDone = deleteTotal = 0;
    start([this, root, owner] {
        const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        emptyBin(root, owner);
        if (SUCCEEDED(com)) CoUninitialize();
        post([this] {
            deleting = false;
            refreshVolumes();
            rebuild();
        });
    });
}

void Session::refreshMemory() {
    if (demo) {
        memory = demo::memory();
        if (apps.empty()) apps = demo::apps();
        return;
    }
    if (sampling_ || freeing) return;
    sampling_ = true;
    start([this, sampler = sampler_] {
        auto list = std::make_shared<std::vector<AppMemory>>(sampler->sample());
        post([this, list, status = memoryStatus()] {
            sampling_ = false;
            apps = std::move(*list);
            memory = status;
        });
    });
}
void Session::freeMemoryNow() {
    if (freeing || apps.empty()) return;
    closeNote = {};
    if (demo) {
        freed = FreeResult{memory.available, memory.available + (1300ull << 20), 40, false};
        return;
    }
    freeing = true;
    freed.reset();
    // A development sandbox also keeps other programs out of reach.
    start([this, list = sandbox_.empty() ? apps : std::vector<AppMemory>{}, last = lastUsedProcess(), admin = elevated && sandbox_.empty()] {
        post([this, r = freeMemory(list, last, admin)] {
            freeing = false;
            freed = r;
            refreshMemory();
        });
    });
}
void Session::confirmClose() {
    if (!pendingClose) return;
    const AppMemory a = std::move(*pendingClose);
    pendingClose.reset();
    freed.reset();
    if (demo) {
        std::erase_if(apps, [&](const auto& x) { return x.name == a.name; });
        return;
    }
    const bool sent = sandbox_.empty() && askToClose(a.pids);
    closeNote = {sent ? S::CloseAsked : S::CloseFailed, {a.name}};
}

void Session::loadDrivers() {
    if (driversLoading) return;
    if (demo) {
        drivers = demo::drivers(unixNow());
        driversLoaded = true;
        return;
    }
    driversLoading = true;
    start([this] {
        auto list = std::make_shared<std::vector<DriverInfo>>(listDrivers());
        post([this, list] {
            drivers = std::move(*list);
            driversLoaded = true;
            driversLoading = false;
        });
    });
}
void Session::searchDriverUpdates() {
    if (updateSearch) return;
    auto search = std::make_shared<UpdateSearch>();
    if (demo) {
        search->found = demo::driverUpdates(unixNow());
        updateResult = search;
        return;
    }
    updateResult.reset();
    updateSearch = search;
    start([this, search] {
        const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        findDriverUpdates(*search);
        if (SUCCEEDED(com)) CoUninitialize();
        post([this, search] {
            if (updateSearch != search) return;
            updateSearch.reset();
            if (!search->cancel) updateResult = search;
        });
    });
}

void Session::loadHistory() {
    if (!demo) {
        snapshots = store.snapshots();
        return;
    }
    snapshots.clear();
    for (const auto& [key, s] : demoSnapshots_) snapshots.push_back({key, s, 0});
    std::sort(snapshots.begin(), snapshots.end(), [](const auto& a, const auto& b) { return a.header.time > b.header.time; });
}
std::optional<Snapshot> Session::snapshot(const Store::Item& item) const {
    if (!demo) return store.load(item);
    const auto it = demoSnapshots_.find(item.file);
    return it == demoSnapshots_.end() ? std::nullopt : std::optional(it->second);
}
void Session::clearHistory() {
    if (demo) demoSnapshots_.clear();
    else store.clearHistory();
    snapshots.clear();
}

}  // namespace dilim
