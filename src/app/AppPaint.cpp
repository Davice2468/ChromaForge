#include "App.h"
#include <cstdio>
#include <propidl.h>
#include <gdiplus.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <cwchar>

namespace cf {
namespace {

const COLORREF kBg      = RGB(14, 15, 18);
const COLORREF kBg1     = RGB(20, 22, 27);
const COLORREF kBg2     = RGB(27, 30, 36);
const COLORREF kBg3     = RGB(36, 40, 47);
const COLORREF kLine    = RGB(41, 45, 53);
const COLORREF kLine2   = RGB(58, 63, 74);
const COLORREF kText    = RGB(228, 231, 237);
const COLORREF kDim     = RGB(150, 157, 169);
const COLORREF kDim2    = RGB(104, 111, 123);
const COLORREF kAccent  = RGB(86, 151, 221);
const COLORREF kAccent2 = RGB(111, 180, 232);
const COLORREF kRed     = RGB(226, 98, 88);
const COLORREF kGreen   = RGB(120, 196, 130);
const COLORREF kWhite   = RGB(255, 255, 255);
// Picture area of an effect tile; darker than the card so photos sit in it.
const COLORREF kScreen  = RGB(11, 12, 15);

COLORREF mixColor(COLORREF a, COLORREF b, float t) {
    t = clampf(t, 0.0f, 1.0f);
    int r = int(GetRValue(a) + (GetRValue(b) - GetRValue(a)) * t);
    int g = int(GetGValue(a) + (GetGValue(b) - GetGValue(a)) * t);
    int bl = int(GetBValue(a) + (GetBValue(b) - GetBValue(a)) * t);
    return RGB(r, g, bl);
}

std::wstring widen(const std::string& s) {
    return std::wstring(s.begin(), s.end());
}

std::wstring upperAscii(const std::wstring& s) {
    std::wstring o = s;
    for (auto& c : o) c = wchar_t(std::towupper(c));
    return o;
}

bool inRect(const RECT& r, int x, int y) {
    return x >= r.left && x < r.right && y >= r.top && y < r.bottom;
}

HFONT selectFont(HDC dc, HFONT f) { return HFONT(SelectObject(dc, f)); }

void restoreFont(HDC dc, HFONT old) { SelectObject(dc, old); }

// Icon shapes for the effect tiles. Everything is drawn procedurally so the
// artwork is original - no bitmaps are copied from other products.
enum class Glyph {
    Sun, TempSplit, Contrast, Invert, SoftCurve, SCurve, ThreeWheels, ThreeBars,
    Gradient, Swatch, Droplet, Sparkle, Glow, Ring, Rays, Ripple, Streak, Bars,
    Grain, Grid, Speckle, Aperture, Prism, RgbSplit, Star, Vignette, Haze, LensGrid
};

Glyph glyphFor(const std::string& id) {
    struct Entry { const char* id; Glyph glyph; };
    static const Entry table[] = {
        {"cf.exposure", Glyph::Sun},
        {"cf.temperature_tint", Glyph::TempSplit},
        {"cf.black_crush", Glyph::Contrast},
        {"cf.highlight_rolloff", Glyph::SoftCurve},
        {"cf.soft_clip", Glyph::SoftCurve},
        {"cf.curves", Glyph::SCurve},
        {"cf.color_remap", Glyph::Gradient},
        {"cf.color_reversal", Glyph::Invert},
        {"cf.bleach_bypass", Glyph::Contrast},
        {"cf.cinematic_balance", Glyph::ThreeWheels},
        {"cf.pop", Glyph::Contrast},
        {"cf.dodge_burn", Glyph::Sun},
        {"cf.color_filter", Glyph::Swatch},
        {"cf.gradient", Glyph::Gradient},
        {"cf.three_strip", Glyph::ThreeBars},
        {"cf.three_way", Glyph::ThreeWheels},
        {"cf.lift_gamma_gain", Glyph::ThreeWheels},
        {"cf.intelligent_vibrance", Glyph::Droplet},
        {"cf.ranged_saturation", Glyph::Droplet},
        {"cf.shadow_recovery", Glyph::Droplet},
        {"cf.sharpen", Glyph::Sparkle},
        {"cf.clarity", Glyph::Sparkle},
        {"cf.edge_blur", Glyph::Ripple},
        {"cf.radial_blur", Glyph::Rays},
        {"cf.zoom_blur", Glyph::Rays},
        {"cf.bloom", Glyph::Glow},
        {"cf.halation", Glyph::Ring},
        {"cf.lens_flare", Glyph::Ring},
        {"cf.light_rays", Glyph::Rays},
        {"cf.lightflex", Glyph::Streak},
        {"cf.deflare", Glyph::Ring},
        {"cf.atmospheric_haze", Glyph::Haze},
        {"cf.diffusion", Glyph::Glow},
        {"cf.film_grain", Glyph::Grain},
        {"cf.dither", Glyph::Grid},
        {"cf.camera_dirt", Glyph::Speckle},
        {"cf.cinematic_bars", Glyph::Bars},
        {"cf.lens_distortion", Glyph::LensGrid},
        {"cf.lens_breathing", Glyph::Aperture},
        {"cf.anamorphic_streaks", Glyph::Streak},
        {"cf.star_filter", Glyph::Star},
        {"cf.prism", Glyph::Prism},
        {"cf.rgb_split", Glyph::RgbSplit},
        {"cf.vignette", Glyph::Vignette},
    };
    for (const auto& e : table)
        if (id == e.id) return e.glyph;
    return Glyph::Contrast;
}

} // namespace

std::wstring App::tr(const std::wstring& text) const { return text; }

void App::drawText(HDC dc, const std::wstring& text, RECT r, COLORREF color, HFONT font,
                   UINT flags, bool translate) const {
    if (text.empty()) return;
    HFONT old = selectFont(dc, font ? font : fBody_);
    int oldMode = SetBkMode(dc, TRANSPARENT);
    COLORREF oldColor = SetTextColor(dc, color);
    std::wstring rendered = translate ? tr(text) : text;
    DrawTextW(dc, rendered.c_str(), int(rendered.size()), &r, flags | DT_NOPREFIX);
    SetTextColor(dc, oldColor);
    SetBkMode(dc, oldMode);
    restoreFont(dc, old);
}

void App::clipRoundRect(HDC dc, RECT r, int radius) const {
    // Clipping regions are device coordinates, but the paint buffer is shifted by
    // the viewport origin, so the rect has to be moved into device space first.
    // Without this the tile clip slid by the update-rect offset while scrolling.
    POINT vp{0, 0};
    POINT wo{0, 0};
    GetViewportOrgEx(dc, &vp);
    GetWindowOrgEx(dc, &wo);
    const int dx = wo.x - vp.x;
    const int dy = wo.y - vp.y;
    HRGN rgn = CreateRoundRectRgn(r.left - dx, r.top - dy, r.right - dx, r.bottom - dy,
                                  radius * 2, radius * 2);
    // RGN_AND keeps the caller's clip (the library list, the chain strip): plain
    // SelectClipRgn would replace it and let a tile paint past its panel.
    ExtSelectClipRgn(dc, rgn, RGN_AND);
    DeleteObject(rgn);
}

void App::fillRound(HDC dc, RECT r, int radius, COLORREF fill, COLORREF border) const {
    static ULONG_PTR token = [] { ULONG_PTR t = 0; Gdiplus::GdiplusStartupInput input; Gdiplus::GdiplusStartup(&t, &input, nullptr); return t; }();
    if (!token || r.right <= r.left || r.bottom <= r.top) return;
    Gdiplus::Graphics g(dc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    const float x = float(r.left) + 0.5f, y = float(r.top) + 0.5f;
    const float w = float(r.right-r.left)-1.0f, h = float(r.bottom-r.top)-1.0f;
    const float d = std::min(float(radius*2), std::min(w, h));
    if (w <= 0 || h <= 0 || d <= 0) return;
    Gdiplus::GraphicsPath path;
    path.AddArc(x, y, d, d, 180, 90); path.AddArc(x+w-d, y, d, d, 270, 90);
    path.AddArc(x+w-d, y+h-d, d, d, 0, 90); path.AddArc(x, y+h-d, d, d, 90, 90);
    path.CloseFigure();
    Gdiplus::SolidBrush brush(Gdiplus::Color(255, GetRValue(fill), GetGValue(fill), GetBValue(fill)));
    Gdiplus::Pen pen(Gdiplus::Color(255, GetRValue(border), GetGValue(border), GetBValue(border)), 1.0f);
    g.FillPath(&brush, &path); g.DrawPath(&pen, &path);
}

void App::drawCheck(HDC dc, RECT r, bool on, bool hover) {
    COLORREF border = on ? kAccent : (hover ? kLine2 : kLine);
    fillRound(dc, r, S(4), on ? mixColor(kBg2, kAccent, 0.22f) : kBg2, border);
    if (on) {
        HPEN pen = CreatePen(PS_SOLID, tmax(2, S(2)), kAccent);
        HGDIOBJ op = SelectObject(dc, pen);
        int cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
        int s = (r.right - r.left) / 3;
        MoveToEx(dc, cx - s, cy, nullptr);
        LineTo(dc, cx - s / 3, cy + s);
        LineTo(dc, cx + s + s / 2, cy - s);
        SelectObject(dc, op);
        DeleteObject(pen);
    }
}

void App::drawButton(HDC dc, RECT r, const std::wstring& label, bool primary, bool hover,
                     bool active, bool enabled) {
    COLORREF fill;
    COLORREF border;
    COLORREF text;
    if (!enabled) {
        fill = kBg1;
        border = kLine;
        text = kDim2;
    } else if (primary) {
        fill = hover ? mixColor(kAccent, kWhite, 0.15f) : kAccent;
        border = fill;
        text = RGB(10, 22, 38);
    } else if (active) {
        fill = mixColor(kBg2, kAccent, 0.18f);
        border = kAccent;
        text = kAccent;
    } else {
        fill = hover ? kBg3 : kBg2;
        border = hover ? kLine2 : kLine;
        text = kText;
    }
    fillRound(dc, r, S(7), fill, border);
    drawText(dc, label, r, text, fBold_, DT_CENTER | DT_SINGLELINE | DT_VCENTER);
}

void App::drawSlider(HDC dc, RECT r, float t, COLORREF fill, bool hover, bool disabled) {
    t = clampf(t, 0.0f, 1.0f);
    // The track is inset by the knob radius, so the knob stays fully visible at
    // 0 % and 100 % instead of being clipped away at the panel edge.
    const int inset = sliderInset();
    int left = r.left + inset;
    int right = r.right - inset;
    if (right - left < S(8)) {
        left = r.left;
        right = tmax(r.left + S(8), r.right);
    }
    int midY = (r.top + r.bottom) / 2;
    int trackH = tmax(4, S(6));
    RECT track{left, midY - trackH / 2, right, midY - trackH / 2 + trackH};
    fillRound(dc, track, trackH / 2 + 1, disabled ? kBg3 : kLine, kLine);
    int cx = left + int((right - left) * t);
    RECT active{track.left, track.top, cx, track.bottom};
    if (active.right - active.left >= 2)
        fillRound(dc, active, trackH / 2 + 1, disabled ? kDim2 : fill, disabled ? kDim2 : fill);
    int knob = hover ? S(20) : S(16);
    COLORREF knobColor = disabled ? kDim2 : (hover ? kWhite : fill);
    Gdiplus::Graphics g(dc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    Gdiplus::SolidBrush brush(Gdiplus::Color(255, GetRValue(knobColor), GetGValue(knobColor), GetBValue(knobColor)));
    Gdiplus::Pen pen(Gdiplus::Color(255,12,13,16), float(tmax(1,S(2))));
    g.FillEllipse(&brush, cx-knob/2, midY-knob/2, knob, knob);
    g.DrawEllipse(&pen, cx-knob/2, midY-knob/2, knob, knob);
}

// Circular reset arrow: an open ring with a filled arrow head, drawn from the
// same geometry at any button size so it stays crisp and readable.
void App::drawResetGlyph(HDC dc, RECT r, bool hover) const {
    const int cx = (r.left + r.right) / 2;
    const int cy = (r.top + r.bottom) / 2;
    const int rad = tmax(5, tmin(r.right - r.left, r.bottom - r.top) / 2 - S(3));
    const COLORREF col = hover ? kAccent : kDim;

    Gdiplus::Graphics g(dc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    Gdiplus::Color color(255, GetRValue(col), GetGValue(col), GetBValue(col));
    Gdiplus::Pen pen(color, float(tmax(2,S(2))));
    pen.SetStartCap(Gdiplus::LineCapRound); pen.SetEndCap(Gdiplus::LineCapRound);
    g.DrawArc(&pen, cx-rad, cy-rad, rad*2, rad*2, 45.0f, 275.0f);
    Gdiplus::PointF tri[3] = {{float(cx-rad*0.85f),float(cy-rad*0.92f)},
                              {float(cx-rad*0.18f),float(cy-rad*0.91f)},
                              {float(cx-rad*0.64f),float(cy-rad*0.36f)}};
    Gdiplus::SolidBrush brush(color); g.FillPolygon(&brush, tri, 3);
}

void App::resetButton(HDC dc, RECT r, int target, int paramIndex) {
    bool hover = inRect(r, hotX_, hotY_);
    if (hover) fillRound(dc, r, S(5), mixColor(kBg2, kAccent, 0.16f), kLine2);
    drawResetGlyph(dc, r, hover);
    hits_.push_back({r, HitKind::Reset, target, paramIndex});
}

std::wstring App::formatValue(const ParamDef& pd, const ParamValue& pv) const {
    wchar_t buf[64];
    if (pd.type == ParamType::Int || pd.type == ParamType::Seed) {
        std::swprintf(buf, 64, L"%d", pv.i);
        return buf;
    }
    if (pd.type == ParamType::Choice) {
        int i = tmax(0, tmin(int(pd.choices.size()) - 1, pv.i));
        return pd.choices.empty() ? L"" : widen(pd.choices[size_t(i)]);
    }
    float range = pd.maxValue - pd.minValue;
    int prec = range > 50.0f ? 1 : (range > 5.0f ? 2 : 3);
    std::swprintf(buf, 64, L"%.*f", prec, double(pv.f));
    std::wstring s = buf;
    if (s.find(L'.') != std::wstring::npos) {
        while (!s.empty() && s.back() == L'0') s.pop_back();
        if (!s.empty() && s.back() == L'.') s.pop_back();
    }
    if (s == L"-0") s = L"0";
    return s;
}

void App::paint(HDC dc, int width, int height) {
    width_ = width;
    height_ = height;
    hits_.clear();

    HBRUSH bgBrush = CreateSolidBrush(kBg);
    RECT full{0, 0, width, height};
    FillRect(dc, &full, bgBrush);
    DeleteObject(bgBrush);

    Layout L = layout();
    paintTop(dc, L);
    paintToolbar(dc, L);
    paintLibrary(dc, L);
    paintPreview(dc, L);
    paintParams(dc, L);
    paintChain(dc, L);
    paintStatus(dc, L);
    paintPopup(dc, width, height);
}

// ------------------------------------------------------------------ Top bar
void App::paintTop(HDC dc, const Layout& L) {
    HBRUSH bg = CreateSolidBrush(kBg1);
    FillRect(dc, &L.top, bg);
    DeleteObject(bg);
    RECT line{0, L.top.bottom - 1, L.top.right, L.top.bottom};
    HBRUSH lb = CreateSolidBrush(kLine);
    FillRect(dc, &line, lb);
    DeleteObject(lb);

    int x = S(18);
    int cy = (L.top.top + L.top.bottom) / 2;
    SIZE sz{};
    HFONT old = selectFont(dc, fTitle_);
    GetTextExtentPoint32W(dc, L"CHROMA", 6, &sz);
    RECT t1{x, L.top.top, x + sz.cx, L.top.bottom};
    drawText(dc, L"CHROMA", t1, kText, fTitle_, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    RECT t2{x + sz.cx, L.top.top, x + sz.cx + S(140), L.top.bottom};
    drawText(dc, L"FORGE", t2, kAccent, fTitle_, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    restoreFont(dc, old);

    struct Btn { const wchar_t* label; HitKind kind; int w; bool primary; };
    Btn btns[4];
    btns[0] = {L"Open Image", HitKind::ButtonOpen, 118, false};
    btns[1] = {L"Save Image", HitKind::ButtonSave, 112, false};
    btns[2] = {L"Revert", HitKind::ButtonRevert, 88, false};
    btns[3] = {L"Apply", HitKind::ButtonApply, 100, true};
    if (embedded_) {
        btns[0] = {L"Reload Frame", HitKind::ButtonOpen, 134, false};
        btns[1] = {L"", HitKind::ButtonSave, 0, false};
        btns[2] = {L"Cancel", HitKind::ButtonRevert, 98, false};
        btns[3] = {L"Apply", HitKind::ButtonApply, 100, true};
    }
    int right = L.top.right - S(16);
    int y = cy - S(17);
    auto place = [&](int w, RECT& r) {
        r = RECT{right - S(w), y, right, y + S(34)};
        right -= S(w) + S(8);
    };
    RECT r{};
    place(btns[3].w, r);
    hits_.push_back({r, btns[3].kind, 0, 0});
    drawButton(dc, r, btns[3].label, true, inRect(r, hotX_, hotY_), false);
    place(btns[2].w, r); hits_.push_back({r, btns[2].kind, 0, 0});
    drawButton(dc, r, btns[2].label, false, inRect(r, hotX_, hotY_));
    place(btns[1].w, r);
    if (btns[1].w > 0) {
        hits_.push_back({r, btns[1].kind, 0, 0});
        drawButton(dc, r, btns[1].label, false, inRect(r, hotX_, hotY_));
    }
    place(btns[0].w, r); hits_.push_back({r, btns[0].kind, 0, 0});
    drawButton(dc, r, btns[0].label, false, inRect(r, hotX_, hotY_));

    if (!embedded_) {
        RECT lp{right - S(128), y, right, y + S(34)};
        hits_.push_back({lp, HitKind::ButtonSavePreset, 0, 0});
        drawButton(dc, lp, L"Save Preset", false, inRect(lp, hotX_, hotY_));
        right -= S(128) + S(8);
        RECT lpl{right - S(120), y, right, y + S(34)};
        hits_.push_back({lpl, HitKind::ButtonLoadPreset, 0, 0});
        drawButton(dc, lpl, L"Load Preset", false, inRect(lpl, hotX_, hotY_));
    }
}

// ------------------------------------------------------------------ Toolbar
void App::paintToolbar(HDC dc, const Layout& L) {
    HBRUSH bg = CreateSolidBrush(kBg);
    FillRect(dc, &L.toolbar, bg);
    DeleteObject(bg);
    RECT line{0, L.toolbar.bottom - 1, L.toolbar.right, L.toolbar.bottom};
    HBRUSH lb = CreateSolidBrush(kLine);
    FillRect(dc, &line, lb);
    DeleteObject(lb);

    int y = L.toolbar.top + S(9);
    int h = S(30);
    int x = S(16);
    bool bypass = chain_.bypass || spaceBypass_;
    RECT rb{x, y, x + S(112), y + h};
    // Flat chips: the state is carried by the outline and the label, not by a
    // tinted fill, so the toolbar stays calm.
    fillRound(dc, rb, S(6), kBg1, bypass ? kRed : kLine);
    drawText(dc, L"BYPASS", rb, bypass ? kRed : kDim, fBold_,
             DT_CENTER | DT_SINGLELINE | DT_VCENTER);
    hits_.push_back({rb, HitKind::ToggleBypass, 0, 0});
    x = rb.right + S(8);

    RECT rc{x, y, x + S(132), y + h};
    fillRound(dc, rc, S(6), kBg1, compare_ ? kAccent2 : kLine);
    drawText(dc, L"COMPARE A/B", rc, compare_ ? kAccent2 : kDim, fBold_,
             DT_CENTER | DT_SINGLELINE | DT_VCENTER);
    hits_.push_back({rc, HitKind::ToggleCompare, 0, 0});
    RECT orient{rc.right + S(5), y, rc.right + S(65), y + h};
    fillRound(dc, orient, S(5), kBg1, compare_ ? kLine2 : kLine);
    drawText(dc, compareHorizontal_ ? L"TOP / BTM" : L"L / R", orient, kDim, fTiny_, DT_CENTER | DT_SINGLELINE | DT_VCENTER);
    hits_.push_back({orient, HitKind::CompareOrientation, 0, 0});
    x = orient.right + S(12);

    RECT lbl{x, y, x + S(94), y + h};
    drawText(dc, L"GLOBAL MIX", lbl, kDim2, fTiny_,
             DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    RECT slider{x + S(96), y, x + S(96) + S(170), y + h};
    bool hot = inRect(slider, hotX_, hotY_) || (drag_ == Drag::Param && dragParam_ == -1);
    drawSlider(dc, slider, chain_.globalMix, kAccent, hot);
    RECT val{x + S(274), y, x + S(320), y + h};
    wchar_t buf[32];
    std::swprintf(buf, 32, L"%d%%", int(std::lround(chain_.globalMix * 100.0f)));
    drawText(dc, buf, val, kText, fBold_, DT_RIGHT | DT_SINGLELINE | DT_VCENTER);
    RECT mixHit{slider.left, slider.top - S(4), slider.right, slider.bottom + S(4)};
    hits_.push_back({mixHit, HitKind::GlobalMix, 0, 0});

    RECT sc{x + S(330), y, x + S(418), y + h};
    fillRound(dc,sc,S(5),kBg1,showScopes_ ? kAccent : kLine);
    drawText(dc,L"SCOPES",sc,showScopes_ ? kAccent : kDim,fTiny_,DT_CENTER|DT_SINGLELINE|DT_VCENTER);
    hits_.push_back({sc,HitKind::ScopesToggle,0,0});
    RECT info{sc.right + S(10), y, L.toolbar.right - S(16), y + h};
    wchar_t pv[160];
    if (embedded_ && !depthLabel_.empty()) {
        std::swprintf(pv, 160, L"PREVIEW %d x %d   |   %s   |   CPU   |   %.1f ms",
                      proxyW_, proxyH_, depthLabel_.c_str(), lastStats_.elapsedMs);
    } else {
        std::swprintf(pv, 160, L"PREVIEW %d x %d   |   CPU   |   %.1f ms",
                      proxyW_, proxyH_, lastStats_.elapsedMs);
    }
    if (info.right > info.left) drawText(dc, pv, info, kDim2, fSmall_, DT_RIGHT | DT_SINGLELINE | DT_VCENTER);
}

namespace {

// Library tile artwork, inspired by the look of Magic Bullet Looks: a dark
// "screen" with a muted colour wash, a light abstract motif and the effect
// name underneath. Everything is drawn procedurally, nothing is copied.
struct TileArt {
    const char* id;
    Glyph glyph;
    COLORREF color;
};

const TileArt kTileArt[] = {
    {"cf.exposure",             Glyph::Sun,         RGB(226, 158, 62)},
    {"cf.temperature_tint",     Glyph::TempSplit,   RGB(219, 116, 82)},
    {"cf.black_crush",          Glyph::Contrast,    RGB(70, 78, 92)},
    {"cf.highlight_rolloff",    Glyph::SoftCurve,   RGB(138, 148, 164)},
    {"cf.soft_clip",            Glyph::SoftCurve,   RGB(124, 135, 152)},
    {"cf.curves",               Glyph::SCurve,      RGB(206, 184, 118)},
    {"cf.color_remap",          Glyph::Gradient,    RGB(168, 124, 208)},
    {"cf.color_reversal",       Glyph::Invert,      RGB(110, 118, 130)},
    {"cf.bleach_bypass",        Glyph::Contrast,    RGB(192, 186, 170)},
    {"cf.cinematic_balance",    Glyph::ThreeWheels, RGB(72, 152, 188)},
    {"cf.pop",                  Glyph::Contrast,    RGB(216, 84, 46)},
    {"cf.dodge_burn",           Glyph::Sun,         RGB(214, 166, 88)},
    {"cf.color_filter",         Glyph::Swatch,      RGB(114, 196, 172)},
    {"cf.gradient",             Glyph::Gradient,    RGB(150, 124, 226)},
    {"cf.three_strip",          Glyph::ThreeBars,   RGB(46, 108, 104)},
    {"cf.three_way",            Glyph::ThreeWheels, RGB(66, 146, 182)},
    {"cf.lift_gamma_gain",      Glyph::ThreeWheels, RGB(84, 132, 224)},
    {"cf.intelligent_vibrance", Glyph::Droplet,     RGB(44, 178, 112)},
    {"cf.ranged_saturation",    Glyph::Droplet,     RGB(40, 152, 98)},
    {"cf.shadow_recovery",      Glyph::Droplet,     RGB(58, 118, 156)},
    {"cf.sharpen",              Glyph::Sparkle,     RGB(210, 214, 222)},
    {"cf.clarity",              Glyph::Sparkle,     RGB(186, 192, 204)},
    {"cf.edge_blur",            Glyph::Ripple,      RGB(104, 116, 154)},
    {"cf.radial_blur",          Glyph::Rays,        RGB(132, 104, 198)},
    {"cf.zoom_blur",            Glyph::Rays,        RGB(112, 88, 180)},
    {"cf.bloom",                Glyph::Glow,        RGB(226, 176, 66)},
    {"cf.halation",             Glyph::Ring,        RGB(210, 104, 58)},
    {"cf.light_rays",           Glyph::Rays,        RGB(222, 156, 52)},
    {"cf.lightflex",            Glyph::Streak,      RGB(80, 180, 216)},
    {"cf.lens_flare",           Glyph::Ring,        RGB(124, 160, 214)},
    {"cf.deflare",              Glyph::Ring,        RGB(128, 196, 228)},
    {"cf.atmospheric_haze",     Glyph::Haze,        RGB(138, 158, 186)},
    {"cf.diffusion",            Glyph::Glow,        RGB(202, 172, 226)},
    {"cf.film_grain",           Glyph::Grain,       RGB(158, 158, 158)},
    {"cf.dither",               Glyph::Grid,        RGB(146, 154, 168)},
    {"cf.camera_dirt",          Glyph::Speckle,     RGB(130, 114, 98)},
    {"cf.cinematic_bars",       Glyph::Bars,        RGB(64, 70, 82)},
    {"cf.lens_distortion",      Glyph::LensGrid,    RGB(86, 100, 130)},
    {"cf.lens_breathing",       Glyph::Aperture,    RGB(70, 84, 114)},
    {"cf.anamorphic_streaks",   Glyph::Streak,      RGB(56, 158, 230)},
    {"cf.star_filter",          Glyph::Star,        RGB(230, 200, 70)},
    {"cf.prism",                Glyph::Prism,       RGB(174, 132, 222)},
    {"cf.rgb_split",            Glyph::RgbSplit,    RGB(212, 88, 88)},
    {"cf.vignette",             Glyph::Vignette,    RGB(52, 58, 70)},
};

const TileArt& artFor(const std::string& id) {
    static const TileArt fallback{"", Glyph::Contrast, RGB(92, 100, 116)};
    for (const auto& a : kTileArt)
        if (id == a.id) return a;
    return fallback;
}

std::vector<std::string> collectCategories(const std::vector<EffectDefinition>& all) {
    std::vector<std::string> cats;
    for (const auto& d : all) {
        bool found = false;
        for (const auto& c : cats)
            if (c == d.category) { found = true; break; }
        if (!found) cats.push_back(d.category);
    }
    return cats;
}

// Short, stable button label for a category: its first word in capitals.
std::wstring categoryLabel(const std::string& category) {
    std::wstring w = widen(category);
    size_t sp = w.find(L' ');
    if (sp != std::wstring::npos && sp > 0) w = w.substr(0, sp);
    return upperAscii(w);
}

} // namespace

template <class Scale>
void drawGlyphShape(HDC dc, RECT r, Glyph glyph, COLORREF tint, Scale S, int stroke = 0);

void App::drawEffectIcon(HDC dc, RECT r, const std::string& defId, COLORREF tint) const {
    drawGlyphShape(dc, r, glyphFor(defId), tint, [this](int v) { return S(v); });
}

void App::tileMetrics(int& tileW, int& tileH) const {
    // One tile size for the library grid and the chain cards.
    tileW = tmax(S(104), (layout().libraryList.right - layout().libraryList.left - S(16) -
                          S(10)) / 2);
    tileH = S(150);
}

void App::drawEffectTile(HDC dc, RECT tile, const EffectInstance* inst, const std::string& defId,
                         const std::wstring& name, bool selected, bool hover) const {
    const int radius = S(6);
    const int band = tileBandH();

    // Flat card. The picture sits between two equally thick dark bands: the top
    // one carries the chain buttons, the bottom one the effect name.
    fillRound(dc, tile, radius, kBg2, kBg2);

    RECT art{tile.left + 1, tile.top + band, tile.right - 1, tile.bottom - tileNameBandH()};
    if (art.bottom - art.top < S(16)) art.bottom = art.top + S(16);
    const int aw = tmax(1, int(art.right - art.left));
    const int ah = tmax(1, int(art.bottom - art.top));

    const int old = SaveDC(dc);
    clipRoundRect(dc, tile, radius);
    HBITMAP bmp = effectThumb(inst, defId, aw, ah);
    if (bmp) {
        HDC mem = CreateCompatibleDC(dc);
        HGDIOBJ ob = SelectObject(mem, bmp);
        BitBlt(dc, art.left, art.top, aw, ah, mem, 0, 0, SRCCOPY);
        SelectObject(mem, ob);
        DeleteDC(mem);
    } else {
        HBRUSH sb = CreateSolidBrush(kScreen);
        RECT r = art;
        FillRect(dc, &r, sb);
        DeleteObject(sb);
    }
    // Hairlines where the picture meets the bands.
    HBRUSH lb = CreateSolidBrush(kLine);
    RECT topLine{tile.left, art.top - 1, tile.right, art.top};
    RECT botLine{tile.left, art.bottom, tile.right, art.bottom + 1};
    FillRect(dc, &topLine, lb);
    FillRect(dc, &botLine, lb);
    DeleteObject(lb);
    RestoreDC(dc, old);

    RECT nr{tile.left + S(6), art.bottom + S(1), tile.right - S(6), tile.bottom - S(1)};
    // Keep every name inside the shorter band, reducing size only when needed.
    const std::wstring& measuredName=name;
    HFONT labelFont = fTile_, smaller = nullptr;
    LOGFONTW spec{};
    if (fTile_ && GetObjectW(fTile_, sizeof(spec), &spec)) {
        for (int attempt = 0; attempt < 4; ++attempt) {
            HGDIOBJ prev = SelectObject(dc, labelFont);
            RECT measure{0, 0, nr.right - nr.left, 0};
            DrawTextW(dc, measuredName.c_str(), int(measuredName.size()), &measure,
                      DT_LEFT | DT_WORDBREAK | DT_EDITCONTROL | DT_CALCRECT | DT_NOPREFIX);
            SelectObject(dc, prev);
            if (measure.bottom <= nr.bottom - nr.top) break;
            if (smaller) { DeleteObject(smaller); smaller = nullptr; }
            spec.lfHeight += spec.lfHeight < 0 ? 1 : -1;
            smaller = CreateFontIndirectW(&spec);
            if (!smaller) { labelFont = fTile_; break; }
            labelFont = smaller;
        }
    }
    drawText(dc, name, nr, selected ? kAccent : (hover ? kText : kDim), labelFont,
             DT_LEFT | DT_WORDBREAK | DT_EDITCONTROL, false);
    if (smaller) DeleteObject(smaller);

    // One continuous outline, drawn last and inset by half its width so the
    // stroke stays inside the card: no gap at the top-left corner, and a
    // selected tile carries a clearly thicker ring.
    const int bw = selected ? S(3) : (hover ? S(2) : S(1));
    const COLORREF outline = selected ? kAccent : (hover ? kLine2 : kLine);
    // Draw nested antialiased rounded strokes inside the card boundary.
    Gdiplus::Graphics g(dc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    const float inset = float(bw) / 2.0f;
    const float x = tile.left + inset, y = tile.top + inset;
    const float w = float(tile.right-tile.left-bw), h = float(tile.bottom-tile.top-bw);
    const float d = float(tmax(S(3), radius - bw/2) * 2);
    Gdiplus::GraphicsPath path;
    path.AddArc(x,y,d,d,180,90); path.AddArc(x+w-d,y,d,d,270,90);
    path.AddArc(x+w-d,y+h-d,d,d,0,90); path.AddArc(x,y+h-d,d,d,90,90);
    path.CloseFigure();
    Gdiplus::Pen pen(Gdiplus::Color(255, GetRValue(outline), GetGValue(outline), GetBValue(outline)), float(bw));
    g.DrawPath(&pen, &path);
}

template <class Scale>
void drawGlyphShape(HDC dc, RECT r, Glyph glyph, COLORREF tint, Scale S, int stroke) {
    const int w = r.right - r.left;
    const int h = r.bottom - r.top;
    const int s = tmin(w, h);
    const int cx = (r.left + r.right) / 2;
    const int cy = (r.top + r.bottom) / 2;
    const int line = stroke > 0 ? stroke : tmax(1, S(2));

    HPEN pen = CreatePen(PS_SOLID, line, tint);
    HPEN thin = CreatePen(PS_SOLID, tmax(1, S(1)), mixColor(tint, RGB(12, 13, 16), 0.30f));
    HBRUSH fill = CreateSolidBrush(tint);
    HGDIOBJ op = SelectObject(dc, pen);
    HGDIOBJ ob = SelectObject(dc, GetStockObject(NULL_BRUSH));
    HGDIOBJ obf = SelectObject(dc, GetStockObject(NULL_BRUSH));
    const COLORREF shade = mixColor(tint, RGB(14, 16, 20), 0.82f);

    auto circle = [&](int radius, bool solid) {
        SelectObject(dc, GetStockObject(NULL_BRUSH));
        Ellipse(dc, cx - radius, cy - radius, cx + radius, cy + radius);
    };
    auto ray = [&](float angle, int inner, int outer) {
        int x1 = cx + int(std::cos(angle) * inner);
        int y1 = cy + int(std::sin(angle) * inner);
        int x2 = cx + int(std::cos(angle) * outer);
        int y2 = cy + int(std::sin(angle) * outer);
        MoveToEx(dc, x1, y1, nullptr);
        LineTo(dc, x2, y2);
    };

    switch (glyph) {
        case Glyph::Sun: {
            circle(int(s * 0.20f), true);
            SelectObject(dc, GetStockObject(NULL_BRUSH));
            for (int i = 0; i < 8; ++i)
                ray(float(i) * kPi / 4.0f, int(s * 0.30f), int(s * 0.46f));
            break;
        }
        case Glyph::TempSplit: {
            RECT half{cx - s / 3, cy - s / 3, cx + s / 3, cy + s / 3};
            SelectObject(dc, GetStockObject(NULL_BRUSH));
            Pie(dc, half.left, half.top, half.right, half.bottom,
                half.left, cy, half.right, cy);
            SelectObject(dc, GetStockObject(NULL_BRUSH));
            Ellipse(dc, half.left, half.top, half.right, half.bottom);
            break;
        }
        case Glyph::Contrast: {
            RECT c{cx - s / 3, cy - s / 3, cx + s / 3, cy + s / 3};
            SelectObject(dc, GetStockObject(NULL_BRUSH));
            Chord(dc, c.left, c.top, c.right, c.bottom, c.left, cy, c.right, cy);
            SelectObject(dc, GetStockObject(NULL_BRUSH));
            Ellipse(dc, c.left, c.top, c.right, c.bottom);
            break;
        }
        case Glyph::Invert: {
            RECT c{cx - s / 3, cy - s / 3, cx + s / 3, cy + s / 3};
            SelectObject(dc, GetStockObject(NULL_BRUSH));
            Pie(dc, c.left, c.top, c.right, c.bottom, c.right, cy, c.left, cy);
            SelectObject(dc, GetStockObject(NULL_BRUSH));
            Ellipse(dc, c.left, c.top, c.right, c.bottom);
            break;
        }
        case Glyph::SoftCurve:
        case Glyph::SCurve: {
            int x0 = cx - s / 2 + S(2);
            int x1 = cx + s / 2 - S(2);
            int y0 = cy + s / 3;
            int y1 = cy - s / 3;
            POINT pts[5];
            for (int i = 0; i < 5; ++i) {
                float t = float(i) / 4.0f;
                float v = glyph == Glyph::SCurve ? t * t * (3.0f - 2.0f * t) : t;
                pts[i] = {x0 + int((x1 - x0) * t), y0 - int((y0 - y1) * v)};
            }
            SelectObject(dc, thin);
            MoveToEx(dc, x0, y1, nullptr); LineTo(dc, x1, y1);
            MoveToEx(dc, x0, y0, nullptr); LineTo(dc, x0, y1);
            SelectObject(dc, pen);
            Polyline(dc, pts, 5);
            break;
        }
        case Glyph::ThreeWheels: {
            int rad = int(s * 0.17f);
            for (int i = 0; i < 3; ++i) {
                int ox = cx - int(s * 0.28f) + i * int(s * 0.28f);
                SelectObject(dc, GetStockObject(NULL_BRUSH));
                Ellipse(dc, ox - rad, cy - rad, ox + rad, cy + rad);
            }
            SelectObject(dc, GetStockObject(NULL_BRUSH));
            Ellipse(dc, cx - rad / 2, cy - rad / 2, cx + rad / 2, cy + rad / 2);
            break;
        }
        case Glyph::ThreeBars: {
            int barW = tmax(3, s / 9);
            int gapB = s / 5;
            for (int i = 0; i < 3; ++i) {
                int bx = cx - gapB + i * gapB;
                int bh = s / 3 - i * (s / 12);
                SelectObject(dc, GetStockObject(NULL_BRUSH));
                RoundRect(dc, bx - barW / 2, cy - bh / 2, bx + barW / 2, cy + bh / 2, 4, 4);
            }
            break;
        }
        case Glyph::Gradient: {
            RECT bar{cx - s / 3, cy - s / 4, cx + s / 3, cy + s / 4};
            int steps = 12;
            for (int i = 0; i < steps; ++i) {
                RECT seg{bar.left + (bar.right - bar.left) * i / steps, bar.top,
                         bar.left + (bar.right - bar.left) * (i + 1) / steps + 1, bar.bottom};
                HBRUSH b = CreateSolidBrush(mixColor(shade, tint, float(i + 1) / steps));
                FillRect(dc, &seg, b);
                DeleteObject(b);
            }
            SelectObject(dc, thin);
            SelectObject(dc, GetStockObject(NULL_BRUSH));
            Rectangle(dc, bar.left, bar.top, bar.right, bar.bottom);
            break;
        }
        case Glyph::Swatch: {
            RECT box{cx - s / 3, cy - s / 3, cx + s / 3, cy + s / 3};
            SelectObject(dc, GetStockObject(NULL_BRUSH));
            RoundRect(dc, box.left, box.top, box.right, box.bottom, S(8), S(8));
            break;
        }
        case Glyph::Droplet: {
            POINT pts[3] = {{cx, cy - s / 3}, {cx + s / 4, cy + s / 8}, {cx - s / 4, cy + s / 8}};
            SelectObject(dc, GetStockObject(NULL_BRUSH));
            Polygon(dc, pts, 3);
            Ellipse(dc, cx - s / 4, cy - s / 6, cx + s / 4, cy + s / 3);
            break;
        }
        case Glyph::Sparkle:
        case Glyph::Star: {
            int outer = s / 2 - S(2);
            int inner = outer / 4;
            POINT pts[8];
            for (int i = 0; i < 8; ++i) {
                float a = float(i) * kPi / 4.0f - kPi / 2.0f;
                int rad = (i % 2 == 0) ? outer : inner;
                pts[i] = {cx + int(std::cos(a) * rad), cy + int(std::sin(a) * rad)};
            }
            SelectObject(dc, GetStockObject(NULL_BRUSH));
            Polygon(dc, pts, 8);
            break;
        }
        case Glyph::Glow: {
            SelectObject(dc, GetStockObject(NULL_BRUSH));
            SelectObject(dc, thin);
            for (int i = 1; i <= 3; ++i) {
                int rad = s / 8 + i * s / 9;
                Ellipse(dc, cx - rad, cy - rad, cx + rad, cy + rad);
            }
            SelectObject(dc, GetStockObject(NULL_BRUSH));
            Ellipse(dc, cx - s / 10, cy - s / 10, cx + s / 10, cy + s / 10);
            break;
        }
        case Glyph::Ring: {
            SelectObject(dc, GetStockObject(NULL_BRUSH));
            int outer = s / 2 - S(2);
            int inner = s / 4;
            Ellipse(dc, cx - outer, cy - outer, cx + outer, cy + outer);
            Ellipse(dc, cx - inner, cy - inner, cx + inner, cy + inner);
            SelectObject(dc, GetStockObject(NULL_BRUSH));
            Ellipse(dc, cx - S(2), cy - S(2), cx + S(2), cy + S(2));
            break;
        }
        case Glyph::Rays: {
            SelectObject(dc, GetStockObject(NULL_BRUSH));
            for (int i = 0; i < 8; ++i) {
                float a = float(i) * kPi / 4.0f;
                ray(a, int(s * 0.10f), i % 2 == 0 ? int(s * 0.48f) : int(s * 0.30f));
            }
            circle(int(s * 0.10f), true);
            break;
        }
        case Glyph::Ripple: {
            SelectObject(dc, GetStockObject(NULL_BRUSH));
            for (int i = 1; i <= 3; ++i) {
                int rad = i * s / 7;
                Arc(dc, cx - rad, cy - rad, cx + rad, cy + rad, cx - rad, cy, cx + rad, cy);
            }
            SelectObject(dc, GetStockObject(NULL_BRUSH));
            Ellipse(dc, cx - S(3), cy - S(3), cx + S(3), cy + S(3));
            break;
        }
        case Glyph::Streak: {
            SelectObject(dc, GetStockObject(NULL_BRUSH));
            Ellipse(dc, cx - s / 8, cy - s / 6, cx + s / 8, cy + s / 6);
            SelectObject(dc, pen);
            MoveToEx(dc, cx - s / 2 + S(2), cy, nullptr);
            LineTo(dc, cx - s / 6, cy);
            MoveToEx(dc, cx + s / 6, cy, nullptr);
            LineTo(dc, cx + s / 2 - S(2), cy);
            break;
        }
        case Glyph::Bars: {
            SelectObject(dc, GetStockObject(NULL_BRUSH));
            RECT top{cx - s / 2 + S(2), cy - s / 2 + S(2), cx + s / 2 - S(2), cy - s / 5};
            RECT bottom{cx - s / 2 + S(2), cy + s / 5, cx + s / 2 - S(2), cy + s / 2 - S(2)};
            RoundRect(dc, top.left, top.top, top.right, top.bottom, 4, 4);
            RoundRect(dc, bottom.left, bottom.top, bottom.right, bottom.bottom, 4, 4);
            break;
        }
        case Glyph::Grain: {
            int offsets[9][2] = {{-2, -2}, {1, -3}, {3, 1}, {-3, 2}, {0, 0},
                                 {2, 3}, {-1, 4}, {4, -2}, {-4, -1}};
            SelectObject(dc, GetStockObject(NULL_BRUSH));
            for (auto& o : offsets) {
                int px = cx + o[0] * s / 9;
                int py = cy + o[1] * s / 9;
                int rr = tmax(1, s / 16);
                Ellipse(dc, px - rr, py - rr, px + rr, py + rr);
            }
            break;
        }
        case Glyph::Grid: {
            SelectObject(dc, thin);
            int size = s / 2;
            for (int i = 0; i <= 3; ++i) {
                int gx = cx - size + size * 2 * i / 3;
                int gy = cy - size + size * 2 * i / 3;
                MoveToEx(dc, gx, cy - size, nullptr); LineTo(dc, gx, cy + size);
                MoveToEx(dc, cx - size, gy, nullptr); LineTo(dc, cx + size, gy);
            }
            SelectObject(dc, GetStockObject(NULL_BRUSH));
            for (int i = 0; i < 3; ++i)
                for (int j = 0; j < 3; ++j) {
                    if ((i + j) % 2) continue;
                    int px = cx - size + size * 2 * i / 3 + size / 3;
                    int py = cy - size + size * 2 * j / 3 + size / 3;
                    int rr = tmax(1, s / 14);
                    Ellipse(dc, px - rr, py - rr, px + rr, py + rr);
                }
            break;
        }
        case Glyph::Speckle: {
            SelectObject(dc, GetStockObject(NULL_BRUSH));
            int offsets[6][3] = {{-3, -2, 2}, {2, -3, 1}, {-1, 2, 2}, {3, 2, 1}, {0, -1, 1}, {-4, 3, 1}};
            for (auto& o : offsets) {
                int px = cx + o[0] * s / 10;
                int py = cy + o[1] * s / 10;
                int rr = tmax(1, o[2] * s / 18);
                Ellipse(dc, px - rr, py - rr, px + rr, py + rr);
            }
            SelectObject(dc, GetStockObject(NULL_BRUSH));
            int rad = s / 2 - S(2);
            Ellipse(dc, cx - rad, cy - rad, cx + rad, cy + rad);
            break;
        }
        case Glyph::Aperture: {
            SelectObject(dc, GetStockObject(NULL_BRUSH));
            int rad = s / 2 - S(2);
            Ellipse(dc, cx - rad, cy - rad, cx + rad, cy + rad);
            for (int i = 0; i < 6; ++i) {
                float a = float(i) * kPi / 3.0f;
                MoveToEx(dc, cx + int(std::cos(a) * rad), cy + int(std::sin(a) * rad), nullptr);
                LineTo(dc, cx + int(std::cos(a + 2.1f) * rad * 0.35f),
                       cy + int(std::sin(a + 2.1f) * rad * 0.35f));
            }
            break;
        }
        case Glyph::Prism: {
            POINT tri[3] = {{cx - s / 2 + S(2), cy + s / 3}, {cx, cy - s / 3},
                            {cx + s / 2 - S(2), cy + s / 3}};
            SelectObject(dc, GetStockObject(NULL_BRUSH));
            Polygon(dc, tri, 3);
            SelectObject(dc, thin);
            MoveToEx(dc, cx - s / 3, cy, nullptr); LineTo(dc, cx + s / 3, cy);
            ray(0.35f, int(s * 0.18f), int(s * 0.46f));
            ray(0.0f, int(s * 0.18f), int(s * 0.46f));
            ray(-0.35f, int(s * 0.18f), int(s * 0.46f));
            break;
        }
        case Glyph::RgbSplit: {
            int d = s / 8;
            HBRUSH r = CreateSolidBrush(RGB(220, 80, 80));
            HBRUSH g = CreateSolidBrush(RGB(120, 210, 130));
            HBRUSH b = CreateSolidBrush(RGB(110, 150, 235));
            SelectObject(dc, r);
            Rectangle(dc, cx - s / 4 - d, cy - s / 5, cx + s / 8 - d, cy + s / 5);
            SelectObject(dc, g);
            Rectangle(dc, cx - s / 4, cy - s / 5, cx + s / 8, cy + s / 5);
            SelectObject(dc, b);
            Rectangle(dc, cx - s / 4 + d, cy - s / 5, cx + s / 8 + d, cy + s / 5);
            // Deselect before deleting so no GDI object is leaked per repaint.
            SelectObject(dc, obf);
            DeleteObject(r);
            DeleteObject(g);
            DeleteObject(b);
            break;
        }
        case Glyph::Vignette: {
            SelectObject(dc, GetStockObject(NULL_BRUSH));
            int outer = s / 2 - S(2);
            Ellipse(dc, cx - outer, cy - outer / 2, cx + outer, cy + outer / 2);
            SelectObject(dc, thin);
            int inner = outer / 2;
            Ellipse(dc, cx - inner, cy - inner / 2, cx + inner, cy + inner / 2);
            break;
        }
        case Glyph::Haze: {
            SelectObject(dc, pen);
            for (int i = 0; i < 4; ++i) {
                int yy = cy - s / 4 + i * s / 6;
                int half = s / 2 - S(2) - (i % 2) * s / 8;
                MoveToEx(dc, cx - half, yy, nullptr);
                LineTo(dc, cx + half, yy);
            }
            break;
        }
        case Glyph::LensGrid: {
            SelectObject(dc, thin);
            int size = s / 2;
            for (int i = 0; i <= 3; ++i) {
                int gx = cx - size + size * 2 * i / 3;
                int gy = cy - size + size * 2 * i / 3;
                int bend = (i == 0 || i == 3) ? 0 : (i == 1 ? -S(2) : S(2));
                MoveToEx(dc, gx + bend, cy - size, nullptr);
                LineTo(dc, gx - bend, cy + size);
                MoveToEx(dc, cx - size, gy + bend, nullptr);
                LineTo(dc, cx + size, gy - bend);
            }
            break;
        }
    }

    SelectObject(dc, obf);
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(fill);
    DeleteObject(thin);
    DeleteObject(pen);
}

void App::drawPowerGlyph(HDC dc, RECT r, bool on) const {
    const int cx = (r.left + r.right) / 2;
    const int cy = (r.top + r.bottom) / 2;
    const int rad = tmax(3, (r.bottom - r.top) / 2 - S(4));
    HPEN pen = CreatePen(PS_SOLID, tmax(1, S(2)), on ? kAccent2 : kDim2);
    HGDIOBJ op = SelectObject(dc, pen);
    HGDIOBJ ob = SelectObject(dc, GetStockObject(NULL_BRUSH));
    Ellipse(dc, cx - rad, cy - rad + S(1), cx + rad + 1, cy + rad + S(1));
    MoveToEx(dc, cx, cy - rad - S(1), nullptr);
    LineTo(dc, cx, cy + S(1));
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(pen);
}

void App::paintLibraryCategories(HDC dc, const Layout& L) {
    // Permanent strip of category buttons at the bottom of the library.
    // Opaque footer for the whole strip below the list: the category row and the
    // margin under it belong to the panel, never to a scrolled tile.
    RECT band{0, L.libraryList.bottom, L.left.right, L.left.bottom};
    HBRUSH bb = CreateSolidBrush(kBg1);
    FillRect(dc, &band, bb);
    DeleteObject(bb);
    RECT tl{0, band.top, L.left.right - 1, band.top + 1};
    HBRUSH lb = CreateSolidBrush(kLine);
    FillRect(dc, &tl, lb);
    DeleteObject(lb);

    std::vector<std::string> cats = collectCategories(registry_.all());
    std::vector<std::wstring> labels;
    for (const auto& c : cats) labels.push_back(categoryLabel(c));

    const int n = int(labels.size());
    if (n <= 0) return;
    const int gap = S(4);
    const int avail = L.libCats.right - L.libCats.left;
    // Every label keeps its natural width; the leftover space (there is plenty
    // since the ALL group is gone) is shared out evenly, so the row spans the
    // whole strip. The last button takes the rounding remainder.
    std::vector<int> widths;
    widths.resize(size_t(n));
    int total = gap * (n - 1);
    HFONT old = HFONT(SelectObject(dc, fTiny_));
    for (int i = 0; i < n; ++i) {
        SIZE sz{};
        GetTextExtentPoint32W(dc, labels[size_t(i)].c_str(), int(labels[size_t(i)].size()), &sz);
        widths[size_t(i)] = sz.cx + S(16);
        total += widths[size_t(i)];
    }
    SelectObject(dc, old);
    if (total > avail) {
        const int each = tmax(S(24), (avail - gap * (n - 1)) / n);
        for (int i = 0; i < n; ++i) widths[size_t(i)] = each;
    } else {
        const int share = (avail - total) / n;
        for (int i = 0; i < n; ++i) widths[size_t(i)] += share;
    }
    int used = gap * (n - 1);
    for (int i = 0; i + 1 < n; ++i) used += widths[size_t(i)];
    widths[size_t(n - 1)] = tmax(S(24), avail - used);

    int x = L.libCats.left;
    for (int i = 0; i < n; ++i) {
        RECT b{x, L.libCats.top, x + widths[size_t(i)], L.libCats.bottom};
        if (b.right > L.libCats.right) b.right = L.libCats.right;
        bool active = (libCat_ == i);
        bool hover = inRect(b, hotX_, hotY_);
        fillRound(dc, b, S(6), active ? mixColor(kBg2, kAccent, 0.88f) : (hover ? kBg3 : kBg2),
                  active ? kAccent : (hover ? kLine2 : kLine));
        drawText(dc, labels[size_t(i)], b, active ? RGB(10, 22, 38) : kDim,
                 active ? fBold_ : fTiny_,
                 DT_CENTER | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
        hits_.push_back({b, HitKind::LibraryCategory, i, 0});
        x += widths[size_t(i)] + gap;
        if (x >= L.libCats.right) break;
    }
}

void App::paintLibrary(HDC dc, const Layout& L) {
    HBRUSH bg = CreateSolidBrush(kBg1);
    FillRect(dc, &L.left, bg);
    DeleteObject(bg);
    RECT line{L.left.right - 1, L.left.top, L.left.right, L.left.bottom};
    HBRUSH lb = CreateSolidBrush(kLine);
    FillRect(dc, &line, lb);
    DeleteObject(lb);

    const auto& all = registry_.all();
    std::vector<std::string> cats = collectCategories(all);
    if (libCat_ < 0 || libCat_ >= int(cats.size())) libCat_ = 0;
    std::string selCat = cats.empty() ? std::string() : cats[size_t(libCat_)];

    RECT list = L.libraryList;
    int oldClip = SaveDC(dc);
    IntersectClipRect(dc, list.left, list.top, list.right, list.bottom);

    std::wstring query = search_;
    std::transform(query.begin(), query.end(), query.begin(), towlower);

    const int pad = S(8);
    const int gap = S(10);
    int tileW = 0, tileH = 0;
    tileMetrics(tileW, tileH);

    int y = list.top - int(libScroll_);
    int contentTop = y;
    int col = 0;
    bool any = false;

    for (int i = 0; i < int(all.size()); ++i) {
        const auto& def = all[size_t(i)];
        if (!selCat.empty() && def.category != selCat) continue;
        if (favoritesOnly_ && !favorites_.count(def.id)) continue;
        std::wstring name = widen(def.name);
        std::wstring namel = name;
        std::transform(namel.begin(), namel.end(), namel.begin(), towlower);
        std::wstring cat = widen(def.category);
        std::wstring catl = cat;
        std::transform(catl.begin(), catl.end(), catl.begin(), towlower);
        if (!query.empty() && namel.find(query) == std::wstring::npos &&
            catl.find(query) == std::wstring::npos)
            continue;

        int tx = list.left + pad + col * (tileW + gap);
        RECT tile{tx, y, tx + tileW, y + tileH};
        bool hover = inRect(tile, hotX_, hotY_);
        bool selected = (i == libSel_);

        if (tile.bottom > list.top - tileH && tile.top < list.bottom + tileH)
            drawEffectTile(dc, tile, nullptr, def.id, name, selected, hover);

        if (tile.bottom > list.top && tile.top < list.bottom) {
            RECT visible{tmax(tile.left,list.left),tmax(tile.top,list.top),tmin(tile.right,list.right),tmin(tile.bottom,list.bottom)};
            hits_.push_back({visible, HitKind::LibraryItem, i, 0});
            RECT star{tile.right-S(25),tile.top+S(3),tile.right-S(4),tile.top+S(24)};
            RECT starVisible{tmax(star.left,list.left),tmax(star.top,list.top),tmin(star.right,list.right),tmin(star.bottom,list.bottom)};
            if (starVisible.right>starVisible.left && starVisible.bottom>starVisible.top) {
                drawText(dc, favorites_.count(def.id) ? L"★" : L"☆", star, favorites_.count(def.id) ? kAccent : kDim, fBold_, DT_CENTER | DT_SINGLELINE | DT_VCENTER);
                hits_.push_back({starVisible, HitKind::LibraryFavorite, i, 0});
            }
        }

        any = true;
        ++col;
        if (col >= 2) {
            col = 0;
            y += tileH + gap;
        }
    }
    if (col != 0) y += tileH + gap;
    if (!any) {
        RECT nr{list.left, list.top + S(30), list.right, list.top + S(60)};
        drawText(dc, L"No effects match your search.", nr, kDim2, fBody_,
                 DT_CENTER | DT_SINGLELINE | DT_VCENTER);
    }
    libContentH_ = float(tmax(0, y - contentTop));
    RestoreDC(dc, oldClip);

    // Scrollbar in its own gutter to the right of the tiles, never on top of them.
    int viewH = list.bottom - list.top;
    float maxScroll = tmax(0.0f, libContentH_ - float(viewH));
    libScroll_ = clampf(libScroll_, 0.0f, maxScroll);
    if (maxScroll > 0.0f) {
        int gx = L.left.right - S(15);
        RECT track{gx, list.top, gx + S(5), list.bottom};
        fillRound(dc, track, S(2), kBg2, kBg2);
        float frac = float(viewH) / tmax(1.0f, libContentH_);
        int th = tmax(S(30), int(frac * viewH));
        int ty = list.top + int((viewH - th) * clampf(libScroll_ / maxScroll, 0.0f, 1.0f));
        RECT sb{gx, ty, gx + S(5), ty + th};
        fillRound(dc, sb, S(2), kLine2, kLine2);
    }

    // Header and search are painted after the list, on an opaque band, so a
    // scrolled tile can never end up on top of them.
    RECT headBand{L.left.left, L.left.top, L.left.right, L.libraryList.top};
    HBRUSH hbb = CreateSolidBrush(kBg1);
    FillRect(dc, &headBand, hbb);
    DeleteObject(hbb);

    RECT head{L.left.left + S(16), L.left.top + S(10), L.left.right - S(16), L.left.top + S(32)};
    drawText(dc, L"EFFECT LIBRARY", head, kText, fHeading_, DT_LEFT | DT_SINGLELINE | DT_VCENTER);

    int visible = 0;
    for (const auto& d : all)
        if (selCat.empty() || d.category == selCat) ++visible;
    wchar_t cb[32];
    std::swprintf(cb, 32, L"%d", visible);
    RECT count{L.left.right - S(60), head.top, L.left.right - S(16), head.bottom};
    (void)count;

    fillRound(dc, L.search, S(7), kBg2, searchFocus_ ? kAccent : kLine);
    RECT si{L.search.left + S(12), L.search.top, L.search.right - S(8), L.search.bottom};
    if (search_.empty())
        drawText(dc, L"Search effects...", si, kDim2, fSmall_,
                 DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    else
        drawText(dc, search_, si, kText, fSmall_, DT_LEFT | DT_SINGLELINE | DT_VCENTER, false);
    hits_.push_back({L.search, HitKind::SearchBox, 0, 0});
    RECT fav{L.left.right-S(62),head.top,L.left.right-S(16),head.bottom};
    drawText(dc, favoritesOnly_ ? L"★" : L"☆",fav,favoritesOnly_ ? kAccent : kDim,fBold_,DT_CENTER|DT_SINGLELINE|DT_VCENTER);
    hits_.push_back({fav,HitKind::FavoritesFilter,0,0});

    paintLibraryCategories(dc, L);
}

// ------------------------------------------------------------------ Preview
void App::ensureBmp(BmpCache& cache, HDC ref, int w, int h) {
    if (cache.bmp && cache.w == w && cache.h == h) return;
    if (cache.dc) {
        DeleteDC(cache.dc);
        cache.dc = nullptr;
    }
    if (cache.bmp) {
        DeleteObject(cache.bmp);
        cache.bmp = nullptr;
    }
    cache.bits = nullptr;
    cache.w = cache.h = 0;
    cache.version = 0;

    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HDC mem = CreateCompatibleDC(ref);
    HBITMAP bmp = CreateDIBSection(ref, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!mem || !bmp || !bits) {
        if (mem) DeleteDC(mem);
        if (bmp) DeleteObject(bmp);
        return;
    }
    SelectObject(mem, bmp);
    cache.bmp = bmp;
    cache.dc = mem;
    cache.bits = bits;
    cache.w = w;
    cache.h = h;
}

void App::drawImageAlpha(HDC dc, const std::vector<uint32_t>& bgra, int w, int h, RECT dst,
                         bool sourceLayer) {
    if (bgra.empty() || w <= 0 || h <= 0) return;
    BmpCache& cache = sourceLayer ? sourceBmp_ : resultBmp_;
    ensureBmp(cache, dc, w, h);
    if (!cache.bmp || !cache.bits || !cache.dc) return;
    const uint32_t version = sourceLayer ? sourceVersion_ : resultVersion_;
    if (cache.version != version) {
        std::memcpy(cache.bits, bgra.data(), size_t(w) * size_t(h) * 4);
        cache.version = version;
    }
    BLENDFUNCTION bf{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    AlphaBlend(dc, dst.left, dst.top, dst.right - dst.left, dst.bottom - dst.top,
               cache.dc, 0, 0, w, h, bf);
}

void App::paintPreview(HDC dc, const Layout& L) {
    HBRUSH bg = CreateSolidBrush(kBg);
    FillRect(dc, &L.center, bg);
    DeleteObject(bg);

    // subtle grid
    HPEN gp = CreatePen(PS_SOLID, 1, RGB(23, 25, 31));
    HGDIOBJ op = SelectObject(dc, gp);
    int step = S(40);
    for (int x = L.center.left + step; x < L.center.right; x += step) {
        MoveToEx(dc, x, L.center.top, nullptr);
        LineTo(dc, x, L.center.bottom);
    }
    for (int y = L.center.top + step; y < L.center.bottom; y += step) {
        MoveToEx(dc, L.center.left, y, nullptr);
        LineTo(dc, L.center.right, y);
    }
    SelectObject(dc, op);
    DeleteObject(gp);

    if (!hasImage_) {
        RECT msg{L.center.left, L.center.top, L.center.right, L.center.bottom};
        drawText(dc, L"Open an image or drop one here to begin.", msg, kDim2, fBody_,
                 DT_CENTER | DT_SINGLELINE | DT_VCENTER);
        return;
    }

    RECT dst = previewImageRect();
    RECT visibleImage{tmax(dst.left,L.center.left),tmax(dst.top,L.center.top),tmin(dst.right,L.center.right),tmin(dst.bottom,L.center.bottom)};
    if (visibleImage.right > visibleImage.left && visibleImage.bottom > visibleImage.top)
        hits_.push_back({visibleImage, pickParam_ >= 0 ? HitKind::PreviewPick : HitKind::PreviewPan, 0, 0});
    int previewClip = SaveDC(dc);
    IntersectClipRect(dc,L.center.left,L.center.top,L.center.right,L.center.bottom);

    RECT shadow{dst.left - S(6), dst.top - S(6), dst.right + S(6), dst.bottom + S(6)};
    fillRound(dc, shadow, S(4), RGB(8, 9, 11), RGB(8, 9, 11));

    // checkerboard for alpha (two reusable brushes instead of one per cell)
    int cs = tmax(6, S(10));
    HBRUSH cellA = CreateSolidBrush(RGB(31, 33, 38));
    HBRUSH cellB = CreateSolidBrush(RGB(40, 43, 49));
    for (int y = dst.top + tmax(0,int((visibleImage.top-dst.top)/cs))*cs; y < visibleImage.bottom; y += cs) {
        for (int x = dst.left + tmax(0,int((visibleImage.left-dst.left)/cs))*cs; x < visibleImage.right; x += cs) {
            bool odd = ((x - dst.left) / cs + (y - dst.top) / cs) & 1;
            RECT cell{x, y, tmin(x + cs, dst.right), tmin(y + cs, dst.bottom)};
            FillRect(dc, &cell, odd ? cellB : cellA);
        }
    }
    DeleteObject(cellA);
    DeleteObject(cellB);

    const int bw = proxyW_ > 0 ? proxyW_ : sourceProxy_.width;
    const int bh = proxyH_ > 0 ? proxyH_ : sourceProxy_.height;

    bool showBefore = compare_ && !sourceBGRA_.empty();
    if (spaceBypass_) {
        if (!sourceBGRA_.empty())
            drawImageAlpha(dc, sourceBGRA_, sourceProxy_.width, sourceProxy_.height, dst, true);
    } else if (showBefore) {
        int mid = compareHorizontal_ ? dst.top + int((dst.bottom-dst.top)*comparePosition_)
                                     : dst.left + int((dst.right-dst.left)*comparePosition_);
        int clip = SaveDC(dc);
        if (compareHorizontal_) IntersectClipRect(dc,dst.left,dst.top,dst.right,mid);
        else IntersectClipRect(dc,dst.left,dst.top,mid,dst.bottom);
        drawImageAlpha(dc,sourceBGRA_,sourceProxy_.width,sourceProxy_.height,dst,true);
        RestoreDC(dc,clip);
        clip=SaveDC(dc);
        if (compareHorizontal_) IntersectClipRect(dc,dst.left,mid,dst.right,dst.bottom);
        else IntersectClipRect(dc,mid,dst.top,dst.right,dst.bottom);
        if (!resultBGRA_.empty()) drawImageAlpha(dc,resultBGRA_,bw,bh,dst,false);
        RestoreDC(dc,clip);
        HPEN pen=CreatePen(PS_SOLID,tmax(1,S(2)),kAccent);
        HGDIOBJ oldPen=SelectObject(dc,pen);
        if(compareHorizontal_) { MoveToEx(dc,dst.left,mid,nullptr); LineTo(dc,dst.right,mid); }
        else { MoveToEx(dc,mid,dst.top,nullptr); LineTo(dc,mid,dst.bottom); }
        SelectObject(dc,oldPen); DeleteObject(pen);
        RECT hit = compareHorizontal_ ? RECT{visibleImage.left,tmax(visibleImage.top,mid-S(8)),visibleImage.right,tmin(visibleImage.bottom,mid+S(8))}
                                      : RECT{tmax(visibleImage.left,mid-S(8)),visibleImage.top,tmin(visibleImage.right,mid+S(8)),visibleImage.bottom};
        if(hit.right>hit.left && hit.bottom>hit.top) hits_.push_back({hit,HitKind::CompareDivider,0,0});
    } else if (resultBGRA_.size()) {
        drawImageAlpha(dc, resultBGRA_, bw, bh, dst, false);
    }

    HPEN border = CreatePen(PS_SOLID, 1, kLine2);
    HGDIOBJ ob = SelectObject(dc, border);
    HGDIOBJ obr = SelectObject(dc, GetStockObject(NULL_BRUSH));
    Rectangle(dc, dst.left, dst.top, dst.right, dst.bottom);
    SelectObject(dc, ob);
    SelectObject(dc, obr);
    DeleteObject(border);
    RestoreDC(dc, previewClip);
    if(showScopes_ && !resultBGRA_.empty() && bw>0 && bh>0) {
        RECT panel{L.center.right-S(240),L.center.top+S(40),L.center.right-S(8),L.center.top+S(180)};
        fillRound(dc,panel,S(5),kBg1,kLine2);
        int hist[64]{}; int wave[64][32]{};
        for(int yy=0;yy<bh;yy+=tmax(1,bh/160)) for(int xx=0;xx<bw;xx+=tmax(1,bw/256)) {
            uint32_t v=resultBGRA_[size_t(yy)*bw+xx];
            int l=(54*int((v>>16)&255)+183*int((v>>8)&255)+19*int(v&255))>>8;
            ++hist[tmin(63,l/4)]; ++wave[tmin(63,xx*64/bw)][tmin(31,l/8)];
        }
        int maxHist=1; for(int n:hist) maxHist=tmax(maxHist,n);
        int left=panel.left+S(7), top=panel.top+S(20), width=panel.right-panel.left-S(14), height=S(48);
        HBRUSH hb=CreateSolidBrush(kAccent);
        for(int i=0;i<64;++i) {int x0=left+i*width/64, x1=left+(i+1)*width/64, bar=hist[i]*height/maxHist; RECT r{x0,top+height-bar,x1,top+height};FillRect(dc,&r,hb);}
        DeleteObject(hb);
        drawText(dc,L"HISTOGRAM",RECT{left,panel.top+S(2),panel.right,panel.top+S(18)},kDim,fTiny_,DT_LEFT|DT_SINGLELINE);
        top=panel.top+S(85);
        for(int x=0;x<64;++x) for(int y=0;y<32;++y) if(wave[x][y]) {
            COLORREF c=mixColor(kBg1,kAccent,clampf(0.25f+wave[x][y]*0.07f,0.0f,1.0f));
            HBRUSH b=CreateSolidBrush(c); RECT r{left+x*width/64,top+(31-y)*S(48)/32,left+(x+1)*width/64,top+(32-y)*S(48)/32}; FillRect(dc,&r,b); DeleteObject(b);
        }
        drawText(dc,L"WAVEFORM",RECT{left,panel.top+S(68),panel.right,panel.top+S(84)},kDim,fTiny_,DT_LEFT|DT_SINGLELINE);
    }

    if (previewInFlight_.load()) {
        RECT up{L.center.right - S(190), L.center.top + S(10), L.center.right - S(16),
                L.center.top + S(32)};
        drawText(dc, L"UPDATING PREVIEW...", up, kAccent, fTiny_,
                 DT_RIGHT | DT_SINGLELINE | DT_VCENTER);
    }
    if (renderFailed_) {
        RECT er{L.center.left + S(16), L.center.top + S(10), L.center.right - S(16),
                L.center.top + S(32)};
        drawText(dc, L"Render error - showing the last valid frame.", er, kRed, fSmall_,
                 DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    }
    if (chain_.effects.empty() && !compare_) {
        RECT hint{dst.left, dst.bottom + S(8), dst.right, dst.bottom + S(32)};
        drawText(dc, L"Add an effect from the library to start grading.", hint, kDim2, fSmall_,
                 DT_CENTER | DT_SINGLELINE | DT_VCENTER);
    }
}

} // namespace cf
