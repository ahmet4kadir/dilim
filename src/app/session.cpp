#include "session.h"

#include <objbase.h>
#include <shlobj.h>

#include <algorithm>

#include "../core/text.h"
#include "../platform/environment.h"

namespace dilim {

Session::Session(bool isDemo, std::function<void()> wake)
    : demo(isDemo), elevated(isElevated()), store(dataFolder()), settings(isDemo ? Settings{} : store.loadSettings()), wake_(std::move(wake)),
      sandbox_(environmentVariable(L"DILIM_SANDBOX")) {
    refreshVolumes();
    for (const auto& v : volumes)
        if (!v.removable) chosen.insert(v.root);
    if (demo)
        for (auto& s : demo::history(unixNow())) demoSnapshots_[std::to_wstring(demoSnapshots_.size())] = std::move(s);
    if (demo) demoProposals_ = demo::proposals();
}

Session::~Session() {
    cancelScans();
    cancelDuplicates();
    if (updateSearch) updateSearch->cancel = true;
    if (moving) moving->cancel = true;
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
                                 sampling_ = freeing = driversLoading = healthLoading = startupLoading = false;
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
    proposalsStamp_ = store.proposalsStamp();
    start([this, trees = trees(), stop = stopAnalysis_, days = settings.unusedDays, excluded = settings.excluded, gen = generation, isDemo = demo, proposals = demo ? demoProposals_ : store.proposals()] {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
        const Forest forest = raw(trees);
        auto summary = std::make_shared<TypeSummary>(summarizeTypes(forest));
        post([this, summary, gen] {
            if (gen == generation) types = std::move(*summary);
        });
        std::shared_ptr<const Environment> env;
        if (isDemo) {
            Environment e = demo::environment(unixNow());
            KnownPaths known = e.protection.paths();
            known.excluded = excluded;
            e.protection = Protection(std::move(known));
            env = std::make_shared<const Environment>(std::move(e));
        } else {
            env = loadEnvironment(forest, excluded);
        }
        if (*stop) return;
        const RuleInput in{forest, &env->protection, &env->usage, env->apps, env->bins, env->now, days, stop.get()};
        auto found = std::make_shared<std::vector<Suggestion>>(findSuggestions(in));
        for (auto& s : fromProposals(in, proposals)) found->push_back(std::move(s));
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
        // The assistant may name what a rule already found; count that once.
        if (s.risk <= worst && s.group != Group::Ai && s.action != Action::CopyCommand) sum += s.bytes;
    return sum;
}
std::vector<const Suggestion*> Session::selection() const {
    std::vector<const Suggestion*> v;
    for (size_t i = 0; i < suggestions.size(); ++i)
        if (selected[i]) v.push_back(&suggestions[i]);
    return v;
}

void Session::refreshProposals() {
    // While analyzing, the analysis brings them along.
    if (analyzing || ready.empty() || !environment_ || deleting) return;
    const uint64_t stamp = demo ? 0 : store.proposalsStamp();
    if (!demo && stamp == proposalsStamp_) return;
    proposalsStamp_ = stamp;
    start([this, trees = trees(), env = environment_, gen = generation, proposals = demo ? demoProposals_ : store.proposals()] {
        RuleInput in;
        in.forest = raw(trees);
        in.protection = &env->protection;
        in.usage = &env->usage;
        in.apps = env->apps;
        in.now = env->now;
        auto found = std::make_shared<std::vector<Suggestion>>(fromProposals(in, proposals));
        post([this, found, gen] {
            if (gen != generation || analyzing) return;
            replaceGroup(Group::Ai, std::move(*found));
        });
    });
}
void Session::dismissProposal(const std::wstring& path) {
    if (demo) std::erase_if(demoProposals_, [&](const auto& p) { return path.empty() || equalsIgnoreCase(p.path, path); });
    else store.dropProposal(path);
    refreshProposals();
}

// Swaps the suggestions of one group; the rest keeps its selection.
void Session::replaceGroup(Group g, std::vector<Suggestion> with) {
    std::set<std::wstring> ticked;
    for (size_t i = suggestions.size(); i-- > 0;)
        if (suggestions[i].group == g) {
            if (selected[i]) ticked.insert(suggestions[i].location);
            suggestions.erase(suggestions.begin() + ptrdiff_t(i));
            selected.erase(selected.begin() + ptrdiff_t(i));
        }
    for (auto& s : with) {
        selected.push_back(ticked.contains(s.location));
        suggestions.push_back(std::move(s));
    }
}

void Session::runQuery() {
    if (stopQuery_) *stopQuery_ = true;
    querying = !ready.empty();
    if (!querying) return;
    stopQuery_ = std::make_shared<std::atomic<bool>>(false);
    start([this, trees = trees(), stop = stopQuery_, f = filter] {
        auto r = std::make_shared<QueryResult>(query(raw(trees), f, 2000, stop.get(), true));
        post([this, r, stop] {
            if (*stop) return;
            files = std::move(*r);
            ++queryNumber;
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
            replaceGroup(Group::Duplicates, std::move(*found));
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

S Session::whyNotMovable(const NodeRef& r) const {
    if (const S why = whyProtected(r); why != S::Count) return why;
    const std::wstring p = path(r);
    if (environment_->protection.inOneDrive(p)) return S::WhyOneDrive;
    for (const auto& a : environment_->apps)
        if (!a.steamId.empty() && !a.path.empty() && (isSameOrUnder(p, a.path) || isSameOrUnder(a.path, p))) return S::WhySteam;
    return S::Count;
}
std::vector<const Volume*> Session::moveTargets(const std::vector<NodeRef>& refs) const {
    std::vector<const Volume*> out;
    for (const auto& v : volumes) {
        const bool source = std::any_of(refs.begin(), refs.end(), [&](const auto& r) { return foldChar(tree(r).rootPath()[0]) == foldChar(v.root[0]); });
        if (!source && (v.fileSystem == L"NTFS" || v.fileSystem == L"ReFS")) out.push_back(&v);
    }
    return out;
}
void Session::askMove(std::vector<NodeRef> refs) {
    if (!canDelete() || !environment_) return;
    std::erase_if(refs, [&](const auto& r) { return whyNotMovable(r) != S::Count; });
    if (refs.empty()) return;
    PendingMove m;
    std::map<std::wstring, uint64_t> perDrive;
    for (const auto& r : refs) {
        const auto& t = tree(r);
        const Node& n = t.node(r.node);
        m.items.push_back({t.path(r.node), L"", t.isDir(r.node), n.size, n.mtime});
        m.bytes += n.alloc;
        m.folders |= t.isDir(r.node);
        perDrive[t.rootPath().substr(0, 3)] += n.alloc;
    }
    if (!demo)
        for (const auto& [drive, bytes] : perDrive)
            if (const auto room = binCapacity(drive); room && bytes > *room) m.binTooSmall = true;
    m.refs = std::move(refs);
    pendingMove = std::move(m);
    refreshVolumes();
    const auto targets = moveTargets(pendingMove->refs);
    const auto roomiest = std::max_element(targets.begin(), targets.end(), [](const auto* a, const auto* b) { return a->free < b->free; });
    if (roomiest != targets.end()) setMoveTarget((*roomiest)->root);
}
void Session::setMoveTarget(const std::wstring& folder) {
    if (!pendingMove || !environment_) return;
    const auto targets = moveTargets(pendingMove->refs);
    const auto v = std::find_if(targets.begin(), targets.end(), [&](const auto* t) { return isSameOrUnder(folder, t->root); });
    if (v == targets.end()) return void(notice = Text{S::MoveNoTarget, {}});
    pendingMove->target = folder;
    pendingMove->free = (*v)->free;
    for (auto& i : pendingMove->items) i.to = moveTarget(i.from, environment_->protection.paths(), folder);
}
void Session::confirmMove(HWND owner) {
    if (!pendingMove || !pendingMove->ready() || !canDelete()) return;
    auto job = std::make_shared<PendingMove>(std::move(*pendingMove));
    pendingMove.reset();
    deleting = true;
    deleteDone = 0;
    deleteTotal = job->items.size();
    moving = std::make_shared<MoveProgress>();
    start([this, job, owner, progress = moving, env = environment_, isDemo = demo, sandbox = sandbox_] {
        SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED);  // do not fall asleep half-way
        const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        std::vector<MoveResult> results;
        for (const auto& i : job->items) {
            results.push_back(isDemo ? MoveResult{} : progress->cancel ? MoveResult{S::WhyCancelled, false, {}} : moveItem(i, env->protection, {job->permanent, job->leaveLink, sandbox, owner}, *progress));
            post([this, n = results.size()] { deleteDone = n; });
        }
        if (SUCCEEDED(com)) CoUninitialize();
        SetThreadExecutionState(ES_CONTINUOUS);
        post([this, job, results] {
            DeleteReport r;
            r.moved = true;
            for (size_t i = 0; i < results.size(); ++i) {
                const NodeRef& ref = job->refs[i];
                if (results[i].why != S::Count) {
                    r.skipped.emplace_back(job->items[i].from, results[i].why);
                    continue;
                }
                ++r.removed;
                r.bytes += tree(ref).node(ref.node).alloc;
                ready[ref.tree]->tree->remove(ref.node);
                if (!results[i].leftover.empty()) r.skipped.emplace_back(results[i].leftover, S::ResultLeftover);
            }
            report = std::move(r);
            moving.reset();
            deleting = false;
            refreshVolumes();
            rebuild();
        });
    });
}

void Session::exclude(const std::wstring& path) {
    auto& list = settings.excluded;
    if (path.size() < 3 || std::any_of(list.begin(), list.end(), [&](const auto& e) { return isSameOrUnder(path, e); })) return;
    std::erase_if(list, [&](const auto& e) { return isSameOrUnder(e, path); });
    list.push_back(path);
    std::sort(list.begin(), list.end());
    if (!demo) store.saveSettings(settings);
    duplicatesDone = false;
    if (duplicateSearch) cancelDuplicates();
    analyze();
}
void Session::include(size_t index) {
    if (index >= settings.excluded.size()) return;
    settings.excluded.erase(settings.excluded.begin() + ptrdiff_t(index));
    if (!demo) store.saveSettings(settings);
    duplicatesDone = false;
    if (duplicateSearch) cancelDuplicates();
    analyze();
}

void Session::saveCsv(std::function<std::vector<NodeRef>(const Forest&)> pick, const std::wstring& file) {
    if (file.empty()) return;
    start([this, trees = trees(), pick = std::move(pick), file] {
        const Forest f = raw(trees);
        const auto items = pick(f);
        const bool ok = exportCsv(f, items, file);
        post([this, ok, file, n = items.size()] { notice = ok ? Text{S::ExportDone, {formatCount(n), file}} : Text{S::ExportFailed, {file}}; });
    });
}
void Session::exportFiles(const std::wstring& file) {
    saveCsv([f = filter, n = size_t(files.count)](const Forest& forest) { return query(forest, f, n).top; }, file);
}
void Session::exportFolders(const NodeRef& top, const std::wstring& file) {
    saveCsv([top](const Forest& forest) { return foldersBelow(*forest[top.tree], top); }, file);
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

void Session::loadHealth() {
    if (healthLoading) return;
    if (demo) {
        health = demo::health();
        healthLoaded = true;
        return;
    }
    healthLoading = true;
    start([this] {
        auto list = std::make_shared<std::vector<DiskHealth>>(readDisks());
        post([this, list] {
            health = std::move(*list);
            healthLoaded = true;
            healthLoading = false;
        });
    });
}

void Session::loadStartup() {
    if (startupLoading) return;
    if (demo) {
        if (!startupLoaded) startup = demo::startup();
        startupLoaded = true;
        return;
    }
    startupLoading = true;
    start([this] {
        const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        auto list = std::make_shared<std::vector<StartupEntry>>(listStartup(startupPlaces()));
        if (SUCCEEDED(com)) CoUninitialize();
        post([this, list] {
            startup = std::move(*list);
            startupLoaded = true;
            startupLoading = false;
        });
    });
}
void Session::toggleStartup(size_t i) {
    if (i >= startup.size()) return;
    StartupEntry& e = startup[i];
    // The row stays where it is; sorting it away under the mouse would confuse.
    if (demo || (sandbox_.empty() && setStartup(startupPlaces(), e, !e.enabled))) e.enabled = !e.enabled;
    else notice = Text{S::StartupFailed, {e.name}};
}
uint64_t Session::memoryOf(const StartupEntry& e) const {
    if (e.path.empty()) return 0;
    for (const auto& a : apps)
        if (equalsIgnoreCase(a.path, e.path)) return a.bytes;
    return 0;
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
