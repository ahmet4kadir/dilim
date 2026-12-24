#include "gfx.h"

#include <algorithm>
#include <stdexcept>

#include "../core/text.h"

namespace dilim {
namespace {
void check(HRESULT hr) {
    if (FAILED(hr)) throw std::runtime_error("Direct2D is not available");
}
D2D1_COLOR_F toD2D(Color c) { return {((c.rgb >> 16) & 255) / 255.f, ((c.rgb >> 8) & 255) / 255.f, (c.rgb & 255) / 255.f, c.a}; }
}  // namespace

// Chart colours: an eight-hue palette checked for colour-blind separation of
// neighbouring slots, stepped separately for each surface.
const Theme& lightTheme() {
    static const Theme t{false,
                         {0xF6F6F7}, {0xFFFFFF}, {0xF0F0F2}, {0x191919, 0.05f}, {0x0B0B0B, 0.10f}, {0x191919}, {0x5F5F64}, {0x2370CD}, {0xFFFFFF}, {0xE7E7EA},
                         {{0x9A9AA0}, {0x257DE0}, {0xF47230}, {0x00B894}, {0xF2A600}, {0xEE7FAC}, {0x008A17}, {0x6A4CE2}, {0xEC4647}},
                         {0x0AAC23}, {0xFBB315}, {0xF18A59}, {0xDC3C3D}, {0x257DE0}, {0xDC3C3D}};
    return t;
}
const Theme& darkTheme() {
    static const Theme t{true,
                         {0x111113}, {0x191919}, {0x242427}, {0xFFFFFF, 0.07f}, {0xFFFFFF, 0.10f}, {0xEFEFEF}, {0xA3A3A8}, {0x338CED}, {0xFFFFFF}, {0x303033},
                         {{0x6E6E75}, {0x338CED}, {0xE76624}, {0x00A888}, {0xD28E05}, {0xE24D8B}, {0x0AAC23}, {0x9887EF}, {0xEB6263}},
                         {0x0AAC23}, {0xFBB315}, {0xF18A59}, {0xDC3C3D}, {0x338CED}, {0xEB6263}};
    return t;
}

Gfx::Gfx() {
    check(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory_.GetAddressOf()));
    check(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(dwrite_.GetAddressOf())));
    ComPtr<IDWriteFontCollection> fonts;
    check(dwrite_->GetSystemFontCollection(&fonts));
    const auto pick = [&](const wchar_t* preferred, const wchar_t* fallback) {
        UINT32 index;
        BOOL found = FALSE;
        return SUCCEEDED(fonts->FindFamilyName(preferred, &index, &found)) && found ? preferred : fallback;
    };
    const wchar_t* ui = pick(L"Segoe UI Variable Text", L"Segoe UI");
    const wchar_t* icons = pick(L"Segoe Fluent Icons", L"Segoe MDL2 Assets");
    const auto make = [&](Font f, const wchar_t* family, float size, DWRITE_FONT_WEIGHT weight) {
        auto& t = formats_[int(f)];
        check(dwrite_->CreateTextFormat(family, nullptr, weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"", &t));
        const DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
        ComPtr<IDWriteInlineObject> dots;
        if (f < Font::Icon && SUCCEEDED(dwrite_->CreateEllipsisTrimmingSign(t.Get(), &dots))) t->SetTrimming(&trim, dots.Get());
    };
    make(Font::Small, ui, 12, DWRITE_FONT_WEIGHT_NORMAL);
    make(Font::Body, ui, 13.5f, DWRITE_FONT_WEIGHT_NORMAL);
    make(Font::Strong, ui, 13.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    make(Font::Title, ui, 20, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    make(Font::Hero, ui, 32, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    make(Font::Icon, icons, 16, DWRITE_FONT_WEIGHT_NORMAL);
    make(Font::IconSmall, icons, 10, DWRITE_FONT_WEIGHT_NORMAL);
}

void Gfx::setTarget(ID2D1RenderTarget* t) {
    target_ = t;
    brush_.Reset();
    if (t) check(t->CreateSolidColorBrush(D2D1_COLOR_F{0, 0, 0, 1}, &brush_));
}

ID2D1SolidColorBrush* Gfx::brush(Color c) {
    brush_->SetColor(toD2D(c));
    return brush_.Get();
}

void Gfx::fill(RectF r, Color c, float radius) {
    if (r.w <= 0 || r.h <= 0) return;
    if (radius > 0) target_->FillRoundedRectangle({dilim::toD2D(r), std::min(radius, r.w / 2), std::min(radius, r.h / 2)}, brush(c));
    else target_->FillRectangle(dilim::toD2D(r), brush(c));
}
void Gfx::stroke(RectF r, Color c, float radius, float width) {
    const auto d = dilim::toD2D(inset(r, width / 2, width / 2));
    if (radius > 0) target_->DrawRoundedRectangle({d, radius, radius}, brush(c), width);
    else target_->DrawRectangle(d, brush(c), width);
}
void Gfx::line(float x1, float y1, float x2, float y2, Color c, float w) { target_->DrawLine({x1, y1}, {x2, y2}, brush(c), w); }
void Gfx::circle(float x, float y, float r, Color c) { target_->FillEllipse({{x, y}, r, r}, brush(c)); }

void Gfx::text(std::wstring_view s, RectF r, Font f, Color c, Align a) {
    if (s.empty() || r.w <= 0) return;
    if (notes && f != Font::Icon && f != Font::IconSmall) note(s, r);
    auto* format = formats_[int(f)].Get();
    format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    format->SetTextAlignment(a == Align::Left ? DWRITE_TEXT_ALIGNMENT_LEADING : a == Align::Right ? DWRITE_TEXT_ALIGNMENT_TRAILING : DWRITE_TEXT_ALIGNMENT_CENTER);
    target_->DrawText(s.data(), static_cast<UINT32>(s.size()), format, dilim::toD2D(r), brush(c), D2D1_DRAW_TEXT_OPTIONS_CLIP);
}
void Gfx::path(std::wstring_view s, RectF r, Font f, Color c) {
    if (notes) note(s, r);  // the whole path, not the shortened one
    auto* const paused = std::exchange(notes, nullptr);
    text(elidePath(s, [&](std::wstring_view x) { return measure(x, f) <= r.w; }), r, f, c);
    notes = paused;
}
float Gfx::paragraph(std::wstring_view s, float x, float y, float width, Font f, Color c, bool draw) {
    auto* format = formats_[int(f)].Get();
    format->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
    format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
    format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    ComPtr<IDWriteTextLayout> layout;
    if (FAILED(dwrite_->CreateTextLayout(s.data(), static_cast<UINT32>(s.size()), format, std::max(1.f, width), 10000, &layout))) return 0;
    if (draw) target_->DrawTextLayout({x, y}, layout.Get(), brush(c));
    DWRITE_TEXT_METRICS m{};
    layout->GetMetrics(&m);
    if (draw && notes) note(s, {x, y, width, m.height});
    return m.height;
}
void Gfx::logo(float x, float y, float size) {
    const float u = size / 256;
    const auto part = [&](float l, float t, float r, float b, Color c) { fill({x + l * u, y + t * u, (r - l) * u, (b - t) * u}, c); };
    const Color tile{0x1F2A49};
    fill({x, y, size, size}, tile, 56 * u);
    ComPtr<ID2D1EllipseGeometry> disk;
    if (FAILED(factory_->CreateEllipseGeometry({{x + 128 * u, y + 128 * u}, 98 * u, 98 * u}, &disk))) return;
    D2D1_LAYER_PARAMETERS clip = D2D1::LayerParameters(D2D1::InfiniteRect(), disk.Get());
    target_->PushLayer(clip, nullptr);
    part(20, 20, 121, 236, {0x4C95FA});
    part(135, 20, 236, 131, {0xFB8550});
    part(135, 145, 178, 236, {0x2ECFA0});
    part(192, 145, 236, 236, {0xFBC53D});
    target_->PopLayer();
    circle(x + 128 * u, y + 128 * u, 29 * u, tile);
}
void Gfx::icon(wchar_t g, RectF r, Color c, bool tiny) { text({&g, 1}, r, tiny ? Font::IconSmall : Font::Icon, c, Align::Center); }

float Gfx::measure(std::wstring_view s, Font f) {
    auto* format = formats_[int(f)].Get();
    format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    ComPtr<IDWriteTextLayout> layout;
    if (FAILED(dwrite_->CreateTextLayout(s.data(), static_cast<UINT32>(s.size()), format, 10000, 100, &layout))) return 0;
    DWRITE_TEXT_METRICS m{};
    layout->GetMetrics(&m);
    return m.widthIncludingTrailingWhitespace;
}
void Gfx::note(std::wstring_view s, RectF r) {
    for (const auto& c : clips_) r = intersect(r, c);
    if (r.w > 0 && r.h > 0) notes->push_back({std::wstring(s), r});
}
void Gfx::pushClip(RectF r) {
    clips_.push_back(r);
    target_->PushAxisAlignedClip(dilim::toD2D(r), D2D1_ANTIALIAS_MODE_ALIASED);
}
void Gfx::popClip() {
    clips_.pop_back();
    target_->PopAxisAlignedClip();
}

}  // namespace dilim
