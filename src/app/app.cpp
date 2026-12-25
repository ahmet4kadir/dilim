#include "app.h"

#include <algorithm>
#include <cmath>

#include "../core/text.h"

namespace dilim {

App::App(Gfx& gfx, Session& s, Host h) : ui(gfx), g(gfx), session(s), host(std::move(h)) { applySettings(); }

void App::applySettings() {
    setLanguage(session.settings.language);
    bool dark = session.settings.theme == 2;
    if (session.settings.theme == 0) {
        DWORD light = 1, size = sizeof light;
        RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &size);
        dark = light == 0;
    }
    ui.theme = dark ? &darkTheme() : &lightTheme();
}

unsigned App::refreshInterval() const {
    if (session.scanning() || session.duplicateSearch || session.deleting || session.analyzing) return 250;
    return page == Page::Memory && !session.demo ? 2000 : 0;
}
void App::tick() {
    if (page == Page::Memory) session.refreshMemory();
}

S App::categoryName(Category c) {
    constexpr S n[] = {S::CatOther, S::CatApps, S::CatVideo, S::CatImages, S::CatArchives, S::CatAudio, S::CatDocuments, S::CatCode, S::CatDiskImages};
    return n[int(c)];
}

void App::frame(RectF area) {
    if (seenGeneration_ != session.generation) {
        seenGeneration_ = session.generation;
        tree_.dirty = filesTree_.dirty = true;
        zoom_ = tree_.selected = filesTree_.selected = {};
        historyLoaded_ = false;
        for (uint16_t i = 0; i < session.ready.size(); ++i) tree_.expanded.insert(key({i, 0}));
    }
    ui.beginFrame(area);
    g.fill(area, ui.theme->page);
    const bool dialog = session.pending || session.pendingBin || session.pendingClose || session.pendingMove || session.notice || session.report || session.deleting;
    ui.enabled = !dialog;

    if (ui.enabled && ui.in.key) {
        if (ui.in.ctrl && ui.in.key >= '1' && ui.in.key < '1' + std::min(9, int(Page::Count))) page = Page(ui.in.key - '1');
        if (ui.in.ctrl && ui.in.key == 'F') page = Page::Files, ui.focus(idOf("search"));
        if (ui.in.key == VK_F5 && !session.scanning()) session.scan({session.chosen.begin(), session.chosen.end()});
    }

    if (page != shownPage_) {
        shownPage_ = page;
        if (page == Page::Memory) session.freed.reset(), session.closeNote = {}, session.refreshMemory();
        if (page == Page::Drivers && !session.driversLoaded) session.loadDrivers();
        if (page == Page::Health) session.loadHealth();
        if (page == Page::Startup) session.loadStartup(), session.refreshMemory();
    }
    const RectF nav{0, 0, 196, area.h};
    navigation(nav);
    const RectF r{nav.w + 24, 0, area.w - nav.w - 48, area.h};
    switch (page) {
    case Page::Overview: overview(r); break;
    case Page::Explore: explore(r); break;
    case Page::Files: files(r); break;
    case Page::Types: types(r); break;
    case Page::Cleanup: cleanup(r); break;
    case Page::History: history(r); break;
    case Page::Health: health(r); break;
    case Page::Memory: memory(r); break;
    case Page::Startup: startup(r); break;
    case Page::Drivers: drivers(r); break;
    default: settings(r); break;
    }
    if (dialog) {
        ui.beginDialog();
        g.fill(area, {0x000000, ui.theme->dark ? 0.55f : 0.35f});
        if (session.notice) noticeDialog();
        else if (session.deleting) busyDialog();
        else if (session.report) reportDialog();
        else if (session.pendingBin) binDialog();
        else if (session.pendingClose) closeDialog();
        else if (session.pendingMove) moveDialog();
        else confirmDialog();
    }
    ui.endFrame();
}

