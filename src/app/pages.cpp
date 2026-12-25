// Overview, files, file types, cleanup, history and settings.
#include <algorithm>
#include <cmath>

#include "../core/json.h"
#include "../core/text.h"
#include "app.h"

namespace dilim {

namespace {
wchar_t groupIcon(Group gr) {
    constexpr wchar_t n[] = {icon::Clock, icon::Stack, icon::Download, icon::Copy, icon::Code, icon::Large, icon::Game, icon::Update, icon::Bin, icon::Robot};
    return n[int(gr)];
}
Color riskColor(const Theme& t, Risk r) {
    const Color n[] = {t.good, t.series[1], t.warning, t.critical};
    return n[int(r)];
}
}  // namespace

// --- overview ---------------------------------------------------------------------

void App::overview(RectF r) {
    float y = pageTitle(r, S::NavOverview);
    const auto& chosen = session.chosen;
    float bx = r.x + r.w;
    if (session.scanning()) {
        const float w = ui.buttonWidth(tr(S::Cancel), true);
        if (ui.button(idOf("cancel"), {bx - w, 18, w, 34}, tr(S::Cancel), ButtonKind::Normal, icon::Close)) session.cancelScans();
    } else {
        const float w = ui.buttonWidth(tr(S::ScanSelected), true);
        if (ui.button(idOf("scan"), {bx - w, 18, w, 34}, tr(S::ScanSelected), ButtonKind::Primary, icon::Search, !chosen.empty())) session.scan({chosen.begin(), chosen.end()});
        const float f = ui.buttonWidth(tr(S::ScanFolder), true);
        if (!session.demo && ui.button(idOf("folder"), {bx - w - f - 10, 18, f, 34}, tr(S::ScanFolder), ButtonKind::Normal, icon::Folder))
            ui.defer([this] {
                const std::wstring p = host.pickFolder ? host.pickFolder() : std::wstring();
                if (!p.empty()) session.scan({p});
            });
    }

    // One card per volume, plus one per scanned folder.
    struct Card {
        const Volume* volume;
        std::wstring root;
    };
    std::vector<Card> cards;
    for (const auto& v : session.volumes) cards.push_back({&v, v.root});
    for (const auto& d : session.disks)
        if (d.root.size() > 3) cards.push_back({&d.volume, d.root});

    const RectF body{r.x, y, r.w + 14, r.h - y};
    const int perRow = std::max(1, std::min(int(cards.size()), int(r.w / 330)));
    const float cardW = (r.w - 16 * float(perRow - 1)) / float(perRow), cardH = 150;
    const float cardRows = std::ceil(float(cards.size()) / float(perRow));
    const float content = 34 + cardRows * (cardH + 16) + 512;
    const float offset = ui.beginScroll(idOf("overview"), body, content, overviewScroll_);
    y = body.y - offset;
    y += g.paragraph(tr(S::OverviewHint), r.x, y, r.w, Font::Body, ui.theme->dim) + 14;

    for (size_t i = 0; i < cards.size(); ++i) {
        const auto& v = *cards[i].volume;
        const RectF c{r.x + float(i % size_t(perRow)) * (cardW + 16), y + float(i / size_t(perRow)) * (cardH + 16), cardW, cardH};
        ui.card(c);
        const bool folder = cards[i].root.size() > 3;
        const Disk* d = session.diskByRoot(cards[i].root);
        const bool on = chosen.contains(cards[i].root);
        if (!folder) {
            if (ui.checkbox(idOf("disk", i), {c.x + 14, c.y + 16, 24, 24}, on, !session.scanning())) {
                if (on) session.chosen.erase(cards[i].root);
                else session.chosen.insert(cards[i].root);
            }
        } else {
            g.icon(icon::Folder, {c.x + 16, c.y + 16, 20, 24}, ui.theme->accent);
        }
        const std::wstring name = folder ? cards[i].root : v.root.substr(0, 2) + (v.label.empty() ? L"" : L"  " + v.label);
        g.path(name, {c.x + 48, c.y + 12, c.w - 150, 32}, Font::Title, ui.theme->text);
        const double used = v.total ? double(v.used()) / double(v.total) : 0;
        g.text(trf(S::UsedPercent, {formatPercent(used)}), {c.x + c.w - 118, c.y + 12, 102, 32}, Font::Body, ui.theme->dim, Align::Right);
        ui.bar({c.x + 18, c.y + 58, c.w - 36, 10}, used, used > 0.9 ? ui.theme->serious : ui.theme->accent);
        g.text(trf(S::FreeOf, {formatSize(v.free), formatSize(v.total)}), {c.x + 18, c.y + 74, c.w - 36, 22}, Font::Body, ui.theme->text);
        std::wstring status = tr(S::NotScanned);
        if (d && d->scanning()) {
            const uint64_t bytes = d->progress->bytes;
            const double f = folder || !v.used() ? 0 : double(bytes) / double(v.used());
            status = f >= 0.995 ? tr(S::Finishing) : trf(S::Scanning, {formatCount(d->progress->files), formatSize(bytes)});
            if (!folder) ui.bar({c.x + 18, c.y + 128, c.w - 36, 4}, f, ui.theme->good);
        } else if (d && d->tree) {
            wchar_t secs[16];
            swprintf_s(secs, d->seconds < 10 ? L"%.1f" : L"%.0f", d->seconds);
            if (language() == Language::Turkish)
                for (auto* p = secs; *p; ++p)
                    if (*p == L'.') *p = L',';
            status = trf(S::ScannedAt, {formatCount(d->tree->fileCount(0)), formatDateTime(d->finishedAt), secs, tr(d->mode == ScanMode::Mft ? S::ModeMft : S::ModeFolders)});
        }
        g.text(status, {c.x + 18, c.y + 98, c.w - 36, 22}, Font::Small, ui.theme->dim);
    }
    y += cardRows * (cardH + 16);

    uint32_t denied = 0;
    for (const auto* d : session.ready) denied += d->tree->deniedCount();
    if (!session.elevated && !session.demo) {
        const RectF c{r.x, y, r.w, 64};
        ui.card(c);
        g.icon(icon::Shield, {c.x + 16, c.y, 22, c.h}, ui.theme->accent);
        const float w = ui.buttonWidth(tr(S::RestartAdmin));
        g.paragraph(denied ? trf(S::DeniedFolders, {formatCount(denied)}) + L" " + tr(S::AdminHint) : tr(S::AdminHint), c.x + 52, c.y + 13, c.w - w - 84, Font::Body, ui.theme->text);
        if (ui.button(idOf("admin"), {c.x + c.w - w - 16, c.y + 15, w, 34}, tr(S::RestartAdmin), ButtonKind::Normal, 0, !session.scanning() && host.restartElevated)) ui.defer(host.restartElevated);
        y += c.h + 16;
    }

    if (!session.ready.empty()) {
        const float half = (r.w - 16) * 0.55f;
        const RectF left{r.x, y, half, 398}, right{r.x + half + 16, y, r.w - half - 16, 398};
        ui.card(left);
        ui.card(right);
        // What fills the disks: one stacked bar and its table.
        g.text(tr(S::WhatFills), {left.x + 18, left.y + 12, left.w - 36, 28}, Font::Strong, ui.theme->text);
        uint64_t total = 0;
        for (const uint64_t b : session.types.bytes) total += b;
        const RectF bar{left.x + 18, left.y + 50, left.w - 36, 18};
        float x = bar.x;
        int order[kCategoryCount];
        for (int i = 0; i < kCategoryCount; ++i) order[i] = (i + 1) % kCategoryCount;
        float ly = left.y + 82;
        for (const int c : order) {
            const uint64_t b = session.types.bytes[c];
            if (!total) break;
            const float w = float(double(b) / double(total)) * bar.w;
            if (w >= 1) g.fill({x, bar.y, std::max(1.f, w - 2), bar.h}, categoryColor(Category(c)), 2);
            x += w;
            const RectF row{left.x + 12, ly, left.w - 24, 26};
            if (ui.hover(row)) g.fill(row, ui.theme->hover, 4);
            g.fill({row.x + 8, row.y + 8, 10, 10}, categoryColor(Category(c)), 2);
            g.text(tr(categoryName(c)), {row.x + 28, row.y, row.w * 0.5f, 26}, Font::Body, ui.theme->text);
            g.text(formatPercent(double(b) / double(total)), {row.x + row.w - 170, row.y, 66, 26}, Font::Small, ui.theme->dim, Align::Right);
            g.text(formatSize(b), {row.x + row.w - 100, row.y, 92, 26}, Font::Body, ui.theme->text, Align::Right);
            if (ui.clickable(idOf("fill", uint64_t(c)), row, false)) {
                session.filter = {};
                session.filter.category = c;
                session.runQuery();
                page = Page::Files;
            }
            ly += 27;
        }
        // What could be freed.
        g.text(tr(S::CouldFree), {right.x + 18, right.y + 12, right.w - 36, 28}, Font::Strong, ui.theme->text);
        if (session.analyzing) {
            g.paragraph(tr(S::Analyzing), right.x + 18, right.y + 50, right.w - 36, Font::Body, ui.theme->dim);
        } else {
            // The big number promises only what is easy to replace. Personal
            // files are listed, but not advertised as free space.
            const uint64_t easy = session.bytesUpTo(Risk::Low), all = session.bytesUpTo(Risk::High);
            g.text(formatSize(easy), {right.x + 18, right.y + 40, right.w - 36, 44}, Font::Hero, ui.theme->text);
            g.text(tr(S::CouldFreeEasy), {right.x + 18, right.y + 84, right.w - 36, 20}, Font::Small, ui.theme->dim);
            if (all > easy) g.text(trf(S::CouldFreeRest, {formatSize(all - easy)}), {right.x + 18, right.y + 102, right.w - 36, 20}, Font::Small, ui.theme->dim);
            float gy = right.y + 130;
            for (int i = 0; i < kGroupCount; ++i) {
                const uint64_t b = session.groupBytes(Group(i));
                if (!b) continue;
                const RectF row{right.x + 12, gy, right.w - 24, 26};
                if (ui.hover(row)) g.fill(row, ui.theme->hover, 4);
                g.icon(groupIcon(Group(i)), {row.x + 6, row.y, 18, 26}, ui.theme->dim);
                g.text(tr(groupName(Group(i))), {row.x + 32, row.y, row.w - 130, 26}, Font::Body, ui.theme->text);
                g.text(formatSize(b), {row.x + row.w - 100, row.y, 92, 26}, Font::Body, ui.theme->text, Align::Right);
                if (ui.clickable(idOf("group", uint64_t(i)), row, false)) group = Group(i), page = Page::Cleanup;
                gy += 26;
            }
            const float w = ui.buttonWidth(tr(S::SeeSuggestions));
            if (ui.button(idOf("see"), {right.x + right.w - w - 14, right.y + 10, w, 32}, tr(S::SeeSuggestions))) group.reset(), page = Page::Cleanup;
        }
    }
    ui.endScroll();
}

// --- files --------------------------------------------------------------------------

void App::files(RectF r) {
    float y = pageTitle(r, S::NavFiles);
    if (session.ready.empty()) return empty(r, tr(S::ScanFirst));
    Filter& f = session.filter;
    bool changed = false;

    const float boxes = 150, gap = 8;
    const RectF search{r.x, y, r.w - 4 * (boxes + gap), 34};
    changed |= ui.textField(idOf("search"), search, f.text, tr(S::SearchHint));
    float x = search.x + search.w + gap;
    const auto choose = [&](Id id, std::wstring label, std::vector<MenuItem> items) {
        const RectF b{x, y, boxes, 34};
        if (ui.dropdown(id, b, label)) openMenu({b.x, b.y + b.h, b.w, 0}, std::move(items));
        x += boxes + gap;
    };
    const auto set = [this](auto change) {
        return [this, change] {
            change(session.filter);
            session.runQuery();
        };
    };
    {
        std::vector<MenuItem> m{{tr(S::AllDisks), set([](Filter& q) { q.tree = -1; }), true, f.tree < 0}};
        for (int i = 0; i < int(session.ready.size()); ++i) m.push_back({session.ready[size_t(i)]->root, set([i](Filter& q) { q.tree = i; }), true, f.tree == i});
        choose(idOf("fdisk"), f.tree < 0 ? tr(S::AllDisks) : session.ready[size_t(f.tree)]->root, std::move(m));
    }
    {
        std::vector<MenuItem> m{{tr(S::AnyType), set([](Filter& q) { q.category = -1, q.extension.clear(); }), true, f.category < 0 && f.extension.empty()}};
        for (int i = 1; i <= kCategoryCount; ++i) {
            const int c = i % kCategoryCount;
            m.push_back({tr(categoryName(c)), set([c](Filter& q) { q.category = c, q.extension.clear(); }), true, f.category == c});
        }
        choose(idOf("ftype"), !f.extension.empty() ? L"." + toWide(f.extension) : f.category < 0 ? tr(S::AnyType) : tr(categoryName(f.category)), std::move(m));
    }
    {
        std::vector<MenuItem> m{{tr(S::AnySize), set([](Filter& q) { q.minBytes = 0; }), true, f.minBytes == 0}};
        for (const uint64_t b : {10ull << 20, 100ull << 20, 1ull << 30, 10ull << 30}) m.push_back({L"> " + formatSize(b), set([b](Filter& q) { q.minBytes = b; }), true, f.minBytes == b});
        choose(idOf("fsize"), f.minBytes ? L"> " + formatSize(f.minBytes) : tr(S::AnySize), std::move(m));
    }
    {
        const uint32_t now = unixNow();
        const std::pair<S, uint32_t> ages[] = {{S::Months6, 182}, {S::Year1, 365}, {S::Years2, 730}};
        std::vector<MenuItem> m{{tr(S::AnyAge), set([](Filter& q) { q.modifiedBefore = 0; }), true, f.modifiedBefore == 0}};
        std::wstring label = tr(S::AnyAge);
        for (const auto& [name, d] : ages) {
            const uint32_t before = now / kDay * kDay - d * kDay;
            const bool on = f.modifiedBefore == before;
            if (on) label = trf(S::OlderThan, {tr(name)});
            m.push_back({trf(S::OlderThan, {tr(name)}), set([before](Filter& q) { q.modifiedBefore = before; }), true, on});
        }
        choose(idOf("fage"), label, std::move(m));
    }
    if (changed) session.runQuery();
    y += 46;

    const auto& q = session.files;
    std::wstring summary = trf(S::MatchSummary, {formatCount(q.count), formatSize(q.bytes)});
    if (session.settings.filesAsList && q.count > q.top.size()) summary += L"  \x00B7  " + trf(S::ShowingTop, {formatCount(q.top.size())});
    g.text(session.querying ? L"\x2026" : summary, {r.x, y - 4, r.w - 280, 22}, Font::Small, ui.theme->dim);
    if (host.saveFile) {
        const float w = ui.buttonWidth(tr(S::ExportCsv), true);
        if (ui.button(idOf("csv"), {r.x + r.w - w, 18, w, 34}, tr(S::ExportCsv), ButtonKind::Normal, icon::Save, !session.querying && q.count && !session.demo))
            ui.defer([this] { session.exportFiles(host.saveFile(L"files.csv")); });
    }
    {
        bool& flat = session.settings.filesAsList;
        const float lw = g.measure(tr(S::FilesAsList), Font::Strong) + 28, fw = g.measure(tr(S::FilesAsFolders), Font::Strong) + 28;
        int picked = -1;
        if (ui.radio(idOf("asfolders"), {r.x + r.w - lw - fw - 6, y - 8, fw, 30}, tr(S::FilesAsFolders), !flat)) picked = 0;
        if (ui.radio(idOf("aslist"), {r.x + r.w - lw, y - 8, lw, 30}, tr(S::FilesAsList), flat)) picked = 1;
        if (picked >= 0) {
            flat = picked == 1;
            if (host.settingsChanged) ui.defer(host.settingsChanged);
        }
    }
    y += 30;
    const RectF c{r.x, y, r.w, r.h - y - 20};
    if (!session.settings.filesAsList && !q.top.empty()) {
        auto& v = filesTree_;
        if (filesTreeFilter_ != q.filter || v.expanded.empty()) {
            // A new search: open the disks, and with few results the way to each one.
            filesTreeFilter_ = q.filter;
            v.expanded.clear();
            v.scroll = {};
            v.selected = {};
            for (uint16_t i = 0; i < session.ready.size(); ++i) v.expanded.insert(key({i, 0}));
            if (q.filter.narrows() && q.count <= 200)
                for (const auto& f2 : q.top)
                    for (NodeId p = session.tree(f2).node(f2.node).parent; p != kNoNode; p = session.tree(f2).node(p).parent) v.expanded.insert(key({f2.tree, p}));
            v.dirty = true;
        }
        if (filesTreeQuery_ != session.queryNumber) filesTreeQuery_ = session.queryNumber, v.dirty = true;
        return treePane(c, idOf("filestree"), v);
    }
    ui.card(c);
    if (!session.querying && q.top.empty()) return empty(c, tr(S::NoMatches));
    table(
        idOf("files"), inset(c, 2, 2), {{S::ColName, 0.45f}, {S::ColFolder, 0.55f}, {S::ColType, 150}, {S::ColModified, 100, Align::Right}, {S::ColAccessed, 100, Align::Right}, {S::ColSize, 96, Align::Right}},
        q.top.size(), filesScroll_,
        [&](size_t i, int column, RectF cell) {
            const NodeRef ref = q.top[i];
            const auto& t = session.tree(ref);
            const Node& n = t.node(ref.node);
            switch (column) {
            case 0:
                g.icon((n.flags & kCloud) ? icon::Cloud : icon::File, {cell.x, cell.y, 18, cell.h}, categoryColor(n.category));
                g.text(t.name(ref.node), {cell.x + 26, cell.y, cell.w - 26, cell.h}, Font::Body, ui.theme->text);
                break;
            case 1: g.path(t.path(n.parent), cell, Font::Small, ui.theme->dim); break;
            case 2: g.text(tr(categoryName(n.category)), cell, Font::Small, ui.theme->dim); break;
            case 3: g.text(formatDate(n.mtime), cell, Font::Small, ui.theme->dim, Align::Right); break;
            case 4: g.text(formatDate(t.atime(ref.node)), cell, Font::Small, ui.theme->dim, Align::Right); break;
            case 5: g.text(formatSize(n.alloc), cell, Font::Body, ui.theme->text, Align::Right); break;
            }
        },
        [&](size_t i) { nodeMenu(q.top[i]); });
}

// --- types ----------------------------------------------------------------------------

void App::types(RectF r) {
    const float y = pageTitle(r, S::NavTypes);
    if (session.ready.empty()) return empty(r, tr(S::ScanFirst));
    const auto& s = session.types;
    uint64_t total = 0, biggest = 1;
    for (const uint64_t b : s.bytes) total += b, biggest = std::max(biggest, b);
    const float half = std::round(r.w * 0.48f);
    const RectF left{r.x, y, half, r.h - y - 20}, right{r.x + half + 16, y, r.w - half - 16, r.h - y - 20};
    ui.card(left);
    ui.card(right);
    const auto show = [&](Filter f) {
        session.filter = std::move(f);
        session.runQuery();
        page = Page::Files;
    };
    g.text(tr(S::ByCategory), {left.x + 18, left.y + 10, left.w - 36, 28}, Font::Strong, ui.theme->text);
    float ry = left.y + 46;
    for (int i = 1; i <= kCategoryCount && total; ++i) {
        const int c = i % kCategoryCount;
        const RectF row{left.x + 10, ry, left.w - 20, 46};
        if (row.y + row.h > left.y + left.h) break;
        if (ui.hover(row)) g.fill(row, ui.theme->hover, 5);
        g.text(tr(categoryName(c)), {row.x + 8, row.y + 3, row.w * 0.5f, 22}, Font::Body, ui.theme->text);
        g.text(formatPercent(double(s.bytes[c]) / double(total)) + L"   " + formatSize(s.bytes[c]), {row.x + row.w * 0.5f, row.y + 3, row.w * 0.5f - 8, 22}, Font::Body, ui.theme->text, Align::Right);
        g.fill({row.x + 8, row.y + 28, std::max(2.f, float(double(s.bytes[c]) / double(biggest)) * (row.w - 16)), 10}, categoryColor(Category(c)), 3);
        if (ui.clickable(idOf("cat", uint64_t(c)), row, false)) {
            Filter f;
            f.category = c;
            show(f);
        }
        ry += 48;
    }
    g.text(tr(S::ByExtension), {right.x + 18, right.y + 10, right.w - 36, 28}, Font::Strong, ui.theme->text);
    const int clicked = table(
        idOf("types"), {right.x + 6, right.y + 40, right.w - 12, right.h - 44}, {{S::ColType, 1}, {S::ColFiles, 90, Align::Right}, {S::ColShare, 80, Align::Right}, {S::ColSize, 100, Align::Right}}, s.extensions.size(), typesScroll_,
        [&](size_t i, int column, RectF cell) {
            const auto& e = s.extensions[i];
            switch (column) {
            case 0:
                g.fill({cell.x, cell.y + 10, 10, 10}, categoryColor(e.category), 2);
                g.text(e.extension.empty() ? std::wstring(tr(S::NoExtension)) : L"." + toWide(e.extension), {cell.x + 20, cell.y, cell.w - 20, cell.h}, Font::Body, ui.theme->text);
                break;
            case 1: g.text(formatCount(e.count), cell, Font::Small, ui.theme->dim, Align::Right); break;
            case 2: g.text(formatPercent(total ? double(e.bytes) / double(total) : 0), cell, Font::Small, ui.theme->dim, Align::Right); break;
            case 3: g.text(formatSize(e.bytes), cell, Font::Body, ui.theme->text, Align::Right); break;
            }
        });
    if (clicked >= 0 && !s.extensions[size_t(clicked)].extension.empty()) {
        Filter f;
        f.extension = s.extensions[size_t(clicked)].extension;
        show(f);
    }
}

// --- cleanup ----------------------------------------------------------------------------

void App::cleanup(RectF r) {
    const float y = pageTitle(r, S::NavCleanup);
    if (session.ready.empty()) return empty(r, tr(S::ScanFirst));
    if (session.analyzing) return empty(r, tr(S::Analyzing));
    auto& all = session.suggestions;
    if (!group) {
        group = Group::Temp;
        for (int i = 0; i < kGroupCount; ++i)
            if (session.groupBytes(Group(i))) {
                group = Group(i);
                break;
            }
    }

    // Groups on the left.
    const float side = 252;
    for (int i = 0; i < kGroupCount; ++i) {
        const Group gr = Group(i);  // the last one only appears when an assistant said something
        if (gr == Group::Ai && !session.groupBytes(gr) && group != gr) continue;
        const RectF b{r.x, y + float(i) * 47, side, 44};
        const bool on = group == gr;
        if (on) g.fill(b, ui.theme->surface, 6), g.stroke(b, ui.theme->border, 6);
        else if (ui.hover(b)) g.fill(b, ui.theme->hover, 6);
        g.icon(groupIcon(gr), {b.x + 10, b.y, 20, b.h}, on ? ui.theme->accent : ui.theme->dim);
        const uint64_t bytes = session.groupBytes(gr);
        size_t picked = 0;
        for (size_t k = 0; k < all.size(); ++k) picked += all[k].group == gr && session.selected[k];
        g.text(tr(groupName(gr)), {b.x + 40, b.y + 4, b.w - 60, 21}, on ? Font::Strong : Font::Body, ui.theme->text);
        g.text(gr == Group::Duplicates && !session.duplicatesDone ? L"\x2014" : formatSize(bytes), {b.x + 40, b.y + 23, b.w - 60, 18}, Font::Small, ui.theme->dim);
        if (picked) {
            g.circle(b.x + b.w - 20, b.y + b.h / 2, 10, ui.theme->accent);
            g.text(formatCount(picked), {b.x + b.w - 32, b.y, 24, b.h}, Font::Small, ui.theme->onAccent, Align::Center);
        }
        if (ui.clickable(idOf("cg", uint64_t(i)), b)) group = gr, cleanupScroll_ = {};
    }

    const RectF main{r.x + side + 16, y, r.w - side - 16, r.h - y - 82};
    std::vector<size_t> list;
    for (size_t i = 0; i < all.size(); ++i)
        if (all[i].group == *group) list.push_back(i);

    RectF body = main;
    // A card above the list: what this group is, with one button.
    const auto intro = [&](const std::wstring& text, Id id, std::wstring_view label, ButtonKind kind) {
        const float w = ui.buttonWidth(label), textW = main.w - w - 60;
        const float h = std::max(62.f, g.paragraph(text, 0, 0, textW, Font::Body, ui.theme->text, false) + 26);
        const RectF c{main.x, main.y, main.w, h};
        ui.card(c);
        g.paragraph(text, c.x + 18, c.y + 13, textW, Font::Body, ui.theme->text);
        body = {main.x, main.y + h + 12, main.w, main.h - h - 12};
        return ui.button(id, {c.x + c.w - w - 14, c.y + 14, w, 34}, label, kind);
    };
    if (*group == Group::Duplicates) {
        const bool running = session.duplicateSearch != nullptr;
        if (intro(running ? trf(S::DuplicatesProgress, {formatSize(session.duplicateSearch->bytesRead)}) : std::wstring(tr(S::DuplicatesHint)), idOf("dup"), tr(running ? S::Cancel : S::FindDuplicates), running ? ButtonKind::Normal : ButtonKind::Primary))
            running ? session.cancelDuplicates() : session.findDuplicates();
    }
    if (*group == Group::Ai && !list.empty() && intro(std::wstring(tr(S::AiHint)), idOf("aiclear"), tr(S::AiClear), ButtonKind::Normal)) ui.defer([this] { session.dismissProposal({}); });

    constexpr float kRow = 108;
    if (list.empty()) {
        if (*group != Group::Duplicates || session.duplicatesDone) empty(body, tr(S::NoSuggestions));
    } else {
        const float offset = ui.beginScroll(idOf("clean"), body, float(list.size()) * kRow, cleanupScroll_);
        for (size_t k = size_t(offset / kRow); k < list.size() && float(k) * kRow - offset < body.h; ++k) {
            const size_t i = list[k];
            const Suggestion& s = all[i];
            const RectF c{body.x, body.y + float(k) * kRow - offset, body.w - 14, kRow - 8};
            const bool on = session.selected[i];
            g.fill(c, ui.theme->surface, 8);
            g.stroke(c, on ? ui.theme->accent : ui.theme->border, 8, on ? 1.5f : 1.f);
            const bool pickable = s.action == Action::Recycle;
            if (pickable) {
                if (ui.checkbox(idOf("pick", i), {c.x + 8, c.y + 8, 32, 32}, on)) session.selected[i] = !on;
            } else {
                g.icon(groupIcon(s.group), {c.x + 14, c.y + 10, 20, 28}, ui.theme->dim);
            }
            float buttons = 0;
            if (!pickable) {
                const S label = s.action == Action::SteamUninstall ? S::ActionUninstallSteam : s.action == Action::OpenApps ? S::ActionOpenApps : s.action == Action::EmptyBin ? S::ActionEmptyBin : s.action == Action::WindowsCleanup ? S::ActionWindowsCleanup : S::ActionCopyCommand;
                const float w = ui.buttonWidth(tr(label));
                buttons = w + 10;
                if (ui.button(idOf("act", i), {c.x + c.w - w - 14, c.y + 56, w, 32}, tr(label), ButtonKind::Normal, 0, s.action != Action::EmptyBin || session.canDelete())) {
                    if (s.action == Action::SteamUninstall && host.open) ui.defer([this, id = s.argument] { host.open(L"steam://uninstall/" + id); });
                    if (s.action == Action::OpenApps && host.open) ui.defer([this] { host.open(L"ms-settings:appsfeatures"); });
                    if (s.action == Action::CopyCommand && host.copy) host.copy(s.argument);
                    if (s.action == Action::EmptyBin) session.pendingBin = s;
                    if (s.action == Action::WindowsCleanup && host.diskCleanup) ui.defer([this, drive = s.argument] { host.diskCleanup(drive); });
                }
                // Steam moves its games itself, from the game's properties.
                if (s.action == Action::SteamUninstall) {
                    const float mw = ui.buttonWidth(tr(S::MoveInSteam));
                    if (ui.button(idOf("steammove", i), {c.x + c.w - w - mw - 22, c.y + 56, mw, 32}, tr(S::MoveInSteam)) && host.open)
                        ui.defer([this, id = s.argument] { host.open(L"steam://gameproperties/" + id); });
                    buttons += mw + 8;
                }
            }
            g.text(formatSize(s.bytes), {c.x + c.w - 134, c.y + 8, 120, 30}, Font::Title, ui.theme->text, Align::Right);
            // The title gives way, so that its badges never reach the size.
            const bool rated = s.usage.evidence != S::Count && s.group != Group::Temp;
            const float badges = g.measure(tr(riskName(s.risk)), Font::Small) + 28 + (rated ? g.measure(tr(confidenceName(s.usage.confidence)), Font::Small) + 34 : 0);
            const float room = c.w - 46 - 24 - badges - g.measure(formatSize(s.bytes), Font::Title) - 16;
            const float titleW = std::min(std::max(room, 40.f), g.measure(s.title, Font::Strong) + 1);
            g.text(s.title, {c.x + 46, c.y + 9, titleW, 24}, Font::Strong, ui.theme->text);
            float cx = c.x + 46 + titleW + 12;
            ui.chip(cx, c.y + 10, tr(riskName(s.risk)), riskColor(*ui.theme, s.risk));
            if (rated) {
                const RectF chip{cx, c.y + 10, g.measure(tr(confidenceName(s.usage.confidence)), Font::Small) + 28, 22};
                constexpr float fill[] = {0.35f, 0.65f, 1.f};
                ui.chip(cx, c.y + 10, tr(confidenceName(s.usage.confidence)), ui.theme->dim.with(fill[int(s.usage.confidence)]));
                if (ui.hover(chip)) ui.tooltip((s.usage.lastUsed ? trf(S::LastUsed, {formatDate(s.usage.lastUsed)}) : std::wstring(tr(S::LastUsedUnknown))) + L"\n" + trf(S::BasedOn, {tr(s.usage.evidence)}));
            }
            const float textW = c.w - 62 - buttons;
            const RectF reason{c.x + 46, c.y + 34, c.w - 62, 20};
            auto why = s.reason;
            if (why.id == S::ReasonDuplicate) {
                why.args[1] = elidePath(s.reason.args[1], [&](std::wstring_view p) {
                    return g.measure(trf(why.id, {why.args[0], std::wstring(p)}), Font::Body) <= reason.w;
                });
            }
            g.text(why.str(), reason, Font::Body, ui.theme->text);
            if (ui.hover(reason) && g.measure(s.reason.str(), Font::Body) > reason.w) ui.tooltip(s.reason.str());
            const RectF where{c.x + 46, c.y + 54, textW, 20};
            if (s.items.size() > 1 && s.group != Group::Temp) g.text(s.location + L"   (" + trf(S::SeveralPlaces, {formatCount(s.items.size())}) + L")", where, Font::Small, ui.theme->dim);
            else g.path(s.location, where, Font::Small, ui.theme->dim);
            if (ui.hover(where) && ui.in.rightClick == false && s.items.size() > 1) {
                std::wstring tip;
                for (size_t n = 0; n < std::min<size_t>(s.items.size(), 10); ++n) tip += (n ? L"\n" : L"") + session.path(s.items[n]);
                if (s.items.size() > 10) tip += L"\n" + trf(S::AndMore, {formatCount(s.items.size() - 10)});
                ui.tooltip(tip);
            }
            if (s.note) {
                const bool cloud = s.note.id == S::NoteCloud;
                g.icon(cloud ? icon::Cloud : icon::Info, {c.x + 44, c.y + 74, 18, 20}, cloud ? ui.theme->warning : ui.theme->dim);
                g.text(s.note.str(), {c.x + 68, c.y + 74, textW - 22, 20}, Font::Small, ui.theme->text);
            } else if (s.usage.lastUsed && s.group != Group::Temp) {
                g.text(trf(S::LastUsed, {formatDate(s.usage.lastUsed)}) + L"  \x00B7  " + trf(S::BasedOn, {tr(s.usage.evidence)}), {c.x + 46, c.y + 74, textW, 20}, Font::Small, ui.theme->dim);
            }
            if (ui.hover(c) && ui.in.rightClick && !s.items.empty()) {
                std::vector<MenuItem> m;
                const std::wstring p = session.path(s.items[0]);
                m.push_back({tr(S::MenuOpen), [this, p] { host.reveal(p); }});
                m.push_back({tr(S::MenuCopyPath), [this, p] { host.copy(p); }});
                m.push_back({L"", {}, true, false, true});
                if (s.action == Action::Recycle)
                    m.push_back({tr(S::MenuMove), [this, refs = s.items] { session.askMove(refs); }, session.canDelete() && std::any_of(s.items.begin(), s.items.end(), [&](const auto& x) { return session.whyNotMovable(x) == S::Count; })});
                if (s.group == Group::Ai) m.push_back({tr(S::AiDismiss), [this, where = s.location] { session.dismissProposal(where); }});
                m.push_back({tr(S::MenuExclude), [this, where = s.location] { session.exclude(where); }});
                openMenu({ui.in.x, ui.in.y, 0, 0}, std::move(m));
            }
        }
        ui.endScroll();
    }

    // Selection bar.
    const RectF bar{r.x, r.h - 68, r.w, 52};
    ui.card(bar);
    const auto chosen = session.selection();
    if (chosen.empty()) {
        g.icon(icon::Shield, {bar.x + 14, bar.y, 20, bar.h}, ui.theme->good);
        g.text(tr(S::NothingSelected), {bar.x + 44, bar.y, bar.w - 60, bar.h}, Font::Body, ui.theme->dim);
    } else {
        const Plan plan = planItems(session.forest(), chosen);
        g.text(trf(S::SelectedSummary, {formatCount(chosen.size()), formatSize(plan.bytes)}), {bar.x + 18, bar.y, bar.w * 0.5f, bar.h}, Font::Strong, ui.theme->text);
        const auto label = tr(S::ReviewAndClean);
        const float w = ui.buttonWidth(label, true);
        if (ui.button(idOf("review"), {bar.x + bar.w - w - 9, bar.y + 9, w, 34}, label, ButtonKind::Primary, icon::Broom, session.canDelete())) {
            dialogScroll_ = {};
            session.askDelete(chosen);
        }
        // Moving suits files worth keeping, not caches and leftovers.
        const bool keepers = std::all_of(chosen.begin(), chosen.end(), [](const auto* s) { return s->group == Group::Unused || s->group == Group::Downloads || s->group == Group::Games || s->group == Group::Ai; });
        const auto move = tr(S::MoveSelected);
        const float mw = ui.buttonWidth(move, true);
        if (keepers && session.volumes.size() > 1 && ui.button(idOf("moveselected"), {bar.x + bar.w - w - mw - 19, bar.y + 9, mw, 34}, move, ButtonKind::Normal, icon::Move, session.canDelete())) {
            dialogScroll_ = {};
            session.askMove(plan.items);
        }
    }
}

// --- history --------------------------------------------------------------------------------

void App::history(RectF r) {
    float y = pageTitle(r, S::NavHistory);
    if (!historyLoaded_) {
        session.loadHistory();
        historyLoaded_ = true;
        historyBase_ = 1;
        changesKey_.clear();
    }
    y += g.paragraph(tr(S::HistoryHint), r.x, y - 8, r.w, Font::Body, ui.theme->dim) + 6;
    std::vector<std::vector<const Store::Item*>> disks;  // newest first within a disk
    for (const auto& s : session.snapshots) {
        auto it = std::find_if(disks.begin(), disks.end(), [&](const auto& d) { return d.front()->header.serial == s.header.serial && d.front()->header.root == s.header.root; });
        if (it == disks.end()) disks.push_back({&s});
        else it->push_back(&s);
    }
    std::sort(disks.begin(), disks.end(), [](const auto& a, const auto& b) { return a.front()->header.root < b.front()->header.root; });
    if (disks.empty()) return empty(r, tr(S::ScanFirst));
    historyDisk_ = std::clamp(historyDisk_, 0, int(disks.size()) - 1);
    float x = r.x;
    for (int i = 0; i < int(disks.size()); ++i) {
        const auto name = disks[size_t(i)].front()->header.root;
        if (ui.radio(idOf("hd", uint64_t(i)), {x, y, 70, 32}, name, i == historyDisk_)) historyDisk_ = i, historyBase_ = 1, historyScroll_ = {};
        x += 78;
    }
    const auto& list = disks[size_t(historyDisk_)];
    if (list.size() < 2) return empty(r, tr(S::HistoryNeedTwo));
    historyBase_ = std::clamp(historyBase_, 1, int(list.size()) - 1);
    const Snapshot &now = list[0]->header, &base = list[size_t(historyBase_)]->header;
    {
        const RectF b{r.x + r.w - 300, y, 300, 32};
        if (ui.dropdown(idOf("hbase"), b, trf(S::CompareWith, {formatDateTime(base.time)}))) {
            std::vector<MenuItem> m;
            for (int i = 1; i < int(list.size()); ++i) m.push_back({formatDateTime(list[size_t(i)]->header.time), [this, i] { historyBase_ = i, historyScroll_ = {}; }, true, i == historyBase_});
            openMenu({b.x, b.y + b.h, b.w, 0}, std::move(m));
        }
    }
    y += 44;

    // Used space over time. One series, so the title names it; no legend.
    const RectF chart{r.x, y, r.w, 170};
    ui.card(chart);
    const RectF plot{chart.x + 78, chart.y + 18, chart.w - 104, chart.h - 50};
    const uint64_t capacity = std::max<uint64_t>(1, now.used + now.free);
    for (int i = 0; i <= 2; ++i) {
        const float gy = plot.y + plot.h * float(i) / 2;
        g.line(plot.x, gy, plot.x + plot.w, gy, ui.theme->border);
        g.text(formatSize(capacity - capacity * uint64_t(i) / 2), {chart.x + 6, gy - 10, 64, 20}, Font::Small, ui.theme->dim, Align::Right);
    }
    const uint32_t first = list.back()->header.time, last = now.time;
    const auto point = [&](const Snapshot& s) {
        const float px = last > first ? float(double(s.time - first) / double(last - first)) : 1;
        return std::pair(plot.x + px * plot.w, plot.y + plot.h * (1 - float(double(s.used) / double(capacity))));
    };
    int nearest = -1;
    for (size_t i = 0; i < list.size(); ++i) {
        const auto [px, py] = point(list[i]->header);
        if (i + 1 < list.size()) {
            const auto [qx, qy] = point(list[i + 1]->header);
            g.line(px, py, qx, qy, ui.theme->accent, 2);
        }
        if (ui.hover(chart) && std::abs(ui.in.x - px) < 16 && (nearest < 0 || std::abs(ui.in.x - px) < std::abs(ui.in.x - point(list[size_t(nearest)]->header).first))) nearest = int(i);
    }
    for (size_t i = 0; i < list.size(); ++i) {
        const auto [px, py] = point(list[i]->header);
        const bool marked = i == 0 || int(i) == historyBase_ || int(i) == nearest;
        g.circle(px, py, marked ? 6.f : 4.f, ui.theme->surface);
        g.circle(px, py, marked ? 4.5f : 2.5f, ui.theme->accent);
    }
    g.text(formatDate(first), {plot.x - 20, plot.y + plot.h + 6, 120, 20}, Font::Small, ui.theme->dim);
    g.text(formatDate(last), {plot.x + plot.w - 110, plot.y + plot.h + 6, 120, 20}, Font::Small, ui.theme->dim, Align::Right);
    if (nearest >= 0) {
        const auto& s = list[size_t(nearest)]->header;
        const float px = point(s).first;
        g.line(px, plot.y, px, plot.y + plot.h, ui.theme->dim.with(0.5f));
        ui.tooltip(formatDateTime(s.time) + L"\n" + trf(S::UsedPercent, {formatSize(s.used)}));
        if (nearest > 0 && ui.clickable(idOf("hpoint"), chart, false)) historyBase_ = nearest;
    }
    y += chart.h + 14;

    const std::string changesKey = toWtf8(list[0]->file) + toWtf8(list[size_t(historyBase_)]->file);
    if (changesKey != changesKey_) {
        changesKey_ = changesKey;
        const auto a = session.snapshot(*list[size_t(historyBase_)]), b = session.snapshot(*list[0]);
        changes_ = a && b ? compare(*a, *b) : std::vector<Change>{};
        changesModeDiffers_ = a && b && a->mft != b->mft;
    }
    if (changesModeDiffers_) {
        g.icon(icon::Info, {r.x, y, 18, 20}, ui.theme->warning);
        y += g.paragraph(tr(S::HistoryModeDiffers), r.x + 26, y + 1, r.w - 26, Font::Small, ui.theme->text) + 10;
    }
    const RectF c{r.x, y, r.w, r.h - y - 20};
    ui.card(c);
    if (changes_.empty()) return empty(c, tr(S::NoChanges));
    double biggest = 1;
    for (const auto& ch : changes_) biggest = std::max(biggest, std::abs(double(ch.delta())));
    table(
        idOf("changes"), inset(c, 2, 2), {{S::ColFolder, 1}, {S::ColBefore, 90, Align::Right}, {S::ColNow, 90, Align::Right}, {S::ColChange, 110, Align::Right}, {S::Count, 180}}, changes_.size(), historyScroll_,
        [&](size_t i, int column, RectF cell) {
            const Change& ch = changes_[i];
            const double f = double(ch.delta()) / biggest;
            switch (column) {
            case 0: g.text(ch.path, cell, Font::Body, ui.theme->text); break;
            case 1: g.text(ch.isNew ? std::wstring(tr(S::NewFolder)) : formatSize(ch.before), cell, Font::Small, ui.theme->dim, Align::Right); break;
            case 2: g.text(formatSize(ch.after), cell, Font::Small, ui.theme->dim, Align::Right); break;
            case 3: g.text(formatDelta(ch.delta()), cell, Font::Strong, ui.theme->text, Align::Right); break;
            case 4: {
                const float mid = cell.x + cell.w / 2, w = std::max(2.f, float(std::abs(f)) * cell.w / 2);
                g.line(mid, cell.y + 4, mid, cell.y + cell.h - 4, ui.theme->border);
                g.fill({f < 0 ? mid - w : mid, cell.y + 10, w, 10}, f < 0 ? ui.theme->shrink : ui.theme->grow, 3);
                break;
            }
            }
        });
}

static std::wstring exePath() {
    wchar_t p[1024];
    const DWORD n = GetModuleFileNameW(nullptr, p, 1024);
    return {p, n};
}

// --- settings ---------------------------------------------------------------------------------

void App::settings(RectF r) {
    const float top = pageTitle(r, S::NavSettings);
    auto& s = session.settings;
    bool changed = false;
    const RectF body{r.x, top, r.w + 14, r.h - top};
    const float offset = ui.beginScroll(idOf("settings"), body, 822 + 34 * float(std::max<size_t>(1, s.excluded.size())), settingsScroll_);
    float y = top - offset;
    const auto choice = [&](S title, std::initializer_list<std::wstring> options, int current, S hint = S::Count) {
        const float h = hint == S::Count ? 64.f : 86.f;
        const RectF c{r.x, y, r.w, h};
        ui.card(c);
        g.text(tr(title), {c.x + 18, c.y + 16, 300, 32}, Font::Strong, ui.theme->text);
        float total = 0;
        for (const auto& o : options) total += std::max(90.f, g.measure(o, Font::Strong) + 28) + 8;
        float x = c.x + c.w - total - 8;
        int i = 0, picked = -1;
        for (const auto& o : options) {
            const float w = std::max(90.f, g.measure(o, Font::Strong) + 28);
            if (ui.radio(idOf("set", uint64_t(title) * 16 + uint64_t(i)), {x, c.y + 16, w, 32}, o, i == current)) picked = i;
            x += w + 8;
            ++i;
        }
        if (hint != S::Count) g.text(tr(hint), {c.x + 18, c.y + 52, c.w - 36, 22}, Font::Small, ui.theme->dim);
        y += h + 12;
        return picked;
    };
    if (const int p = choice(S::SetLanguage, {L"English", L"Türkçe"}, int(s.language)); p >= 0) s.language = Language(p), changed = true;
    if (const int p = choice(S::SetTheme, {tr(S::ThemeSystem), tr(S::ThemeLight), tr(S::ThemeDark)}, s.theme); p >= 0) s.theme = p, changed = true;
    if (const int p = choice(S::SetSpeed, {tr(S::SpeedGentle), tr(S::SpeedFast)}, s.gentle ? 0 : 1, S::SpeedHint); p >= 0) s.gentle = p == 0, changed = true;
    constexpr uint32_t days[] = {90, 180, 365, 730};
    const auto at = std::find(std::begin(days), std::end(days), s.unusedDays) - std::begin(days);
    if (const int p = choice(S::SetUnusedAfter, {trf(S::DaysN, {L"90"}), trf(S::DaysN, {L"180"}), trf(S::DaysN, {L"365"}), trf(S::DaysN, {L"730"})}, int(at)); p >= 0) s.unusedDays = days[p], changed = true;
    {
        if (!historyLoaded_) session.loadHistory(), historyLoaded_ = true, changesKey_.clear();
        uint64_t bytes = 0;
        for (const auto& i : session.snapshots) bytes += i.bytes;
        const RectF c{r.x, y, r.w, 64};
        ui.card(c);
        g.text(tr(S::SetHistory), {c.x + 18, c.y + 16, 300, 32}, Font::Strong, ui.theme->text);
        const float w = ui.buttonWidth(tr(S::ClearHistory));
        g.text(trf(S::HistorySize, {formatCount(session.snapshots.size()), formatSize(bytes)}), {c.x + c.w - w - 260, c.y + 16, 230, 32}, Font::Body, ui.theme->dim, Align::Right);
        if (ui.button(idOf("clearhistory"), {c.x + c.w - w - 16, c.y + 15, w, 34}, tr(S::ClearHistory), ButtonKind::Normal, 0, !session.snapshots.empty())) session.clearHistory();
        y += 76;
    }
    {
        const size_t rows = std::max<size_t>(1, s.excluded.size());
        const RectF c{r.x, y, r.w, 84 + 34 * float(rows)};
        ui.card(c);
        g.text(tr(S::SetExcluded), {c.x + 18, c.y + 14, 300, 28}, Font::Strong, ui.theme->text);
        g.text(tr(S::ExcludedHint), {c.x + 18, c.y + 40, c.w - 36, 22}, Font::Small, ui.theme->dim);
        const float w = ui.buttonWidth(tr(S::AddFolder));
        if (ui.button(idOf("addexclude"), {c.x + c.w - w - 16, c.y + 14, w, 34}, tr(S::AddFolder), ButtonKind::Normal, 0, host.pickFolder && !session.demo))
            ui.defer([this] {
                if (const auto p = host.pickFolder(); !p.empty()) session.exclude(p);
            });
        const float rw = ui.buttonWidth(tr(S::Remove));
        if (s.excluded.empty()) g.text(tr(S::ExcludedNone), {c.x + 18, c.y + 70, c.w - 36, 30}, Font::Body, ui.theme->dim);
        size_t removed = SIZE_MAX;
        for (size_t i = 0; i < s.excluded.size(); ++i) {
            const float ry = c.y + 70 + 34 * float(i);
            g.icon(icon::Folder, {c.x + 18, ry, 18, 30}, ui.theme->dim);
            g.path(s.excluded[i], {c.x + 46, ry, c.w - rw - 80, 30}, Font::Body, ui.theme->text);
            if (ui.button(idOf("include", i), {c.x + c.w - rw - 16, ry + 1, rw, 28}, tr(S::Remove))) removed = i;
        }
        if (removed != SIZE_MAX) session.include(removed);
        y += c.h + 12;
    }
    {
        const float text = g.paragraph(tr(S::SetAiHint), 0, 0, r.w - 36, Font::Small, ui.theme->dim, false);
        const RectF c{r.x, y, r.w, 44 + text + 60};
        ui.card(c);
        g.text(tr(S::SetAi), {c.x + 18, c.y + 10, c.w - 36, 28}, Font::Strong, ui.theme->text);
        g.paragraph(tr(S::SetAiHint), c.x + 18, c.y + 40, c.w - 36, Font::Small, ui.theme->dim);
        float x = c.x + 18;
        const auto copy = [&](int which, S label, const std::function<std::wstring()>& what) {
            const std::wstring_view shown = tr(copied_ == which ? S::Copied : label);
            const float w = ui.buttonWidth(tr(label));
            if (ui.button(idOf("copymcp", uint64_t(which)), {x, c.y + 50 + text, w, 34}, shown) && host.copy) host.copy(what()), copied_ = which;
            x += w + 10;
        };
        copy(1, S::CopyClaudeCode, [] { return L"claude mcp add --scope user dilim -- \"" + exePath() + L"\" --mcp"; });
        copy(2, S::CopyMcpJson, [] {
            const Json server = Json::object({{"command", exePath()}, {"args", [] { Json a = Json::array(); a.add("--mcp"); return a; }()}});
            return toWide(Json::object({{"mcpServers", Json::object({{"dilim", server}})}}).write());
        });
        y += c.h + 12;
    }
    g.icon(icon::Shield, {r.x + 16, y + 2, 20, 22}, ui.theme->good);
    y += g.paragraph(tr(S::SetPrivacy), r.x + 46, y + 4, r.w - 60, Font::Body, ui.theme->dim);
    g.text(L"Dilim " DILIM_VERSION, {r.x + 46, y + 10, 300, 22}, Font::Small, ui.theme->dim);
    ui.endScroll();
    if (changed) {
        applySettings();
        if (host.settingsChanged) ui.defer(host.settingsChanged);
    }
}

}  // namespace dilim
