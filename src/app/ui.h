// Small immediate-mode toolkit. A frame is only produced when something
// happened, so an idle window costs no CPU at all.
#pragma once
#include <functional>

#include "gfx.h"

namespace dilim {

using Id = uint32_t;
constexpr Id idOf(std::string_view s, uint64_t n = 0) {
    uint32_t h = 2166136261u;
    for (const char c : s) h = (h ^ static_cast<uint8_t>(c)) * 16777619u;
    for (int i = 0; i < 8; ++i) h = (h ^ ((n >> (8 * i)) & 255)) * 16777619u;
    return h ? h : 1;
}

struct Input {
    float x = -1, y = -1;
    bool down = false, pressed = false, released = false, doubleClick = false, rightClick = false;
    float wheel = 0;
    int key = 0;  // virtual key of a key press
    bool ctrl = false, shift = false;
    std::wstring chars;
    bool hasEvent() const { return pressed || released || rightClick || key || !chars.empty(); }
};

enum class ButtonKind : uint8_t { Normal, Primary, Ghost, Danger };

// What a screen reader is told about the window.
enum class Role : uint8_t { Button, CheckBox, Radio, Tab, Edit, Text };
struct Element {
    Id id = 0;
    Role role = Role::Button;
    RectF rect;
    std::wstring name, value;
    bool on = false, usable = true, focusable = false;
    size_t order = 0;  // texts drawn before it
};

struct ScrollState {
    float y = 0;
};

class Ui {
public:
    Gfx& g;
    const Theme* theme = &lightTheme();
    Input in;
    RectF window;

    explicit Ui(Gfx& gfx) : g(gfx) {}

    void beginFrame(RectF area);
    void endFrame();
    // Actions that open menus or dialogs run after the frame is drawn.
    void defer(std::function<void()> f) { deferred_.push_back(std::move(f)); }
    std::vector<std::function<void()>> takeDeferred() { return std::exchange(deferred_, {}); }

    bool enabled = true;  // false while drawing below a dialog
    void beginDialog();   // from here on only the dialog reacts

    bool describe = false;  // fill `elements` in every frame
    std::vector<Element> elements;
    void activate(Id id) { remote_ = id; }  // as if it was clicked in the next frame
    void write(Id id, std::wstring text) { writeTo_ = id, writeText_ = std::move(text); }
    // Refines the control that was drawn last.
    void mark(Role role, bool on);
    Id focusedId() const { return focus_; }
    bool hover(RectF r) const;
    // Click behaviour including keyboard focus. Returns true when activated.
    bool clickable(Id id, RectF r, bool tabStop = true);

    bool button(Id id, RectF r, std::wstring_view label, ButtonKind kind = ButtonKind::Normal, wchar_t icon = 0, bool usable = true);
    float buttonWidth(std::wstring_view label, bool icon = false);
    bool checkbox(Id id, RectF r, bool checked, bool usable = true);  // true when toggled
    bool radio(Id id, RectF r, std::wstring_view label, bool on);
    bool dropdown(Id id, RectF r, std::wstring_view label);           // true when it should open
    bool textField(Id id, RectF r, std::wstring& value, std::wstring_view hint);
    void chip(float& x, float y, std::wstring_view label, Color dot);
    void card(RectF r);
    void bar(RectF r, double fraction, Color c);

    // Returns the y offset to subtract from content positions.
    float beginScroll(Id id, RectF r, float contentHeight, ScrollState& s);
    void endScroll();

    void tooltip(std::wstring text) { tip_ = std::move(text); }
    void focus(Id id) { focus_ = id; }
    bool focused(Id id) const { return focus_ == id; }
    bool dragging(Id id) const { return active_ == id && in.down; }
    void capture(Id id) { active_ = id; }
    bool wantsHand = false, wantsResize = false, wantsText = false;

private:
    void tell(Id id, Role role, RectF r, bool usable, bool focusable);
    void nameElements();
    std::vector<Gfx::Note> texts_;
    Id remote_ = 0, writeTo_ = 0;
    std::wstring writeText_;
    std::vector<RectF> clips_;
    std::vector<Id> stops_;
    Id active_ = 0, focus_ = 0;
    bool keyboardFocus_ = false;
    float grab_ = 0;
    std::wstring tip_;
    std::vector<std::function<void()>> deferred_;
};

// Segoe Fluent Icons / MDL2 Assets code points
namespace icon {
constexpr wchar_t Home = 0xE80F, Tree = 0xE8FD, Search = 0xE721, Pie = 0xEB05, Broom = 0xEA99, History = 0xE81C, Settings = 0xE713, Drive = 0xEDA2,
                  Folder = 0xE8B7, File = 0xE8A5, Right = 0xE76C, Down = 0xE70D, Check = 0xE73E, Close = 0xE711, Shield = 0xEA18, Cloud = 0xE753,
                  Link = 0xE71B, Lock = 0xE72E, Delete = 0xE74D, Up = 0xE74A, Refresh = 0xE72C, Warning = 0xE7BA, Info = 0xE946, Copy = 0xE8C8,
                  Clock = 0xE823, Game = 0xE7FC, Code = 0xE943, Download = 0xE896, Stack = 0xE8C8, Large = 0xE7B8, Bin = 0xE74D, Open = 0xE8A7, Memory = 0xE950, Driver = 0xE772, Health = 0xE95E, Power = 0xE7E8, Update = 0xE777, Move = 0xE8DE, Save = 0xE74E, Robot = 0xE99A;
}

}  // namespace dilim
