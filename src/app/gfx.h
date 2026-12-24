// Thin drawing layer over Direct2D and DirectWrite.
#pragma once
#include "../core/common.h"
#include "../core/treemap.h"

#include <algorithm>

#include <d2d1.h>
#include <d2d1helper.h>
#include <dwrite.h>
#include <wrl/client.h>

namespace dilim {

using Microsoft::WRL::ComPtr;

struct Color {
    uint32_t rgb = 0;
    float a = 1;
    Color with(float alpha) const { return {rgb, alpha}; }
};

struct Theme {
    bool dark;
    Color page, surface, raised, hover, border, text, dim, accent, onAccent, track;
    Color series[kCategoryCount];  // indexed by Category
    Color good, warning, serious, critical;
    Color shrink, grow;  // diverging pair for changes
};
const Theme& lightTheme();
const Theme& darkTheme();

enum class Font : uint8_t { Small, Body, Strong, Title, Hero, Icon, IconSmall, Count };
enum class Align : uint8_t { Left, Center, Right };

class Gfx {
public:
    Gfx();
    ID2D1Factory* factory() const { return factory_.Get(); }

    // Everything below needs a target; the caller owns BeginDraw/EndDraw.
    void setTarget(ID2D1RenderTarget* target);
    ID2D1RenderTarget* target() const { return target_; }

    void fill(RectF r, Color c, float radius = 0);
    void stroke(RectF r, Color c, float radius = 0, float width = 1);
    void line(float x1, float y1, float x2, float y2, Color c, float width = 1);
    void circle(float x, float y, float radius, Color c);
    // One line, vertically centred, shortened with an ellipsis.
    void text(std::wstring_view s, RectF r, Font f, Color c, Align a = Align::Left);
    // A path on one line, shortened in the middle.
    void path(std::wstring_view s, RectF r, Font f, Color c);
    // Wrapped text; returns the height used.
    float paragraph(std::wstring_view s, float x, float y, float width, Font f, Color c, bool draw = true);
    // The app icon as vectors, sharp at any scale. Same drawing as docs/logo.svg.
    void logo(float x, float y, float size);
    void icon(wchar_t glyph, RectF r, Color c, bool tiny = false);
    float measure(std::wstring_view s, Font f);
    void pushClip(RectF r);
    void popClip();

    // While set, every drawn text is also noted here, for screen readers.
    struct Note {
        std::wstring text;
        RectF rect;  // the visible part
    };
    std::vector<Note>* notes = nullptr;

private:
    void note(std::wstring_view s, RectF r);
    std::vector<RectF> clips_;
    ID2D1SolidColorBrush* brush(Color c);
    ComPtr<ID2D1Factory> factory_;
    ComPtr<IDWriteFactory> dwrite_;
    ComPtr<IDWriteTextFormat> formats_[static_cast<int>(Font::Count)];
    ID2D1RenderTarget* target_ = nullptr;
    ComPtr<ID2D1SolidColorBrush> brush_;
};

inline RectF inset(RectF r, float x, float y) { return {r.x + x, r.y + y, r.w - 2 * x, r.h - 2 * y}; }
inline RectF intersect(RectF a, RectF b) {
    const float x = std::max(a.x, b.x), y = std::max(a.y, b.y);
    return {x, y, std::min(a.x + a.w, b.x + b.w) - x, std::min(a.y + a.h, b.y + b.h) - y};
}
inline D2D1_RECT_F toD2D(RectF r) { return {r.x, r.y, r.x + r.w, r.y + r.h}; }

}  // namespace dilim
