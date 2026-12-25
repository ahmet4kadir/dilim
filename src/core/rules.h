// The cleanup rules. They only read the scanned tree and produce suggestions;
// nothing here can delete anything.
#pragma once
#include "protect.h"
#include "query.h"
#include "usage.h"

namespace dilim {

enum class Group : uint8_t { Temp, Cache, Downloads, Duplicates, Developer, Unused, Games, Windows, Bin, Ai, Count };
enum class Risk : uint8_t { Safe, Low, Medium, High };
enum class Action : uint8_t {
    Recycle,         // offer to move the items to the Recycle Bin
    SteamUninstall,  // argument = app id
    OpenApps,        // Windows "Installed apps" page
    EmptyBin,        // argument = drive root
    CopyCommand,     // argument = command line
    WindowsCleanup,  // argument = drive such as "C:"; opens the cleaner of Windows
};
constexpr int kGroupCount = static_cast<int>(Group::Count);
S groupName(Group g);
S riskName(Risk r);
S confidenceName(Confidence c);

struct Suggestion {
    Group group;
    Risk risk;
    Action action = Action::Recycle;
    std::wstring title;
    std::wstring location;
    std::vector<NodeRef> items;
    uint64_t bytes = 0;
    Text reason, note;
    UsageEstimate usage;
    std::wstring argument;
    NodeRef keep;  // duplicates: the copy that stays
};

struct InstalledApp {
    std::wstring name, path;
    std::wstring steamId;      // empty unless installed by Steam
    uint32_t lastPlayed = 0;   // Steam only
    bool microsoft = false;    // runtimes and tools without usage records
};
struct BinInfo {
    std::wstring root;
    uint64_t items = 0, bytes = 0;
};

// "This could go", said by an AI assistant through the MCP server.
struct Proposal {
    std::wstring path, reason;
    uint32_t time = 0;
};

struct RuleInput {
    Forest forest;
    const Protection* protection = nullptr;
    const UsageIndex* usage = nullptr;
    std::vector<InstalledApp> apps;
    std::vector<BinInfo> bins;
    uint32_t now = 0;
    uint32_t unusedDays = 180;
    const std::atomic<bool>* cancel = nullptr;
};

// Suggestions, largest first within each group.
std::vector<Suggestion> findSuggestions(const RuleInput& input);

// The proposals that still exist and may be deleted, as suggestions.
std::vector<Suggestion> fromProposals(const RuleInput& input, const std::vector<Proposal>& proposals);
// Stricter than Protection: installed programs are not deleted as files.
// S::Count means it may be proposed.
S whyNotProposable(const Protection& protection, const std::vector<InstalledApp>& apps, std::wstring_view path);

// Usage estimate for a single file of a scanned tree.
UsageEstimate fileUsage(const FileTree& tree, NodeId file, bool accessAlive, const UsageIndex* index, uint32_t now);

// Files that might be identical: same size, not links, not cloud-only, not in
// system or program folders.
std::vector<std::vector<NodeRef>> duplicateCandidates(const RuleInput& input, uint64_t minBytes);
// Turns a verified set of identical files into a suggestion. The oldest copy
// outside Downloads is the one that stays.
Suggestion duplicateSuggestion(const RuleInput& input, std::vector<NodeRef> identical);

// Resolves overlaps between chosen suggestions: an item inside another chosen
// folder is dropped, so it is neither counted nor deleted twice. Duplicates
// whose surviving copy would be deleted by another choice go to `lastCopies`
// instead of the plan.
struct Plan {
    std::vector<NodeRef> items, lastCopies;
    uint64_t bytes = 0;
};
Plan planItems(const Forest& forest, const std::vector<const Suggestion*>& chosen);

}  // namespace dilim
