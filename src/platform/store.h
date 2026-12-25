// Settings and scan history in %LOCALAPPDATA%\Dilim.
#pragma once
#include "../core/history.h"
#include "../core/rules.h"
#include "../core/strings.h"

namespace dilim {

struct Settings {
    Language language = Language::English;
    int theme = 0;  // 0 = Windows, 1 = light, 2 = dark
    bool gentle = true;
    uint32_t unusedDays = 180;
    bool filesAsList = false;  // Files page: one flat list instead of folders
    int width = 1240, height = 800;
    std::vector<std::wstring> excluded;  // folders that are never suggested
};

class Store {
public:
    explicit Store(std::wstring folder);  // created on first write
    Settings loadSettings() const;
    void saveSettings(const Settings& s) const;

    void saveSnapshot(const Snapshot& s) const;  // keeps the newest 40 per disk
    struct Item {
        std::wstring file;
        Snapshot header;  // without folders
        uint64_t bytes;
    };
    std::vector<Item> snapshots() const;  // newest first
    std::optional<Snapshot> load(const Item& item) const;
    void clearHistory() const;

    // What an AI assistant proposed. Written by the MCP server and by the
    // window, which may run at the same time.
    static constexpr size_t kMaxProposals = 500;
    std::vector<Proposal> proposals() const;  // newest first
    size_t addProposals(const std::vector<Proposal>& more) const;  // returns how many are on the list, 0 = not saved
    void dropProposal(const std::wstring& path) const;             // empty = all
    uint64_t proposalsStamp() const;                               // changes with the file

private:
    bool saveProposals(const std::vector<Proposal>& list) const;
    std::wstring folder_, history_, proposals_;
};

}  // namespace dilim
