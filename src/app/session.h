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
#include "../platform/environment.h"
#include "../platform/duplicates.h"
#include "../platform/export.h"
#include "../platform/health.h"
#include "../platform/memory.h"
#include "../platform/mover.h"
#include "../platform/scanner.h"
#include "../platform/startup.h"
#include "../platform/store.h"

namespace dilim {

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
struct PendingMove {
    std::vector<NodeRef> refs;
    std::vector<MoveItem> items;
    uint64_t bytes = 0;
    std::wstring target;     // folder on another disk, empty = none available
    uint64_t free = 0;       // there
    bool folders = false, binTooSmall = false;
    bool permanent = false, leaveLink = true;
    bool fits() const { return bytes < free; }
    bool ready() const { return !target.empty() && fits() && (permanent || !binTooSmall); }
};
struct DeleteReport {
    size_t removed = 0;
    uint64_t bytes = 0;
    bool permanent = false, moved = false;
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
    // Proposals of an AI assistant; the window looks again when it is activated.
    void refreshProposals();
    void dismissProposal(const std::wstring& path);  // empty = all

    Filter filter;
    QueryResult files;
    bool querying = false;
    uint32_t queryNumber = 0;  // changes with every new result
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

    // --- moving to another disk -----------------------------------------------------
    std::optional<PendingMove> pendingMove;
    std::shared_ptr<MoveProgress> moving;  // set while running, together with `deleting`
    S whyNotMovable(const NodeRef& ref) const;
    std::vector<const Volume*> moveTargets(const std::vector<NodeRef>& refs) const;
    void askMove(std::vector<NodeRef> refs);
    void setMoveTarget(const std::wstring& folder);
    void confirmMove(HWND owner);

    // --- excluded folders and CSV files -----------------------------------------------
    void exclude(const std::wstring& path);
    void include(size_t index);
    void exportFiles(const std::wstring& file);  // everything the filter matches
    void exportFolders(const NodeRef& top, const std::wstring& file);
    std::optional<Text> notice;  // shown until the user closes it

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

    // --- disk health -----------------------------------------------------------------
    std::vector<DiskHealth> health;
    bool healthLoaded = false, healthLoading = false;
    void loadHealth();

    // --- startup programs ---------------------------------------------------------------
    std::vector<StartupEntry> startup;
    bool startupLoaded = false, startupLoading = false;
    void loadStartup();
    void toggleStartup(size_t index);
    uint64_t memoryOf(const StartupEntry& e) const;  // while it runs, else 0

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
    void replaceGroup(Group g, std::vector<Suggestion> with);
    void saveCsv(std::function<std::vector<NodeRef>(const Forest&)> pick, const std::wstring& file);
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
    uint64_t proposalsStamp_ = 0;
    std::vector<Proposal> demoProposals_;
    std::wstring sandbox_;  // development: deletions outside are refused
    uint32_t nextId_ = 1;
    std::map<std::wstring, Snapshot> demoSnapshots_;
    std::shared_ptr<MemorySampler> sampler_ = std::make_shared<MemorySampler>();
    bool sampling_ = false;
};

// Invented disks for screenshots and for trying the program safely.
namespace demo {
std::vector<Volume> volumes();
std::unique_ptr<FileTree> disk(const std::wstring& root, uint32_t now);
Environment environment(uint32_t now);
std::vector<Snapshot> history(uint32_t now);
MemoryStatus memory();
std::vector<AppMemory> apps();
std::vector<DriverInfo> drivers(uint32_t now);
std::vector<DiskHealth> health();
std::vector<Proposal> proposals();
std::vector<StartupEntry> startup();
std::vector<DriverUpdate> driverUpdates(uint32_t now);
}  // namespace demo

}  // namespace dilim
