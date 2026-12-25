// The window's content: navigation, pages and dialogs.
#pragma once
#include <unordered_set>

#include "session.h"
#include "ui.h"

namespace dilim {

enum class Page : uint8_t { Overview, Explore, Files, Types, Cleanup, History, Health, Memory, Startup, Drivers, Settings, Count };

struct MenuItem {
    std::wstring label;
    std::function<void()> action;
    bool usable = true, checked = false, separator = false;
};

// What the window provides. Null functions are allowed (off-screen capture).
struct Host {
    std::function<void(RectF anchor, std::vector<MenuItem>)> menu;
    std::function<void()> settingsChanged;
    std::function<void()> restartElevated;
    std::function<std::wstring()> pickFolder;
    std::function<std::wstring(const std::wstring& name)> saveFile;  // empty = cancelled
    std::function<void(const std::wstring& drive)> diskCleanup;
    std::function<void(const std::wstring&)> copy, reveal, open;
    HWND window = nullptr;
};

class App {
public:
    App(Gfx& g, Session& s, Host h);
    void frame(RectF area);  // draws everything and reacts to ui.in
    void applySettings();
    void setWindow(HWND window) { host.window = window; }
    void dropDeviceResources() { mapBitmap_.Reset(); }

    Ui ui;
    Page page = Page::Overview;
    std::optional<Group> group;  // selected group on the cleanup page
    void zoomTo(NodeRef r);
    void selectInTree(NodeRef r);
    // How often the page needs a new frame by itself: 0 = never.
    unsigned refreshInterval() const;
    void tick();  // called at that interval

private:
    // pages
    void overview(RectF r);
    void explore(RectF r);
    void files(RectF r);
    void types(RectF r);
    void cleanup(RectF r);
    void history(RectF r);
    void memory(RectF r);
    void drivers(RectF r);
    void health(RectF r);
    void startup(RectF r);
    void settings(RectF r);
    // dialogs
    void confirmDialog();
    void binDialog();
    void reportDialog();
    void busyDialog();
    void closeDialog();
    void moveDialog();
    void noticeDialog();
    RectF dialogFrame(float width, float height);

    // shared pieces
    void navigation(RectF r);
    float pageTitle(RectF r, S title);
    void empty(RectF r, std::wstring_view text);
    void legend(RectF r);
    void nodeMenu(NodeRef ref);
    void openMenu(RectF anchor, std::vector<MenuItem> items);
    struct Column {
        S title;
        float width;  // <= 1: share of the remaining space
        Align align = Align::Left;
    };
    // Virtualised table. draw(index, column, cell) is called for visible rows only.
    int table(Id id, RectF r, const std::vector<Column>& columns, size_t rows, ScrollState& scroll,
              const std::function<void(size_t, int, RectF)>& draw, const std::function<void(size_t)>& menu = {}, int selected = -1);
    Color categoryColor(Category c) const { return ui.theme->series[int(c)]; }
    static S categoryName(Category c);
    static S categoryName(int c) { return categoryName(Category(c)); }

    // explore
    struct Row {
        NodeRef ref;
        uint16_t depth;
    };
    struct TreeView {
        std::unordered_set<uint64_t> expanded;
        std::vector<Row> rows;
        bool dirty = true, reveal = false;
        NodeRef selected;
        ScrollState scroll;
    };
    uint64_t key(NodeRef r) const { return (uint64_t(session.ready[r.tree]->id) << 32) | r.node; }
    void addRows(TreeView& v, NodeRef ref, uint16_t depth);
    void treePane(RectF r, Id id, TreeView& v);
    bool browsing(const TreeView& v) const { return &v == &filesTree_; }  // the one that follows the filter
    uint64_t shownBytes(const TreeView& v, NodeRef r) const;
    uint32_t shownFiles(const TreeView& v, NodeRef r) const;
    void toggle(TreeView& v, NodeRef r);
    void treemapPane(RectF r);
    void drawTreemap(RectF r);
    TreeView tree_, filesTree_;
    std::optional<Filter> filesTreeFilter_;  // the filter filesTree_ was opened for
    uint32_t filesTreeQuery_ = 0;
    NodeRef zoom_;
    float split_ = 0.46f;
    std::vector<TreemapCell> cells_;
    ComPtr<ID2D1BitmapRenderTarget> mapBitmap_;
    struct MapKey {
        float w = 0, h = 0;
        uint32_t generation = 0;
        NodeRef zoom;
        const Theme* theme = nullptr;
        Language language = Language::English;
        bool operator==(const MapKey&) const = default;
    } mapKey_;

    ScrollState filesScroll_, typesScroll_, cleanupScroll_, historyScroll_, settingsScroll_, overviewScroll_, dialogScroll_, memoryScroll_, driversScroll_, healthScroll_, startupScroll_;
    bool microsoftDrivers_ = false;
    int copied_ = 0;  // which MCP setup was copied last
    Page shownPage_ = Page::Count;
    // history
    int historyDisk_ = 0, historyBase_ = 1;
    std::vector<Change> changes_;
    std::string changesKey_;
    bool changesModeDiffers_ = false;
    bool historyLoaded_ = false;

    Gfx& g;
    Session& session;
    Host host;
    uint32_t seenGeneration_ = 0;
};

}  // namespace dilim