void App::navigation(RectF r) {
    g.fill(r, ui.theme->surface);
    g.line(r.w - 0.5f, 0, r.w - 0.5f, r.h, ui.theme->border);
    g.logo(18, 18, 32);
    g.text(L"Dilim", {60, 18, 110, 32}, Font::Title, ui.theme->text);
    struct Item {
        Page page;
        S name;
        wchar_t icon;
    };
    constexpr Item items[] = {{Page::Overview, S::NavOverview, icon::Home}, {Page::Explore, S::NavExplore, icon::Tree}, {Page::Files, S::NavFiles, icon::Search},
                              {Page::Types, S::NavTypes, icon::Pie}, {Page::Cleanup, S::NavCleanup, icon::Broom}, {Page::History, S::NavHistory, icon::History}, {Page::Health, S::NavHealth, icon::Health}, {Page::Memory, S::NavMemory, icon::Memory},
                              {Page::Startup, S::NavStartup, icon::Power}, {Page::Drivers, S::NavDrivers, icon::Driver},
                              {Page::Settings, S::NavSettings, icon::Settings}};
    float at = 74;
    for (const auto& i : items) {
        const RectF b{10, i.page == Page::Settings ? r.h - 52 : at, r.w - 20, 38};
        const bool on = page == i.page;
        if (on) {
            g.fill(b, ui.theme->raised, 6);
            g.fill({b.x, b.y + 11, 3, 16}, ui.theme->accent, 1.5f);
        } else if (ui.hover(b)) {
            g.fill(b, ui.theme->hover, 6);
        }
        g.icon(i.icon, {b.x + 12, b.y, 18, b.h}, on ? ui.theme->accent : ui.theme->dim);
        g.text(tr(i.name), {b.x + 42, b.y, b.w - 48, b.h}, on ? Font::Strong : Font::Body, ui.theme->text);
        if (ui.clickable(idOf("nav", int(i.page)), b)) page = i.page;
        ui.mark(Role::Tab, on);
        at += 42;
    }
}

float App::pageTitle(RectF r, S title) {
    g.text(tr(title), {r.x, 18, r.w, 34}, Font::Title, ui.theme->text);
    return 66;
}

void App::empty(RectF r, std::wstring_view text) {
    g.icon(icon::Drive, {r.x, r.y + r.h / 2 - 50, r.w, 30}, ui.theme->dim);
    g.text(text, {r.x, r.y + r.h / 2 - 16, r.w, 30}, Font::Body, ui.theme->dim, Align::Center);
}

void App::openMenu(RectF anchor, std::vector<MenuItem> items) {
    if (host.menu) ui.defer([this, anchor, items = std::move(items)] { host.menu(anchor, items); });
}

void App::nodeMenu(NodeRef ref) {
    const std::wstring path = session.path(ref);
    const bool canRecycle = session.canDelete() && session.whyProtected(ref) == S::Count;
    std::vector<MenuItem> items{
        {tr(S::MenuOpen), [this, path] { host.reveal(path); }},
        {tr(S::MenuCopyPath), [this, path] { host.copy(path); }},
    };
    if (session.tree(ref).isDir(ref.node)) items.push_back({tr(S::MenuZoom), [this, ref] { page = Page::Explore, zoomTo(ref); }});
    items.push_back({L"", {}, true, false, true});
    if (host.saveFile && session.tree(ref).isDir(ref.node) && !session.demo)
        items.push_back({tr(S::MenuExportFolders), [this, ref] { session.exportFolders(ref, host.saveFile(L"folders.csv")); }});
    items.push_back({tr(S::MenuExclude), [this, path] { session.exclude(path); }, ref.node != 0 && !session.analyzing});
    items.push_back({L"", {}, true, false, true});
    items.push_back({tr(S::MenuMove), [this, ref] { session.askMove({ref}); }, session.canDelete() && session.whyNotMovable(ref) == S::Count});
    items.push_back({tr(S::MenuRecycle), [this, ref] { session.askDelete(ref); }, canRecycle});
    openMenu({ui.in.x, ui.in.y, 0, 0}, std::move(items));
}

