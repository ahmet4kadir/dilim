// What an AI assistant can do through the MCP server. Every tool only reads,
// except one that writes a list of proposals for the user to look at. There
// is no tool that deletes, moves or opens a file, and this folder must not
// include deleter.h or mover.h.
#pragma once
#include <functional>
#include <list>
#include <memory>
#include <stdexcept>
#include <thread>

#include "../core/json.h"
#include "../platform/environment.h"
#include "../platform/health.h"
#include "../platform/scanner.h"
#include "../platform/store.h"

namespace dilim::mcp {

// Where the tools get their facts. Replaced by the demo and by tests.
struct Sources {
    std::function<std::vector<Volume>()> volumes;
    std::function<ScanResult(const std::wstring& root, ScanProgress&)> scan;
    std::function<std::shared_ptr<const Environment>(const Forest&)> environment;
    std::function<std::vector<DiskHealth>()> health;
    std::function<std::vector<Snapshot>(const std::wstring& root)> history;  // newest first
    // Returns how many proposals wait for the user, 0 = could not be saved.
    std::function<size_t(const std::vector<Proposal>&)> propose;
    uint32_t unusedDays = 180;
    unsigned waitMs = 20'000;  // how long one call waits for a scan
};
Sources realSources(std::shared_ptr<const Store> store);

struct Tool {
    const char *name, *title, *description;
    Json schema;
    bool readOnly;
};

// Something the caller can put right; the text says how.
struct ToolError : std::runtime_error {
    using runtime_error::runtime_error;
};

class Toolbox {
public:
    explicit Toolbox(Sources s);
    ~Toolbox();
    const std::vector<Tool>& tools() const { return tools_; }
    Json call(std::string_view name, const Json& arguments);  // throws ToolError
    void release();  // forgets the scans, to give their memory back

private:
    struct Disk {
        std::wstring root;
        ScanProgress progress;
        ScanResult result;
        std::atomic<bool> done = false;
        std::thread thread;
    };
    Json listDisks();
    Json scanDisk(const Json& a);
    Json listFolder(const Json& a);
    Json findFiles(const Json& a);
    Json fileTypes(const Json& a);
    Json suggestions(const Json& a);
    Json growth(const Json& a);
    Json health();
    Json propose(const Json& a);

    Json describe(const Disk& d) const;
    std::vector<Disk*> ready();
    Forest forest();
    NodeRef locate(const std::wstring& path);  // throws when not scanned or not there
    const Environment& environment();

    Sources s_;
    std::vector<Tool> tools_;
    std::list<Disk> disks_;
    std::shared_ptr<const Environment> environment_;  // for the current set of scans
    std::vector<Suggestion> found_;
    size_t analyzed_ = 0;  // number of scans that found_ is about
};

}  // namespace dilim::mcp
