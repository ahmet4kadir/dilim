// Explore page: one tree for all disks next to a treemap of the same data.
#include <algorithm>
#include <cmath>

#include "../core/text.h"
#include "app.h"

namespace dilim {

uint64_t App::shownBytes(const TreeView& v, NodeRef r) const {
    const auto& t = session.tree(r);
    if (browsing(v) && t.isDir(r.node) && session.files.filter.narrows()) return r.tree < session.files.folders.size() ? session.files.folders[r.tree].bytes[t.dirIndex(r.node)] : 0;
    return t.node(r.node).alloc;
}
uint32_t App::shownFiles(const TreeView& v, NodeRef r) const {
    const auto& t = session.tree(r);
    if (browsing(v) && t.isDir(r.node) && session.files.filter.narrows()) return r.tree < session.files.folders.size() ? session.files.folders[r.tree].count[t.dirIndex(r.node)] : 0;
    return t.fileCount(r.node);
}

void App::addRows(TreeView& v, NodeRef ref, uint16_t depth) {
    v.rows.push_back({ref, depth});
    const auto& t = session.tree(ref);
    if (!t.isDir(ref.node) || !v.expanded.contains(key(ref)) || depth > 400) return;
    for (const NodeId c : browsing(v) ? browse(session.forest(), session.files, ref) : t.childrenBySize(ref.node)) addRows(v, {ref.tree, c}, uint16_t(depth + 1));
}
void App::toggle(TreeView& v, NodeRef r) {
    v.dirty = true;
    if (v.expanded.erase(key(r))) return;
    v.expanded.insert(key(r));
    // Folders that only hold one other folder open along with it.
    while (browsing(v)) {
        const auto inside = browse(session.forest(), session.files, r);
        if (inside.size() != 1 || !session.tree(r).isDir(inside[0])) break;
        r.node = inside[0];
        v.expanded.insert(key(r));
    }
}

void App::zoomTo(NodeRef r) {
    zoom_ = r.node == 0 && session.ready.size() == 1 ? NodeRef{} : r;
    if (r.node != kNoNode) selectInTree(r);
}
void App::selectInTree(NodeRef r) {
    tree_.selected = r;
    const auto& t = session.tree(r);
    for (NodeId p = t.node(r.node).parent; p != kNoNode; p = t.node(p).parent) tree_.expanded.insert(key({r.tree, p}));
    tree_.dirty = tree_.reveal = true;
}

void App::explore(RectF r) {
    float y = pageTitle(r, S::NavExplore);
    if (session.ready.empty()) return empty(r, tr(session.scanning() ? S::Finishing : S::ScanFirst));

    // Breadcrumb of the treemap.
    float x = r.x;
    const auto crumb = [&](std::wstring_view label, NodeRef target, bool last, int i) {
        const float w = g.measure(label, last ? Font::Strong : Font::Body) + 14;
        const RectF b{x, y - 8, w, 26};
        if (!last && ui.hover(b)) g.fill(b, ui.theme->hover, 5);
        g.text(label, b, last ? Font::Strong : Font::Body, last ? ui.theme->text : ui.theme->accent, Align::Center);
        if (!last && ui.clickable(idOf("crumb", i), b)) zoom_ = target;
        x += w;
        if (!last) g.icon(icon::Right, {x, y - 8, 14, 26}, ui.theme->dim, true), x += 14;
    };
    std::vector<NodeRef> chain;
    if (zoom_.node != kNoNode)
        for (NodeId id = zoom_.node; id != kNoNode; id = session.tree(zoom_).node(id).parent) chain.push_back({zoom_.tree, id});
    std::reverse(chain.begin(), chain.end());
    crumb(tr(S::AllDisks), {}, chain.empty(), 0);
    const size_t skip = chain.size() > 6 ? chain.size() - 5 : 0;
    for (size_t i = 0; i < chain.size(); ++i) {
        if (i > 0 && i < skip) continue;
        crumb(session.tree(chain[i]).name(chain[i].node), chain[i], i + 1 == chain.size(), int(i) + 1);
    }
    y += 26;

    const RectF body{r.x, y, r.w, r.h - y - 40};
    const float left = std::round(body.w * split_);
    const RectF grip{body.x + left, body.y, 12, body.h};
    const Id gripId = idOf("split");
    if (ui.hover(grip)) {
        ui.wantsResize = true;
        if (ui.in.pressed) ui.capture(gripId);
    }
    if (ui.dragging(gripId)) {
        split_ = std::clamp((ui.in.x - 6 - body.x) / body.w, 0.25f, 0.75f);
        ui.wantsResize = true;
    }
    treePane({body.x, body.y, left, body.h}, idOf("tree"), tree_);
    treemapPane({body.x + left + 12, body.y, body.w - left - 12, body.h});
    legend({body.x, body.y + body.h + 10, body.w, 20});
}

void App::treePane(RectF r, Id id, TreeView& v) {
    ui.card(r);
    const bool files = browsing(v);
    if (v.dirty) {
        v.rows.clear();
        for (uint16_t i = 0; i < session.ready.size(); ++i)
            if (!files || ((session.files.filter.tree < 0 || session.files.filter.tree == i) && shownFiles(v, {i, 0}))) addRows(v, {i, 0}, 0);
        v.dirty = false;
    }
    auto& rows_ = v.rows;
    auto& selected_ = v.selected;
    int selected = -1;
    if (selected_.node != kNoNode)
        for (size_t i = 0; i < rows_.size(); ++i)
            if (rows_[i].ref == selected_) selected = int(i);

    const bool typing = files && ui.focusedId() == idOf("search") && ui.in.key != VK_DOWN && ui.in.key != VK_UP;
    if (ui.enabled && !rows_.empty() && ui.in.key && !typing) {
        const int last = int(rows_.size()) - 1;
        int next = selected;
        const bool open = selected >= 0 && v.expanded.contains(key(rows_[size_t(selected)].ref));
        switch (ui.in.key) {
        case VK_DOWN: next = std::min(last, selected + 1); break;
        case VK_UP: next = std::max(0, selected - 1); break;
        case VK_HOME: next = 0; break;
        case VK_END: next = last; break;
        case VK_NEXT: next = std::min(last, selected + 15); break;
        case VK_PRIOR: next = std::max(0, selected - 15); break;
        case VK_RIGHT:
            if (selected >= 0 && !open) toggle(v, rows_[size_t(selected)].ref);
            else next = std::min(last, selected + 1);
            break;
        case VK_LEFT:
            if (selected >= 0 && open) toggle(v, rows_[size_t(selected)].ref);
            else if (selected >= 0 && rows_[size_t(selected)].depth > 0)
                for (next = selected; next > 0 && rows_[size_t(next)].depth >= rows_[size_t(selected)].depth;) --next;
            break;
        }
        if (next != selected && next >= 0) {
            selected = next;
            selected_ = rows_[size_t(next)].ref;
            v.reveal = true;
        }
    }
    const float visible = r.h - 40;
    if (v.reveal && selected >= 0) {
        const float top = float(selected) * 30;
        if (top < v.scroll.y) v.scroll.y = top - 60;
        if (top + 30 > v.scroll.y + visible) v.scroll.y = top - visible / 2;
        v.reveal = false;
    }

    const bool wide = r.w > 520;
    std::vector<Column> columns{{S::ColName, 1}, {S::ColShare, 78}, {S::ColSize, 84, Align::Right}};
    if (wide) columns.push_back({S::ColFiles, 76, Align::Right}), columns.push_back({S::ColModified, 94, Align::Right});
    const int clicked = table(
        id, inset(r, 2, 2), columns, rows_.size(), v.scroll,
        [&](size_t i, int column, RectF c) {
            const Row& row = rows_[i];
            const auto& t = session.tree(row.ref);
            const Node& n = t.node(row.ref.node);
            const bool dir = n.flags & kDir;
            switch (column) {
            case 0: {
                float x = c.x + std::min(float(row.depth) * 16, c.w * 0.6f);
                const RectF arrow{x - 6, c.y, 20, c.h};
                if (dir && t.dir(row.ref.node).childCount) {
                    g.icon(v.expanded.contains(key(row.ref)) ? icon::Down : icon::Right, arrow, ui.theme->dim, true);
                    if (!files && ui.hover(arrow) && ui.in.pressed) toggle(v, row.ref);
                }
                x += 18;
                const wchar_t glyph = row.ref.node == 0 ? icon::Drive : (n.flags & kLink) ? icon::Link : (n.flags & kDenied) ? icon::Lock : (n.flags & kCloud) ? icon::Cloud : dir ? icon::Folder : icon::File;
                g.icon(glyph, {x, c.y, 18, c.h}, dir ? ui.theme->dim : categoryColor(n.category));
                std::wstring label = t.name(row.ref.node);
                if (const auto& disk = session.ready[row.ref.tree]->volume; row.ref.node == 0 && !disk.label.empty()) label += L"  " + disk.label;
                S flag = S::Count;
                if (n.flags & kLink) flag = S::FlagLink;
                else if (n.flags & kHardLinkDup) flag = S::FlagHardLink;
                else if (n.flags & kDenied) flag = S::FlagDenied;
                else if ((n.flags & kCloud) && !dir) flag = S::FlagCloud;
                const float w = c.x + c.w - x - 24;
                if (row.ref.node == 0) g.path(label, {x + 24, c.y, w, c.h}, Font::Strong, ui.theme->text);
                else g.text(label, {x + 24, c.y, w, c.h}, Font::Body, ui.theme->text);
                if (flag != S::Count) {
                    const float used = g.measure(label, Font::Body) + 10;
                    if (used < w) g.text(tr(flag), {x + 24 + used, c.y, w - used, c.h}, Font::Small, ui.theme->dim);
                }
                break;
            }
            case 1: {
                const uint64_t mine = shownBytes(v, row.ref), whole = row.ref.node == 0 ? mine : shownBytes(v, {row.ref.tree, n.parent});
                const double f = whole ? double(mine) / double(whole) : 0;
                ui.bar({c.x - 4, c.y + 12, c.w + 8, 6}, f, dir ? ui.theme->accent : categoryColor(n.category));
                break;
            }
            case 2: g.text(formatSize(shownBytes(v, row.ref)), c, Font::Body, ui.theme->text, Align::Right); break;
            case 3: g.text(dir ? formatCount(shownFiles(v, row.ref)) : L"", c, Font::Small, ui.theme->dim, Align::Right); break;
            case 4: g.text(formatDate(t.newest(row.ref.node)), c, Font::Small, ui.theme->dim, Align::Right); break;
            }
        },
        [&](size_t i) {
            selected_ = rows_[i].ref;
            nodeMenu(selected_);
        },
        selected);
    if (clicked >= 0 && size_t(clicked) < rows_.size()) {
        const NodeRef ref = rows_[size_t(clicked)].ref;
        if (files) {
            selected_ = ref;
            if (session.tree(ref).isDir(ref.node)) toggle(v, ref);
            return;
        }
        const float arrow = r.x + 12 + std::min(float(rows_[size_t(clicked)].depth) * 16, 1000.f);
        const bool onArrow = ui.in.x >= arrow - 6 && ui.in.x < arrow + 14;
        if (selected_ == ref && !onArrow && session.tree(ref).isDir(ref.node)) zoomTo(ref);
        selected_ = ref;
    }
}

static Category biggestCategory(const FileTree& t, NodeId id) {
    while (t.isDir(id)) {
        NodeId best = kNoNode;
        t.forChildren(id, [&](NodeId c) {
            if (best == kNoNode || t.node(c).alloc > t.node(best).alloc) best = c;
        });
        if (best == kNoNode) return Category::Other;
        id = best;
    }
    return t.node(id).category;
}

void App::drawTreemap(RectF r) {
    const Theme& th = *ui.theme;
    g.fill(r, th.page);
    cells_.clear();
    struct Part {
        NodeRef ref;
        RectF rect;
    };
    std::vector<Part> parts;
    if (zoom_.node != kNoNode) {
        parts.push_back({zoom_, r});
    } else {
        // Disks side by side at one common scale: equal areas are equal sizes.
        double total = 0;
        for (const auto* d : session.ready) total += double(uint64_t(d->tree->node(0).alloc));
        const float gap = 8, usable = r.w - gap * float(session.ready.size() - 1);
        float x = r.x;
        for (uint16_t i = 0; i < session.ready.size(); ++i) {
            const float w = total > 0 ? float(usable * double(uint64_t(session.ready[i]->tree->node(0).alloc)) / total) : usable;
            parts.push_back({{i, 0}, {x, r.y, w, r.h}});
            x += w + gap;
        }
    }
    for (const auto& p : parts) {
        const auto& t = session.tree(p.ref);
        RectF body = p.rect;
        if (zoom_.node == kNoNode && body.w > 40) {
            const std::wstring size = formatSize(t.node(p.ref.node).alloc);
            const std::wstring name = elidePath(t.name(p.ref.node), [&](std::wstring_view n) { return g.measure(std::wstring(n) + L"  " + size, Font::Strong) <= body.w - 4; });
            g.text(name + L"  " + size, {body.x + 2, body.y, body.w - 4, 24}, Font::Strong, th.text);
            body.y += 26;
            body.h -= 26;
        }
        TreemapOptions o;
        o.maxCells = 5000 / parts.size();
        layoutTreemap(t, p.ref.tree, p.ref.node, body, o, cells_);
    }
    for (const auto& c : cells_) {
        const RectF b{c.rect.x, c.rect.y, std::max(0.5f, c.rect.w - 1), std::max(0.5f, c.rect.h - 1)};
        const auto& t = session.tree(c.ref);
        const Node& n = t.node(c.ref.node);
        if (c.folder) {
            g.fill(b, th.dark ? Color{0xFFFFFF, 0.055f} : Color{0x101018, 0.06f}, 3);
            if (b.w > 46 && b.h > 32) g.text(t.name(c.ref.node), {b.x + 5, b.y, b.w - 8, 18}, Font::Small, th.text);
            continue;
        }
        // A folder too small to open takes the colour of its biggest content,
        // fainter than a file.
        const Color base = c.rest ? th.track : (n.flags & kDir) ? categoryColor(biggestCategory(t, c.ref.node)).with(0.45f) : categoryColor(n.category);
        g.fill(b, base, b.w > 8 && b.h > 8 ? 2.f : 0.f);
        if (!c.rest && b.w > 54 && b.h > 20) {
            const bool darkInk = n.category == Category::Archives || (n.flags & kDir);
            const Color ink = (n.flags & kDir) ? th.text : darkInk ? Color{0x0B0B0B} : Color{0xFFFFFF};
            g.text(t.name(c.ref.node), {b.x + 5, b.y + 1, b.w - 8, 18}, Font::Small, ink);
            if (b.h > 38) g.text(formatSize(n.alloc), {b.x + 5, b.y + 17, b.w - 8, 16}, Font::Small, ink.with(0.85f));
        }
    }
}

void App::treemapPane(RectF r) {
    const MapKey wanted{std::round(r.w), std::round(r.h), session.generation, zoom_, ui.theme, language()};
    if (!(wanted == mapKey_) || !mapBitmap_) {
        // The map is drawn once into a bitmap; moving the mouse over it only
        // redraws the highlight.
        mapBitmap_.Reset();
        ID2D1RenderTarget* window = g.target();
        if (SUCCEEDED(window->CreateCompatibleRenderTarget({wanted.w, wanted.h}, &mapBitmap_))) {
            g.setTarget(mapBitmap_.Get());
            mapBitmap_->BeginDraw();
            auto* const notes = std::exchange(g.notes, nullptr);  // the tree next to it says the same
            drawTreemap({0, 0, wanted.w, wanted.h});
            g.notes = notes;
            if (FAILED(mapBitmap_->EndDraw())) mapBitmap_.Reset();
            g.setTarget(window);
        }
        mapKey_ = wanted;
    }
    if (!mapBitmap_) return;
    ComPtr<ID2D1Bitmap> image;
    if (SUCCEEDED(mapBitmap_->GetBitmap(&image)))
        g.target()->DrawBitmap(image.Get(), D2D1_RECT_F{r.x, r.y, r.x + wanted.w, r.y + wanted.h}, 1, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR);

    if (tree_.selected.node != kNoNode)
        for (const auto& c : cells_)
            if (c.ref == tree_.selected && !c.rest) g.stroke({r.x + c.rect.x, r.y + c.rect.y, c.rect.w - 1, c.rect.h - 1}, ui.theme->text, 3, 2);
    if (!ui.hover(r)) return;
    const auto* hit = hitTest(cells_, ui.in.x - r.x, ui.in.y - r.y);
    if (!hit) return;
    g.stroke({r.x + hit->rect.x, r.y + hit->rect.y, hit->rect.w - 1, hit->rect.h - 1}, ui.theme->dark ? Color{0xFFFFFF, 0.9f} : Color{0x000000, 0.8f}, 2, 1.5f);
    const auto& t = session.tree(hit->ref);
    const Node& n = t.node(hit->ref.node);
    if (hit->rest) {
        ui.tooltip(trf(S::RestItems, {t.name(hit->ref.node)}));
    } else {
        std::wstring tip = t.path(hit->ref.node) + L"\n" + formatSize(n.alloc) + L"  \x00B7  " + formatDate(t.newest(hit->ref.node));
        if (!(n.flags & kDir)) tip += std::wstring(L"  \x00B7  ") + tr(categoryName(n.category));
        ui.tooltip(tip);
    }
    if (ui.in.rightClick && !hit->rest) {
        selectInTree(hit->ref);
        nodeMenu(hit->ref);
    }
    const NodeRef ref = hit->ref;
    if (ui.in.doubleClick) zoomTo(t.isDir(ref.node) ? ref : NodeRef{ref.tree, n.parent});
    else if (ui.clickable(idOf("map"), r, false)) selectInTree(ref);
}

}  // namespace dilim