int App::table(Id id, RectF r, const std::vector<Column>& columns, size_t rows, ScrollState& scroll,
               const std::function<void(size_t, int, RectF)>& draw, const std::function<void(size_t)>& menu, int selected) {
    constexpr float kHead = 32, kRow = 30;
    float fixed = 0;
    for (const auto& c : columns)
        if (c.width > 1) fixed += c.width;
    const float flexible = std::max(80.f, r.w - 14 - fixed);
    const auto cellRects = [&](float y, float h) {
        std::vector<RectF> v;
        float x = r.x;
        for (const auto& c : columns) {
            const float w = c.width > 1 ? c.width : flexible * c.width;
            v.push_back({x + 10, y, w - 16, h});
            x += w;
        }
        return v;
    };
    const auto heads = cellRects(r.y, kHead);
    for (size_t i = 0; i < columns.size(); ++i) g.text(tr(columns[i].title), heads[i], Font::Small, ui.theme->dim, columns[i].align);
    g.line(r.x, r.y + kHead - 0.5f, r.x + r.w, r.y + kHead - 0.5f, ui.theme->border);
    const RectF body{r.x, r.y + kHead, r.w, r.h - kHead};
    const float offset = ui.beginScroll(id, body, float(rows) * kRow, scroll);
    int clicked = -1;
    const size_t first = size_t(std::max(0.f, offset / kRow)), last = std::min(rows, size_t((offset + body.h) / kRow) + 1);
    for (size_t i = first; i < last; ++i) {
        const RectF row{body.x, body.y + float(i) * kRow - offset, body.w, kRow};
        if (int(i) == selected) g.fill(row, ui.theme->accent.with(0.16f), 4);
        if (ui.hover(row)) {
            g.fill(row, ui.theme->hover, 4);
            if (ui.in.rightClick && menu) menu(i);
        }
        const auto cells = cellRects(row.y, kRow);
        // Before the cells, so that a button inside the row wins the click.
        if (ui.clickable(idOf("row", (uint64_t(id) << 32) | i), row, false)) clicked = int(i);
        for (size_t c = 0; c < columns.size(); ++c) draw(i, int(c), cells[c]);
    }
    ui.endScroll();
    return clicked;
}

void App::legend(RectF r) {
    float x = r.x;
    for (int i = 1; i <= kCategoryCount; ++i) {
        const int c = i % kCategoryCount;  // "other" goes last
        const std::wstring_view label = tr(categoryName(c));
        const float w = g.measure(label, Font::Small) + 26;
        if (x + w > r.x + r.w) return;
        g.fill({x, r.y + r.h / 2 - 5, 10, 10}, categoryColor(Category(c)), 2);
        g.text(label, {x + 15, r.y, w - 12, r.h}, Font::Small, ui.theme->dim);
        x += w;
    }
}

// --- dialogs ------------------------------------------------------------------

RectF App::dialogFrame(float width, float height) {
    width = std::min(width, ui.window.w - 40);
    height = std::min(height, ui.window.h - 40);
    const RectF r{std::round((ui.window.w - width) / 2), std::round((ui.window.h - height) / 2), width, height};
    g.fill({r.x, r.y + 6, r.w, r.h}, {0, 0.25f}, 12);
    g.fill(r, ui.theme->surface, 10);
    g.stroke(r, ui.theme->border, 10);
    return inset(r, 24, 20);
}

