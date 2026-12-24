// Application state and background work, independent of the window.
// All members are used from the UI thread only; workers hand their results
// back through post().
#pragma once
#include <list>
#include <map>
#include <mutex>
#include <set>
#include <thread>

#include "../core/history.h"
#include "../core/query.h"
#include "../core/rules.h"
#include "../platform/deleter.h"
#include "../platform/drivers.h"
#include "../platform/duplicates.h"
#include "../platform/memory.h"
#include "../platform/scanner.h"
#include "../platform/store.h"

namespace dilim {

struct Environment {
    Protection protection;
    UsageIndex usage;
    std::vector<InstalledApp> apps;
    std::vector<BinInfo> bins;
    uint32_t now = 0;
};

struct Disk {
    uint32_t id = 0;
    std::wstring root;
    Volume volume;
    std::shared_ptr<ScanProgress> progress;  // set while scanning
    std::shared_ptr<FileTree> tree;
    ScanMode mode = ScanMode::Directory;
    double seconds = 0;
    uint32_t finishedAt = 0;
    bool scanning() const { return progress != nullptr; }
};

using Trees = std::vector<std::shared_ptr<FileTree>>;

struct PendingDelete {
    std::vector<DeleteItem> items;
    std::vector<NodeRef> refs;
    uint64_t bytes = 0;
    size_t lastCopies = 0;
    bool cloud = false, permanent = false;
};
struct DeleteReport {
    size_t removed = 0;
    uint64_t bytes = 0;
    bool permanent = false;
    std::vector<std::pair<std::wstring, S>> skipped;
};

class Session {
public:
    // `wake` is called from any thread when pump() has something to do.
    Session(bool demo, std::function<void()> wake);
    ~Session();
    void pump();  // runs finished work on the UI thread

    const bool demo;
    const bool elevated;
    Store store;
    Settings settings;

    std::vector<Volume> volumes;
    std::set<std::wstring> chosen;
    void refreshVolumes();

    // --- scanning ---------------------------------------------------------
    std::list<Disk> disks;
    void scan(const std::vector<std::wstring>& roots);
    void cancelScans();
    bool scanning() const;
    Disk* diskOf(uint32_t id);
    Disk* diskByRoot(std::wstring_view root);

    // Finished disks. NodeRef::tree is an index into these; `generation`
    // changes whenever the indices or the contents do.
    std::vector<Disk*> ready;
    uint32_t generation = 0;
    Forest forest() const;
    const FileTree& tree(const NodeRef& r) const { return *ready[r.tree]->tree; }
    std::wstring path(const NodeRef& r) const { return tree(r).path(r.node); }

    // --- results of the background analysis -----------------------------------
    bool analyzing = false;
    std::vector<Suggestion> suggestions;
    std::vector<char> selected;  // parallel to suggestions; always starts empty
    TypeSummary types;
    uint64_t groupBytes(Group g) const;
    uint64_t bytesUpTo(Risk worst) const;
    std::vector<const Suggestion*> selection() const;

    Filter filter;
    QueryResult files;
    bool querying = false;
    void runQuery();

    std::shared_ptr<DuplicateProgress> duplicateSearch;  // set while running
    bool duplicatesDone = false;
    void findDuplicates();
    void cancelDuplicates();

    // --- deleting -----------------------------------------------------------------
    std::optional<PendingDelete> pending;  // waiting for the user's confirmation
    std::optional<Suggestion> pendingBin;
    bool deleting = false;
    size_t deleteDone = 0, deleteTotal = 0;
    std::optional<DeleteReport> report;
    bool canDelete() const { return !scanning() && !analyzing && !querying && !duplicateSearch && !deleting && !ready.empty(); }
    void askDelete(const std::vector<const Suggestion*>& chosenSuggestions);
    void askDelete(const NodeRef& ref);
    void confirmDelete(HWND owner);
    void confirmBin(HWND owner);
    S whyProtected(const NodeRef& ref) const;

    // --- history ------------------------------------------------------------------------
    std::vector<Store::Item> snapshots;
    void loadHistory();
    std::optional<Snapshot> snapshot(const Store::Item& item) const;
    void clearHistory();

    // --- memory ------------------------------------------------------------------------
    MemoryStatus memory;
    std::vector<AppMemory> apps;
    bool freeing = false;
    std::optional<FreeResult> freed;
    std::optional<AppMemory> pendingClose;
    Text closeNote;
    void refreshMemory();
    void freeMemoryNow();
    void confirmClose();

    // --- drivers -----------------------------------------------------------------------
    std::vector<DriverInfo> drivers;
    bool driversLoaded = false, driversLoading = false;
    void loadDrivers();
    std::shared_ptr<UpdateSearch> updateSearch;        // set while running
    std::shared_ptr<const UpdateSearch> updateResult;  // set when finished
    void searchDriverUpdates();

private:
    void post(std::function<void()> f);
    void start(std::function<void()> work);
    void rebuild();
    void analyze();
    Trees trees() const;
    static Forest raw(const Trees& t);

    std::function<void()> wake_;
    std::mutex lock_;
    std::vector<std::function<void()>> done_;
    struct Job {
        std::thread thread;
        std::shared_ptr<std::atomic<bool>> finished;
    };
    std::list<Job> jobs_;
    std::shared_ptr<std::atomic<bool>> stopAnalysis_, stopQuery_;
    std::shared_ptr<const Environment> environment_;
    std::wstring sandbox_;  // development: deletions outside are refused
    uint32_t nextId_ = 1;
    std::map<std::wstring, Snapshot> demoSnapshots_;
    std::shared_ptr<MemorySampler> sampler_ = std::make_shared<MemorySampler>();
    bool sampling_ = false;
};

// Invented disks for screenshots and for trying the program safely.
namespace demo {
std::vector<Volume> volumes();
std::shared_ptr<FileTree> disk(const std::wstring& root, uint32_t now);
Environment environment(uint32_t now);
std::vector<Snapshot> history(uint32_t now);
MemoryStatus memory();
std::vector<AppMemory> apps();
std::vector<DriverInfo> drivers(uint32_t now);
std::vector<DriverUpdate> driverUpdates(uint32_t now);
}  // namespace demo

}  // namespace dilim
