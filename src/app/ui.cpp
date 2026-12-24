#include "ui.h"

#include <algorithm>
#include <cmath>

namespace atlas {

void Ui::beginFrame(RectF area) {
    window = area;
    enabled = true;
    wantsHand = wantsResize = wantsText = false;
    clips_.clear();
    stops_.clear();
    tip_.clear();
    if (in.pressed) keyboardFocus_ = false;
}

void Ui::endFrame() {
    if (in.key == VK_TAB && !stops_.empty()) {
        const auto it = std::find(stops_.begin(), stops_.end(), focus_);
        const size_t n = stops_.size();
        size_t i = it == stops_.end() ? (in.shift ? n - 1 : 0) : (size_t(it - stops_.begin()) + (in.shift ? n - 1 : 1)) % n;
        focus_ = stops_[i];
        keyboardFocus_ = true;
    }
    if (in.released || !in.down) active_ = 0;
    if (!tip_.empty() && !in.down) {
        const float width = std::min(420.f, g.measure(tip_, Font::Small) + 1);
        const float h = g.paragraph(tip_, 0, 0, width, Font::Small, theme->text, false);
        RectF r{in.x + 14, in.y + 18, width + 20, h + 12};
        if (r.x + r.w > window.w - 6) r.x = std::max(6.f, window.w - 6 - r.w);
        if (r.y + r.h > window.h - 6) r.y = in.y - r.h - 8;
        g.fill({r.x, r.y + 2, r.w, r.h}, {0, 0.18f}, 6);
        g.fill(r, theme->raised, 6);
        g.stroke(r, theme->border, 6);
        g.paragraph(tip_, r.x + 10, r.y + 6, width, Font::Small, theme->text);
    }
}

bool Ui::hover(RectF r) const {
    if (!enabled || !r.contains(in.x, in.y)) return false;
    return std::all_of(clips_.begin(), clips_.end(), [&](const RectF& c) { return c.contains(in.x, in.y); });
}

bool Ui::clickable(Id id, RectF r, bool tabStop) {
    if (!enabled) return false;
    if (tabStop) stops_.push_back(id);
    const bool over = hover(r);
    if (over) wantsHand = true;
    if (over && in.pressed) {
        active_ = id;
        if (tabStop) focus_ = id;
    }
    if (tabStop && focus_ == id && keyboardFocus_) {
        g.stroke({r.x - 2, r.y - 2, r.w + 4, r.h + 4}, theme->accent, 6, 2);
        if (in.key == VK_SPACE || in.key == VK_RETURN) return true;
    }
    return over && in.released && active_ == id;
}

float Ui::buttonWidth(std::wstring_view label, bool withIcon) { return std::ceil(g.measure(label, Font::Strong)) + 28 + (withIcon ? 24 : 0); }

bool Ui::button(Id id, RectF r, std::wstring_view label, ButtonKind kind, wchar_t glyph, bool usable) {
    const bool clicked = usable && clickable(id, r);
    const bool over = usable && hover(r), held = over && active_ == id && in.down;
    Color back = theme->raised, front = theme->text;
    if (kind == ButtonKind::Primary) back = theme->accent, front = theme->onAccent;
    if (kind == ButtonKind::Danger) back = theme->critical, front = {0xFFFFFF};
    if (kind == ButtonKind::Ghost) back = theme->hover.with(0);
    if (!usable) back = theme->track, front = theme->dim;
    g.fill(r, back, 6);
    if (over) g.fill(r, theme->hover.with(held ? 0.16f : 0.09f), 6);
    if (kind == ButtonKind::Normal && usable) g.stroke(r, theme->border, 6);
    if (glyph) {
        const float text = label.empty() ? 0 : g.measure(label, Font::Strong) + 8;
        const float x = r.x + (r.w - text - 16) / 2;
        g.icon(glyph, {x, r.y, 16, r.h}, front);
        g.text(label, {x + 24, r.y, r.x + r.w - x - 24, r.h}, Font::Strong, front);
    } else {
        g.text(label, r, Font::Strong, front, Align::Center);
    }
    return clicked;
}

bool Ui::checkbox(Id id, RectF r, bool checked, bool usable) {
    const bool clicked = usable && clickable(id, r);
    const RectF box{std::round(r.x + (r.w - 18) / 2), std::round(r.y + (r.h - 18) / 2), 18, 18};
    if (checked) {
        g.fill(box, usable ? theme->accent : theme->dim, 4);
        g.icon(icon::Check, box, theme->onAccent, true);
    } else {
        g.fill(box, theme->surface, 4);
        g.stroke(box, usable ? theme->dim : theme->border, 4);
    }
    if (usable && hover(r)) g.fill(box, theme->hover, 4);
    return clicked;
}

bool Ui::radio(Id id, RectF r, std::wstring_view label, bool on) {
    const bool clicked = clickable(id, r);
    g.fill(r, on ? theme->accent.with(theme->dark ? 0.28f : 0.14f) : theme->surface, 6);
    g.stroke(r, on ? theme->accent : theme->border, 6);
    if (hover(r)) g.fill(r, theme->hover, 6);
    g.text(label, r, on ? Font::Strong : Font::Body, theme->text, Align::Center);
    return clicked && !on;
}

bool Ui::dropdown(Id id, RectF r, std::wstring_view label) {
    const bool clicked = clickable(id, r);
    g.fill(r, theme->surface, 6);
    if (hover(r)) g.fill(r, theme->hover, 6);
    g.stroke(r, theme->border, 6);
    g.text(label, {r.x + 10, r.y, r.w - 34, r.h}, Font::Body, theme->text);
    g.icon(icon::Down, {r.x + r.w - 26, r.y, 18, r.h}, theme->dim, true);
    return clicked;
}

bool Ui::textField(Id id, RectF r, std::wstring& v, std::wstring_view hint) {
    if (enabled) stops_.push_back(id);
    if (enabled && hover(r)) wantsText = true;
    if (enabled && in.pressed) {
        if (hover(r)) focus_ = id;
        else if (focus_ == id) focus_ = 0;
    }
    const bool active = enabled && focus_ == id;
    bool changed = false;
    if (active) {
        for (const wchar_t c : in.chars) {
            if (c == 8) {
                if (!v.empty()) v.pop_back(), changed = true;
                if (!v.empty() && v.back() >= 0xD800 && v.back() < 0xDC00) v.pop_back();
            } else if (c == 0x7F) {  // Ctrl+Backspace
                v.clear(), changed = true;
            } else if (c >= 32 && v.size() < 200) {
                v += c, changed = true;
            }
        }
        if (in.key == VK_ESCAPE && !v.empty()) v.clear(), changed = true;
        if (in.ctrl && in.key == 'V' && OpenClipboard(nullptr)) {
            if (const HANDLE h = GetClipboardData(CF_UNICODETEXT))
                if (const auto* p = static_cast<const wchar_t*>(GlobalLock(h))) {
                    for (; *p && v.size() < 200; ++p)
                        if (*p >= 32) v += *p, changed = true;
                    GlobalUnlock(h);
                }
            CloseClipboard();
        }
    }
    g.fill(r, theme->surface, 6);
    g.stroke(r, active ? theme->accent : theme->border, 6, active ? 2.f : 1.f);
    g.icon(icon::Search, {r.x + 8, r.y, 18, r.h}, theme->dim);
    const RectF t{r.x + 34, r.y, r.w - 64, r.h};
    if (v.empty()) g.text(hint, t, Font::Body, theme->dim);
    const float w = g.measure(v, Font::Body);
    g.pushClip(t);
    const float x = t.x - std::max(0.f, w - t.w + 2);  // keep the end visible
    g.text(v, {x, t.y, w + 4, t.h}, Font::Body, theme->text);
    if (active) g.fill({x + w + 1, r.y + 8, 1.2f, r.h - 16}, theme->text);
    g.popClip();
    if (!v.empty() && button(idOf("clear", id), {r.x + r.w - 28, r.y + 3, 24, r.h - 6}, L"", ButtonKind::Ghost)) v.clear(), changed = true;
    if (!v.empty()) g.icon(icon::Close, {r.x + r.w - 28, r.y, 24, r.h}, theme->dim, true);
    return changed;
}

void Ui::chip(float& x, float y, std::wstring_view label, Color dot) {
    const float w = g.measure(label, Font::Small) + 28;
    g.fill({x, y, w, 22}, theme->raised, 11);
    g.circle(x + 12, y + 11, 4, dot);
    g.text(label, {x + 21, y, w - 24, 22}, Font::Small, theme->text);
    x += w + 6;
}
void Ui::card(RectF r) {
    g.fill(r, theme->surface, 8);
    g.stroke(r, theme->border, 8);
}
void Ui::bar(RectF r, double f, Color c) {
    g.fill(r, theme->track, r.h / 2);
    if (f > 0) g.fill({r.x, r.y, std::max(r.h, float(r.w * std::min(1.0, f))), r.h}, c, r.h / 2);
}

float Ui::beginScroll(Id id, RectF r, float content, ScrollState& s) {
    const float range = std::max(0.f, content - r.h);
    if (hover(r)) {
        s.y -= in.wheel;
        in.wheel = 0;
    }
    if (range > 0) {
        const float size = std::max(28.f, r.h * r.h / content), travel = r.h - size;
        const RectF lane{r.x + r.w - 12, r.y, 12, r.h};
        RectF thumb{lane.x + 3, r.y + travel * std::clamp(s.y / range, 0.f, 1.f), 6, size};
        if (hover(lane) && in.pressed) {
            active_ = id;
            grab_ = thumb.contains(thumb.x, in.y) ? in.y - thumb.y : size / 2;
        }
        if (active_ == id && in.down) s.y = (in.y - grab_ - r.y) / travel * range;
        s.y = std::clamp(s.y, 0.f, range);
        thumb.y = r.y + travel * s.y / range;
        const bool hot = hover(lane) || active_ == id;
        g.fill(thumb, theme->dim.with(hot ? 0.8f : 0.4f), 3);
    } else {
        s.y = 0;
    }
    clips_.push_back({r.x, r.y, r.w - (range > 0 ? 12 : 0), r.h});
    g.pushClip(clips_.back());
    return s.y;
}
void Ui::endScroll() {
    g.popClip();
    clips_.pop_back();
}

}  // namespace atlas