void App::confirmDialog() {
    PendingDelete& p = *session.pending;
    const RectF r = dialogFrame(620, 520);
    float y = r.y;
    g.text(tr(p.permanent ? S::ConfirmTitlePermanent : S::ConfirmTitle), {r.x, y, r.w, 30}, Font::Title, ui.theme->text);
    y += 38;
    y += g.paragraph(trf(p.permanent ? S::ConfirmBodyPermanent : S::ConfirmBody, {formatCount(p.items.size()), formatSize(p.bytes)}), r.x, y, r.w, Font::Body, ui.theme->text) + 8;
    if (p.cloud) {
        g.icon(icon::Cloud, {r.x, y, 18, 20}, ui.theme->warning);
        y += g.paragraph(tr(S::ConfirmCloud), r.x + 26, y + 1, r.w - 26, Font::Body, ui.theme->text) + 8;
    }
    if (p.lastCopies) {
        g.icon(icon::Info, {r.x, y, 18, 20}, ui.theme->accent);
        y += g.paragraph(trf(S::ResultSkipped, {formatCount(p.lastCopies)}) + L" " + tr(S::WhyLastCopy), r.x + 26, y + 1, r.w - 26, Font::Body, ui.theme->text) + 8;
    }
    const float bottom = r.y + r.h;
    const RectF list{r.x, y, r.w, bottom - 92 - y};
    g.fill(list, ui.theme->page, 6);
    const size_t shown = std::min<size_t>(p.items.size(), 5000);
    const float offset = ui.beginScroll(idOf("confirm"), list, float(shown) * 24 + 12, dialogScroll_);
    for (size_t i = size_t(offset / 24); i < shown && float(i) * 24 - offset < list.h; ++i) {
        const float ly = list.y + 6 + float(i) * 24 - offset;
        g.text(formatSize(session.tree(p.refs[i]).node(p.refs[i].node).alloc), {list.x + list.w - 104, ly, 86, 24}, Font::Small, ui.theme->dim, Align::Right);
        const RectF where{list.x + 12, ly, list.w - 124, 24};
        g.path(p.items[i].path, where, Font::Small, ui.theme->text);
        if (ui.hover(where)) ui.tooltip(p.items[i].path);
    }
    ui.endScroll();
    const RectF option{r.x, bottom - 78, r.w, 26};
    if (ui.checkbox(idOf("permanent"), {option.x, option.y, 22, 26}, p.permanent)) p.permanent = !p.permanent;
    g.text(tr(S::ConfirmPermanentOption), {option.x + 30, option.y, option.w - 30, 26}, Font::Body, ui.theme->text);

    const auto label = tr(p.permanent ? S::ConfirmDelete : S::ConfirmMove);
    const float w = ui.buttonWidth(label, true), cw = ui.buttonWidth(tr(S::Cancel));
    if (ui.button(idOf("do"), {r.x + r.w - w, bottom - 36, w, 36}, label, p.permanent ? ButtonKind::Danger : ButtonKind::Primary, icon::Delete)) {
        session.confirmDelete(host.window);
        return;
    }
    if (ui.button(idOf("no"), {r.x + r.w - w - cw - 10, bottom - 36, cw, 36}, tr(S::Cancel)) || ui.in.key == VK_ESCAPE) session.pending.reset();
}

void App::binDialog() {
    const Suggestion& s = *session.pendingBin;
    const RectF r = dialogFrame(520, 210);
    g.text(tr(S::ConfirmTitlePermanent), {r.x, r.y, r.w, 30}, Font::Title, ui.theme->text);
    g.paragraph(trf(S::ConfirmBin, {s.argument.substr(0, 2), s.reason.args[0], formatSize(s.bytes)}), r.x, r.y + 42, r.w, Font::Body, ui.theme->text);
    const float bottom = r.y + r.h, w = ui.buttonWidth(tr(S::ConfirmDelete)), cw = ui.buttonWidth(tr(S::Cancel));
    if (ui.button(idOf("bin"), {r.x + r.w - w, bottom - 36, w, 36}, tr(S::ConfirmDelete), ButtonKind::Danger)) return session.confirmBin(host.window);
    if (ui.button(idOf("no"), {r.x + r.w - w - cw - 10, bottom - 36, cw, 36}, tr(S::Cancel)) || ui.in.key == VK_ESCAPE) session.pendingBin.reset();
}

void App::busyDialog() {
    if (const auto m = session.moving) {
        const RectF r = dialogFrame(460, 170);
        const auto stage = m->stage.load();
        g.text(tr(stage == MoveStage::Copying ? S::MoveCopying : stage == MoveStage::Comparing ? S::MoveComparing : S::MoveFinishing), {r.x, r.y, r.w, 26}, Font::Strong, ui.theme->text);
        const uint64_t total = m->total, done = m->done;
        ui.bar({r.x, r.y + 42, r.w, 8}, total ? double(done) / double(total) : 0, ui.theme->accent);
        // Copying and comparing each go through all bytes once.
        g.text(formatSize(done / 2) + L" / " + formatSize(total / 2), {r.x, r.y + 56, r.w * 0.6f, 22}, Font::Small, ui.theme->dim);
        g.text(formatCount(std::min(session.deleteDone + 1, session.deleteTotal)) + L" / " + formatCount(session.deleteTotal), {r.x, r.y + 56, r.w, 22}, Font::Small, ui.theme->dim, Align::Right);
        const float w = ui.buttonWidth(tr(S::Cancel));
        if (ui.button(idOf("stopmove"), {r.x + r.w - w, r.y + r.h - 34, w, 34}, tr(S::Cancel), ButtonKind::Normal, 0, !m->cancel && stage != MoveStage::Finishing)) m->cancel = true;
        return;
    }
    const RectF r = dialogFrame(420, 120);
    g.text(tr(S::Deleting), {r.x, r.y, r.w, 26}, Font::Strong, ui.theme->text);
    if (session.deleteTotal) {
        ui.bar({r.x, r.y + 42, r.w, 8}, double(session.deleteDone) / double(session.deleteTotal), ui.theme->accent);
        g.text(formatCount(session.deleteDone) + L" / " + formatCount(session.deleteTotal), {r.x, r.y + 54, r.w, 22}, Font::Small, ui.theme->dim, Align::Right);
    }
}

void App::noticeDialog() {
    const std::wstring text = session.notice->str();
    const float h = g.paragraph(text, 0, 0, 432, Font::Body, ui.theme->text, false);
    const RectF r = dialogFrame(480, h + 100);
    g.paragraph(text, r.x, r.y, r.w, Font::Body, ui.theme->text);
    const float w = ui.buttonWidth(tr(S::Close));
    if (ui.button(idOf("noticed"), {r.x + r.w - w, r.y + r.h - 36, w, 36}, tr(S::Close), ButtonKind::Primary) || ui.in.key == VK_ESCAPE) session.notice.reset();
}

void App::moveDialog() {
    PendingMove& m = *session.pendingMove;
    const RectF r = dialogFrame(660, 540);
    float y = r.y;
    g.text(tr(S::MoveTitle), {r.x, y, r.w, 30}, Font::Title, ui.theme->text);
    y += 38;
    y += g.paragraph(trf(S::MoveBody, {formatCount(m.items.size()), formatSize(m.bytes)}), r.x, y, r.w, Font::Body, ui.theme->text) + 12;

    g.text(tr(S::MoveTarget), {r.x, y, 70, 34}, Font::Strong, ui.theme->text);
    const RectF box{r.x + 74, y, 270, 34};
    if (ui.dropdown(idOf("movetarget"), box, m.target.empty() ? std::wstring(tr(S::MoveNoTarget)) : m.target)) {
        std::vector<MenuItem> items;
        for (const auto* v : session.moveTargets(m.refs))
            items.push_back({v->root.substr(0, 2) + L"  " + v->label + L"  \x00B7  " + trf(S::MoveTargetFree, {formatSize(v->free)}), [this, root = v->root] { session.setMoveTarget(root); }, true, m.target == v->root});
        if (host.pickFolder && !session.demo) {
            items.push_back({L"", {}, true, false, true});
            items.push_back({tr(S::MoveOtherFolder), [this] {
                                 if (const auto p = host.pickFolder(); !p.empty()) session.setMoveTarget(p);
                             }});
        }
        openMenu({box.x, box.y + box.h, box.w, 0}, std::move(items));
    }
    const RectF room{box.x + box.w + 14, y, r.w - box.w - 90, 34};
    if (!m.target.empty() && m.fits()) g.text(trf(S::MoveTargetFree, {formatSize(m.free)}), room, Font::Body, ui.theme->dim);
    else if (!m.target.empty()) g.text(trf(S::MoveTooLarge, {formatSize(m.bytes), formatSize(m.free)}), room, Font::Body, ui.theme->text);
    y += 46;

    const float bottom = r.y + r.h, options = m.folders ? 136.f : 108.f;
    const RectF list{r.x, y, r.w, bottom - options - 8 - y};
    g.fill(list, ui.theme->page, 6);
    const float offset = ui.beginScroll(idOf("movelist"), list, float(m.items.size()) * 44 + 12, dialogScroll_);
    for (size_t i = size_t(offset / 44); i < m.items.size() && float(i) * 44 - offset < list.h; ++i) {
        const float ly = list.y + 6 + float(i) * 44 - offset;
        g.text(formatSize(session.tree(m.refs[i]).node(m.refs[i].node).alloc), {list.x + list.w - 104, ly, 86, 22}, Font::Small, ui.theme->dim, Align::Right);
        g.path(m.items[i].from, {list.x + 12, ly, list.w - 124, 22}, Font::Small, ui.theme->text);
        g.icon(icon::Right, {list.x + 10, ly + 20, 14, 20}, ui.theme->dim, true);
        g.path(m.items[i].to, {list.x + 28, ly + 20, list.w - 46, 20}, Font::Small, ui.theme->dim);
    }
    ui.endScroll();

    y = bottom - options;
    if (m.folders) {
        if (ui.checkbox(idOf("movelink"), {r.x, y, 22, 26}, m.leaveLink)) m.leaveLink = !m.leaveLink;
        g.text(tr(S::MoveLink), {r.x + 30, y, r.w - 30, 26}, Font::Body, ui.theme->text);
        y += 28;
    }
    if (ui.checkbox(idOf("movepermanent"), {r.x, y, 22, 26}, m.permanent)) m.permanent = !m.permanent;
    g.text(tr(S::MovePermanent), {r.x + 30, y, r.w - 30, 26}, Font::Body, ui.theme->text);
    y += 28;
    if (!m.permanent) g.text(tr(m.binTooSmall ? S::MoveBinTooSmall : S::MoveBinHint), {r.x + 30, y - 2, r.w - 30, 20}, Font::Small, m.binTooSmall ? ui.theme->text : ui.theme->dim);

    const float w = ui.buttonWidth(tr(S::MoveStart), true), cw = ui.buttonWidth(tr(S::Cancel));
    if (ui.button(idOf("domove"), {r.x + r.w - w, bottom - 36, w, 36}, tr(S::MoveStart), ButtonKind::Primary, icon::Move, m.ready())) return session.confirmMove(host.window);
    if (ui.button(idOf("no"), {r.x + r.w - w - cw - 10, bottom - 36, cw, 36}, tr(S::Cancel)) || ui.in.key == VK_ESCAPE) session.pendingMove.reset();
}

void App::reportDialog() {
    const DeleteReport& p = *session.report;
    const RectF r = dialogFrame(560, p.skipped.empty() ? 190.f : 420.f);
    g.text(tr(S::ResultTitle), {r.x, r.y, r.w, 30}, Font::Title, ui.theme->text);
    float y = r.y + 40;
    y += g.paragraph(trf(p.moved ? S::ResultRelocated : p.permanent ? S::ResultDeleted : S::ResultMoved, {formatCount(p.removed), formatSize(p.bytes)}), r.x, y, r.w, Font::Body, ui.theme->text) + 6;
    if (session.demo) y += g.paragraph(tr(S::ResultSimulated), r.x, y, r.w, Font::Body, ui.theme->dim) + 6;
    const float bottom = r.y + r.h;
    if (!p.skipped.empty()) {
        const auto left = std::count_if(p.skipped.begin(), p.skipped.end(), [](const auto& s) { return s.second != S::ResultLeftover; });
        if (left) y += g.paragraph(trf(S::ResultSkipped, {formatCount(uint64_t(left))}), r.x, y, r.w, Font::Strong, ui.theme->text) + 6;
        const RectF list{r.x, y, r.w, bottom - 50 - y};
        const float offset = ui.beginScroll(idOf("skipped"), list, float(p.skipped.size()) * 40, dialogScroll_);
        for (size_t i = size_t(offset / 40); i < p.skipped.size() && float(i) * 40 - offset < list.h; ++i) {
            const float ly = list.y + float(i) * 40 - offset;
            g.path(p.skipped[i].first, {list.x, ly, list.w - 16, 20}, Font::Small, ui.theme->text);
            g.text(tr(p.skipped[i].second), {list.x, ly + 17, list.w - 16, 18}, Font::Small, ui.theme->dim);
        }
        ui.endScroll();
    }
    const float w = ui.buttonWidth(tr(S::Close));
    if (ui.button(idOf("close"), {r.x + r.w - w, bottom - 36, w, 36}, tr(S::Close), ButtonKind::Primary) || ui.in.key == VK_ESCAPE) session.report.reset();
}

}  // namespace dilim
