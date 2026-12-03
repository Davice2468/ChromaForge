#include "App.h"
#include <propidl.h>
#include <gdiplus.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <cwchar>

namespace cf {
namespace {

const COLORREF kBg      = RGB(12, 13, 16);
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

COLORREF mixColor(COLORREF a, COLORREF b, float t) {
    t = clampf(t, 0.0f, 1.0f);
    return RGB(int(GetRValue(a) + (GetRValue(b) - GetRValue(a)) * t),
               int(GetGValue(a) + (GetGValue(b) - GetGValue(a)) * t),
               int(GetBValue(a) + (GetBValue(b) - GetBValue(a)) * t));
}

std::wstring widen(const std::string& s) { return std::wstring(s.begin(), s.end()); }

std::wstring upperAscii(const std::wstring& s) {
    std::wstring o = s;
    for (auto& c : o) c = wchar_t(std::towupper(c));
    return o;
}

bool inRect(const RECT& r, int x, int y) {
    return x >= r.left && x < r.right && y >= r.top && y < r.bottom;
}

std::wstring elide(HDC dc, HFONT font, const std::wstring& text, int maxW) {
    if (maxW <= 0) return L"";
    HFONT old = HFONT(SelectObject(dc, font));
    SIZE sz{};
    GetTextExtentPoint32W(dc, text.c_str(), int(text.size()), &sz);
    std::wstring out = text;
    if (sz.cx > maxW) {
        while (!out.empty()) {
            out.pop_back();
            std::wstring test = out + L"...";
            GetTextExtentPoint32W(dc, test.c_str(), int(test.size()), &sz);
            if (sz.cx <= maxW) { out = test; break; }
        }
    }
    SelectObject(dc, old);
    return out;
}

int textW(HDC dc, HFONT font, const std::wstring& text) {
    if (text.empty()) return 0;
    HFONT old = HFONT(SelectObject(dc, font));
    SIZE sz{};
    GetTextExtentPoint32W(dc, text.c_str(), int(text.size()), &sz);
    SelectObject(dc, old);
    return sz.cx;
}

int textH(HDC dc, HFONT font, const std::wstring& text, int width) {
    HFONT old = HFONT(SelectObject(dc, font));
    RECT r{0, 0, tmax(1, width), 0};
    DrawTextW(dc, text.c_str(), int(text.size()), &r,
              DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
    SelectObject(dc, old);
    return tmax(0, int(r.bottom - r.top));
}

// Small letter-spaced caption (category line in the effect header).
void drawTracked(HDC dc, const std::wstring& text, RECT r, COLORREF color, HFONT font,
                 int spacing) {
    if (text.empty()) return;
    HFONT old = HFONT(SelectObject(dc, font));
    int oldMode = SetBkMode(dc, TRANSPARENT);
    COLORREF oldColor = SetTextColor(dc, color);
    int x = r.left;
    int cy = (r.top + r.bottom) / 2;
    for (size_t i = 0; i < text.size() && x < r.right; ++i) {
        wchar_t ch[2] = {text[i], 0};
        SIZE sz{};
        GetTextExtentPoint32W(dc, ch, 1, &sz);
        TextOutW(dc, x, cy - sz.cy / 2, ch, 1);
        x += sz.cx + spacing;
    }
    SetTextColor(dc, oldColor);
    SetBkMode(dc, oldMode);
    SelectObject(dc, old);
}

const ParamDef* findParam(const EffectDefinition& def, const char* id) {
    for (const auto& p : def.params)
        if (p.id == id) return &p;
    return nullptr;
}

const char* curveIdForChannel(int channel) {
    switch (channel) {
        case 1: return "red";
        case 2: return "green";
        case 3: return "blue";
        default: return "master";
    }
}

// Mirrors the Curves effect pipeline so the single preview shows what the
// parametric sliders and the graphical points actually do together.
float curveTransfer(const EffectInstance& inst, int channel, float in) {
    auto num = [&](const char* id, float fallback) {
        return inst.params.has(id) ? inst.params.at(id).f : fallback;
    };
    const float black = num("blackPoint", 0.0f);
    const float white = num("whitePoint", 1.0f);
    const float contrast = num("contrast", 0.0f);
    const float scStrength = num("sCurveStrength", 0.0f);
    const float pivot = num("pivot", 0.5f);
    const float shadowAmount = num("shadowAmount", 0.0f);
    const float highlightAmount = num("highlightAmount", 0.0f);
    const float toe = num("toe", 0.0f);
    const float shoulder = num("shoulder", 0.0f);
    const float wp = tmax(white, black + 0.01f);

    float v = saturate((in - black) / (wp - black));
    if (std::fabs(contrast) > 1e-5f) {
        const float d = v - pivot;
        const float s = contrast >= 0.0f ? 1.0f + contrast * 1.5f
                                        : 1.0f / (1.0f - contrast * 0.75f);
        v = pivot + d * s;
    }
    if (scStrength > 0.0f) {
        const float s = v * v * (3.0f - 2.0f * v);
        v = lerpf(v, s, saturate(scStrength));
    }
    if (shadowAmount > 0.0f)
        v -= shadowAmount * 0.25f * (1.0f - smoothstepf(0.0f, 0.5f, v));
    if (highlightAmount > 0.0f)
        v += highlightAmount * 0.25f * smoothstepf(0.5f, 1.0f, v);
    if (toe > 0.0f) {
        const float w = 1.0f - smoothstepf(0.0f, 0.3f, v);
        v = lerpf(v, v * v * (3.0f - 2.0f * v), toe * w);
    }
    if (shoulder > 0.0f) {
        const float w = smoothstepf(0.7f, 1.0f, v);
        const float compressed = 1.0f - (1.0f - v) * (1.0f - v);
        v = lerpf(v, compressed, shoulder * w);
    }
    if (inst.params.has("master"))
        v = saturate(evaluateCurve(inst.params.at("master").curve, saturate(v)));
    const char* cid = curveIdForChannel(channel);
    if (channel > 0 && inst.params.has(cid))
        v = saturate(evaluateCurve(inst.params.at(cid).curve, saturate(v)));
    return clampf(saturate(v) * (wp - black) + black, 0.0f, 1.0f);
}

COLORREF curveChannelColor(int channel) {
    switch (channel) {
        case 1: return RGB(228, 112, 102);
        case 2: return RGB(118, 200, 134);
        case 3: return RGB(110, 156, 236);
        default: return kAccent;
    }
}

Vec4 gradientAt(const std::vector<GradientStop>& stops, float t) {
    if (stops.empty()) return {0, 0, 0, 1};
    std::vector<GradientStop> s = stops;
    std::sort(s.begin(), s.end(), [](const GradientStop& a, const GradientStop& b) {
        return a.position < b.position;
    });
    t = clampf(t, 0.0f, 1.0f);
    if (t <= s.front().position) return s.front().color;
    if (t >= s.back().position) return s.back().color;
    for (size_t i = 0; i + 1 < s.size(); ++i) {
        if (t >= s[i].position && t <= s[i + 1].position) {
            float span = tmax(1e-5f, s[i + 1].position - s[i].position);
            float k = (t - s[i].position) / span;
            return {lerpf(s[i].color.r, s[i + 1].color.r, k),
                    lerpf(s[i].color.g, s[i + 1].color.g, k),
                    lerpf(s[i].color.b, s[i + 1].color.b, k),
                    lerpf(s[i].color.a, s[i + 1].color.a, k)};
        }
    }
    return s.back().color;
}

} // namespace

void App::paintParams(HDC dc, const Layout& L) {
    HBRUSH bg = CreateSolidBrush(kBg1);
    FillRect(dc, &L.right, bg);
    DeleteObject(bg);
    RECT line{L.right.left, L.right.top, L.right.left + 1, L.right.bottom};
    HBRUSH lb = CreateSolidBrush(kLine);
    FillRect(dc, &line, lb);
    DeleteObject(lb);

    EffectInstance* inst = selectedInst();
    const EffectDefinition* def = selectedDef();
    int pad = S(16);
    int x0 = L.right.left + pad;
    int x1 = L.right.right - pad;
    int top = L.right.top + S(10);

    if (!inst || !def) {
        RECT head{x0, top, x1, top + S(24)};
        drawText(dc, L"EFFECT CONTROLS", head, kText, fHeading_,
                 DT_LEFT | DT_SINGLELINE | DT_VCENTER);
        RECT body{x0, top + S(38), x1, top + S(150)};
        drawText(dc, L"Select an effect card in the chain to edit its parameters, mask and blend mode.",
                 body, kDim, fBody_, DT_LEFT | DT_WORDBREAK);
        RECT tip{x0, L.right.bottom - S(120), x1, L.right.bottom - S(20)};
        drawText(dc, L"Tip: click a tile in the library to add it, drag chain cards to reorder them, "
                     L"right-click a curve point to delete it.",
                 tip, kDim2, fSmall_, DT_LEFT | DT_WORDBREAK);
        paramContentH_ = 0.0f;
        return;
    }

    // Header -----------------------------------------------------------------
    std::wstring name = widen(def->name);
    RECT tr{x0, top - S(2), x1, top + S(28)};
    drawText(dc, elide(dc, fTitle_, name, tr.right - tr.left), tr, kText, fTitle_,
             DT_LEFT | DT_SINGLELINE | DT_VCENTER, false);

    RECT cat{x0, top + S(27), x1, top + S(43)};
    drawTracked(dc, this->tr(upperAscii(widen(def->category))), cat, kAccent, fTiny_, S(1));

    // The description wraps to as many lines as it needs, so the action row
    // below always has room instead of clipping the copy.
    std::wstring descText = widen(def->description);
    int descTop = top + S(46);
    int dh = tmax(S(15), textH(dc, fSmall_, descText, x1 - x0));
    RECT desc{x0, descTop, x1, descTop + dh};
    drawText(dc, descText, desc, kDim2, fSmall_, DT_LEFT | DT_WORDBREAK);

    const int rowY = desc.bottom + S(13);
    RECT en{x0, rowY, x0 + S(18), rowY + S(18)};
    drawCheck(dc, en, inst->enabled, inRect(en, hotX_, hotY_));
    RECT enl{en.right + S(9), rowY - S(4), x0 + S(150), rowY + S(22)};
    drawText(dc, L"Enabled", enl, inst->enabled ? kText : kDim, fBody_,
             DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    hits_.push_back({RECT{en.left, rowY - S(3), enl.right, rowY + S(21)},
                     HitKind::EffectEnable, 0, 0});

    // Action row: widths follow the label metrics with even padding, so the
    // text never touches the button edges.
    const int bh = S(26);
    const int btnTop = rowY - S(4);
    int bx = x1;
    auto smallBtn = [&](const wchar_t* label, HitKind kind) {
        int bw = textW(dc, fSmall_, label) + S(26);
        RECT r{bx - bw, btnTop, bx, btnTop + bh};
        bool hot = inRect(r, hotX_, hotY_);
        fillRound(dc, r, S(6), hot ? kBg3 : kBg2, hot ? kLine2 : kLine);
        drawText(dc, label, r, hot ? kText : RGB(206, 211, 221), fSmall_,
                 DT_CENTER | DT_SINGLELINE | DT_VCENTER);
        hits_.push_back({r, kind, 0, 0});
        bx = r.left - S(8);
    };
    smallBtn(L"Delete", HitKind::EffectDelete);
    smallBtn(L"Duplicate", HitKind::EffectDuplicate);
    smallBtn(L"Reset", HitKind::ParamReset);

    int sepY = btnTop + bh + S(9);
    RECT sep{x0, sepY, x1, sepY + 1};
    HBRUSH sb = CreateSolidBrush(kLine);
    FillRect(dc, &sep, sb);
    DeleteObject(sb);

    int viewTop = sepY + S(12);
    int viewBottom = L.right.bottom - S(10);
    // Own gutter for the scrollbar: content ends before it, so neither the
    // value labels nor the reset buttons are ever covered.
    int contentRight = x1 - S(12);
    RECT view{x0, viewTop, contentRight, viewBottom};
    paramView_ = view;
    int old = SaveDC(dc);
    IntersectClipRect(dc, view.left, view.top, view.right, view.bottom);

    int y = view.top - int(paramScroll_);
    int contentTop = y;
    int w = view.right - view.left;
    const int resetW = S(28);
    const int resetH = S(24);
    std::string currentGroup;

    // The red / green / blue curves are edited inside the single curve widget,
    // so they are not drawn as separate graphs.
    const bool hasCurveGroup = findParam(*def, "master") != nullptr;
    auto drawable = [&](int idx) {
        const ParamDef& pd = def->params[size_t(idx)];
        if (hasCurveGroup && pd.type == ParamType::Curve && pd.id != "master") return false;
        if (pd.type == ParamType::Text) return false;
        return true;
    };

    if(def->id == "cf.cube_lut") {
        RECT title{view.left,y,view.right,y+S(20)};
        drawText(dc,L"LUT PRESET / FILE",title,kDim,fHeading_,DT_LEFT|DT_SINGLELINE|DT_VCENTER);
        y+=S(24);
        RECT dropdown{view.left,y,view.right,y+S(29)};
        fillRound(dc,dropdown,S(5),kBg2,kLine2);
        std::string raw=inst->params["lutPath"].text;
        std::wstring filename=L"Identity (no LUT)";
        if(!raw.empty()) {
            int n=MultiByteToWideChar(CP_UTF8,0,raw.data(),int(raw.size()),nullptr,0);
            std::wstring path(size_t(tmax(0,n)),L'\0');
            if(n>0) MultiByteToWideChar(CP_UTF8,0,raw.data(),int(raw.size()),path.data(),n);
            size_t pos=path.find_last_of(L"\\/"); filename=pos==std::wstring::npos?path:path.substr(pos+1);
            if(GetFileAttributesW(path.c_str())==INVALID_FILE_ATTRIBUTES) filename=L"[Missing] "+filename;
        }
        drawText(dc,elide(dc,fSmall_,filename,view.right-view.left-S(26)),RECT{dropdown.left+S(8),dropdown.top,dropdown.right-S(20),dropdown.bottom},kText,fSmall_,DT_LEFT|DT_SINGLELINE|DT_VCENTER,false);
        drawText(dc,L"v",RECT{dropdown.right-S(20),dropdown.top,dropdown.right,dropdown.bottom},kDim,fSmall_,DT_CENTER|DT_SINGLELINE|DT_VCENTER);
        auto addHit=[&](RECT r,HitKind kind) {RECT c{tmax(r.left,view.left),tmax(r.top,view.top),tmin(r.right,view.right),tmin(r.bottom,view.bottom)}; if(c.right>c.left && c.bottom>c.top) hits_.push_back({c,kind,0,0});};
        addHit(dropdown,HitKind::LutPreset); y+=S(35);
        int gap=S(5),half=(view.right-view.left-gap)/2;
        auto button=[&](int x,int yy,const wchar_t* text,HitKind kind) {RECT r{x,yy,x+half,yy+S(26)}; fillRound(dc,r,S(4),kBg2,kLine); drawText(dc,text,r,kText,fSmall_,DT_CENTER|DT_SINGLELINE|DT_VCENTER); addHit(r,kind);};
        button(view.left,y,L"Load .cube",HitKind::LutLoad); button(view.left+half+gap,y,L"Save Look .cube",HitKind::LutSave); y+=S(30);
        button(view.left,y,L"Adobe Presets",HitKind::LutFolder); button(view.left+half+gap,y,L"My LUTs",HitKind::LutUserFolder); y+=S(32);
    }

    for (int i = 0; i < int(def->params.size()); ++i) {
        const ParamDef& pd = def->params[size_t(i)];
        if (!drawable(i)) continue;
        if (pd.group != currentGroup) {
            currentGroup = pd.group;
            y += S(12);
            if (currentGroup.empty()) currentGroup = "Parameters";
            RECT gr{view.left, y, view.right, y + S(22)};
            int groupIndex = def->id == "cf.color_remap" && currentGroup.size() == 7 && currentGroup.compare(0,6,"Range ") == 0 ? currentGroup[6]-'1' : -1;
            if (groupIndex >= 0 && groupIndex < 4) {
                std::wstring groupTitle = remapOpen_[groupIndex] ? L"v  " : L">  ";
                groupTitle += upperAscii(widen(currentGroup));
                drawText(dc, groupTitle, gr, kDim2, fHeading_, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
                RECT clickable{tmax(gr.left,view.left),tmax(gr.top,view.top),tmin(gr.right,view.right),tmin(gr.bottom,view.bottom)};
                if(clickable.right>clickable.left && clickable.bottom>clickable.top) hits_.push_back({clickable,HitKind::ParamGroup,groupIndex,0});
            } else drawText(dc, upperAscii(widen(currentGroup)), gr, kDim2, fHeading_, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
            RECT gl{view.left, y + S(32), view.right, y + S(33)};
            HBRUSH g = CreateSolidBrush(kLine);
            FillRect(dc, &gl, g);
            DeleteObject(g);
            y += S(44);
        }
        if (def->id == "cf.color_remap" && currentGroup.size()==7 && currentGroup.compare(0,6,"Range ")==0) {
            int groupIndex=currentGroup[6]-'1';
            if(groupIndex>=0 && groupIndex<4 && !remapOpen_[groupIndex]) continue;
        }
        int h = 0;
        ParamValue& pv = inst->params[pd.id];
        size_t hitStart=hits_.size();
        drawParamWidget(dc, *def, pd, inst, pv, view.left, y, w, i, h);
        for(size_t k=hitStart;k<hits_.size();++k) {
            RECT& r=hits_[k].r; r.left=tmax(r.left,view.left); r.top=tmax(r.top,view.top);
            r.right=tmin(r.right,view.right); r.bottom=tmin(r.bottom,view.bottom);
        }
        y += h;
    }

    // Output ---------------------------------------------------------------
    y += S(18);
    {
        RECT gr{view.left, y, view.right, y + S(22)};
        drawText(dc, L"OUTPUT", gr, kDim2, fHeading_, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
        RECT gl{view.left, y + S(32), view.right, y + S(33)};
        HBRUSH g = CreateSolidBrush(kLine);
        FillRect(dc, &gl, g);
        DeleteObject(g);
        y += S(44);
    }
    {
        RECT lab{view.left, y, view.right - resetW - S(6), y + S(20)};
        drawText(dc, L"Mix", lab, kDim, fBody_, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
        wchar_t buf[16];
        std::swprintf(buf, 16, L"%d%%", int(std::lround(inst->mix * 100.0f)));
        RECT val{view.left, y, view.right - resetW - S(6), y + S(20)};
        drawText(dc, buf, val, kText, fBold_, DT_RIGHT | DT_SINGLELINE | DT_VCENTER);
        resetButton(dc, RECT{view.right - resetW, y + S(1), view.right, y + S(1) + resetH},
                    ResetMix, 0);
        RECT sl{view.left, y + S(24), view.right, y + S(42)};
        bool hot = inRect(sl, hotX_, hotY_) ||
                   (drag_ == Drag::Param && dragParam_ == -2);
        drawSlider(dc, sl, inst->mix, kAccent, hot);
        hits_.push_back({RECT{sl.left, y + S(18), sl.right, y + S(48)},
                         HitKind::MixSlider, 0, 0});
        y += S(52);
    }
    {
        RECT lab{view.left, y, view.right - resetW - S(6), y + S(20)};
        drawText(dc, L"Blend Mode", lab, kDim, fBody_, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
        resetButton(dc, RECT{view.right - resetW, y + S(1), view.right, y + S(1) + resetH},
                    ResetBlend, 0);
        RECT box{view.left, y + S(24), view.right, y + S(54)};
        fillRound(dc, box, S(6), inRect(box, hotX_, hotY_) ? kBg3 : kBg2, kLine);
        drawText(dc, widen(blendModeNames()[size_t(inst->blend)]),
                 RECT{box.left + S(12), box.top, box.right - S(28), box.bottom}, kText,
                 fBody_, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
        drawText(dc, L"v", RECT{box.right - S(22), box.top, box.right - S(10), box.bottom},
                 kDim, fBody_, DT_CENTER | DT_SINGLELINE | DT_VCENTER);
        hits_.push_back({box, HitKind::BlendChoice, 0, 0});
        y += S(64);
    }

    // Mask -----------------------------------------------------------------
    MaskSettings& m = inst->mask;
    y += S(18);
    {
        RECT gr{view.left, y, view.right, y + S(22)};
        drawText(dc, L"MASK", gr, kDim2, fHeading_, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
        RECT gl{view.left, y + S(32), view.right, y + S(33)};
        HBRUSH g = CreateSolidBrush(kLine);
        FillRect(dc, &gl, g);
        DeleteObject(g);
        y += S(40);
    }

    auto maskSlider = [&](const wchar_t* label, float& value, float mn, float mx,
                          HitKind kind, int resetTarget) {
        RECT lab{view.left, y, view.right - resetW - S(6), y + S(20)};
        drawText(dc, label, lab, kDim, fBody_, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
        wchar_t buf[24];
        std::swprintf(buf, 24, L"%.2f", double(value));
        RECT val{view.left, y, view.right - resetW - S(6), y + S(20)};
        drawText(dc, buf, val, kText, fBold_, DT_RIGHT | DT_SINGLELINE | DT_VCENTER);
        resetButton(dc, RECT{view.right - resetW, y + S(1), view.right, y + S(1) + resetH},
                    resetTarget, 0);
        RECT sl{view.left, y + S(24), view.right, y + S(42)};
        float t = (mx - mn) > 1e-6f ? (value - mn) / (mx - mn) : 0.0f;
        bool hot = inRect(sl, hotX_, hotY_) || (drag_ == Drag::Param && dragMask_ == int(kind));
        drawSlider(dc, sl, t, kAccent2, hot);
        hits_.push_back({RECT{sl.left, y + S(18), sl.right, y + S(48)}, kind, 0, 0});
        y += S(52);
    };

    auto maskCheck = [&](const wchar_t* label, bool& value, HitKind kind) {
        RECT cb{view.left, y + S(2), view.left + S(18), y + S(20)};
        drawCheck(dc, cb, value, inRect(cb, hotX_, hotY_));
        RECT lb{cb.right + S(8), y - S(2), view.right - resetW - S(6), y + S(22)};
        drawText(dc, label, lb, value ? kText : kDim, fBody_,
                 DT_LEFT | DT_SINGLELINE | DT_VCENTER);
        hits_.push_back({RECT{cb.left, y - S(2), lb.right, y + S(22)}, kind, 0, 0});
        y += S(30);
    };

    auto pointPad = [&](const wchar_t* label, Vec2& value, HitKind kind, int resetTarget) {
        RECT lab{view.left, y, view.right - resetW - S(6), y + S(20)};
        wchar_t buf[64];
        std::swprintf(buf, 64, L"%s  %.2f / %.2f", label, double(value.x), double(value.y));
        drawText(dc, buf, lab, kDim, fBody_, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
        resetButton(dc, RECT{view.right - resetW, y + S(1), view.right, y + S(1) + resetH},
                    resetTarget, 0);
        int pw = tmin(view.right - view.left, S(210));
        RECT pad{view.left, y + S(24), view.left + pw, y + S(24) + S(84)};
        fillRound(dc, pad, S(5), kBg2, kLine);
        RECT inner{pad.left + S(2), pad.top + S(2), pad.right - S(2), pad.bottom - S(2)};
        HPEN gp = CreatePen(PS_SOLID, 1, kLine);
        HGDIOBJ op = SelectObject(dc, gp);
        int mx = (inner.left + inner.right) / 2;
        int my = (inner.top + inner.bottom) / 2;
        MoveToEx(dc, mx, inner.top, nullptr);
        LineTo(dc, mx, inner.bottom);
        MoveToEx(dc, inner.left, my, nullptr);
        LineTo(dc, inner.right, my);
        int px = inner.left + int((inner.right - inner.left) * clampf(value.x, 0.0f, 1.0f));
        int py = inner.top + int((inner.bottom - inner.top) * clampf(value.y, 0.0f, 1.0f));
        HBRUSH b = CreateSolidBrush(kAccent2);
        HGDIOBJ ob = SelectObject(dc, b);
        Ellipse(dc, px - S(6), py - S(6), px + S(6), py + S(6));
        SelectObject(dc, ob);
        SelectObject(dc, op);
        DeleteObject(b);
        DeleteObject(gp);
        hits_.push_back({inner, kind, 0, 0});
        y += S(112);
    };

    maskCheck(L"Luma Mask", m.enabled, HitKind::MaskEnable);
    if (m.enabled) {
        maskSlider(L"Shadow Limit", m.lumaLow, 0.0f, 1.0f, HitKind::MaskLumaLow, ResetMaskLumaLow);
        maskSlider(L"Highlight Limit", m.lumaHigh, 0.0f, 1.0f, HitKind::MaskLumaHigh, ResetMaskLumaHigh);
        maskSlider(L"Feather", m.lumaFeather, 0.0f, 0.5f, HitKind::MaskLumaFeather, ResetMaskLumaFeather);
        maskCheck(L"Invert Luma Mask", m.invert, HitKind::MaskLumaInvert);
    }
    maskCheck(L"Radial Mask", m.radialEnabled, HitKind::MaskRadialEnable);
    if (m.radialEnabled) {
        pointPad(L"Center", m.radialCenter, HitKind::MaskRadialCenter, ResetMaskRadialCenter);
        maskSlider(L"Radius", m.radialRadius, 0.01f, 1.5f, HitKind::MaskRadialRadius, ResetMaskRadialRadius);
        maskSlider(L"Feather", m.radialFeather, 0.0f, 1.0f, HitKind::MaskRadialFeather, ResetMaskRadialFeather);
        maskCheck(L"Invert Radial Mask", m.radialInvert, HitKind::MaskRadialInvert);
    }
    maskCheck(L"Linear Mask", m.linearEnabled, HitKind::MaskLinearEnable);
    if (m.linearEnabled) {
        pointPad(L"Start", m.linearStart, HitKind::MaskLinearStart, ResetMaskLinearStart);
        pointPad(L"End", m.linearEnd, HitKind::MaskLinearEnd, ResetMaskLinearEnd);
        maskSlider(L"Feather", m.linearFeather, 0.0f, 1.0f, HitKind::MaskLinearFeather, ResetMaskLinearFeather);
        maskCheck(L"Invert Linear Mask", m.linearInvert, HitKind::MaskLinearInvert);
    }
    y += S(14);

    int contentH = y - contentTop;
    paramContentH_ = float(contentH);
    RestoreDC(dc, old);

    int viewH = view.bottom - view.top;
    float maxScroll = tmax(0.0f, paramContentH_ - float(viewH));
    paramScroll_ = clampf(paramScroll_, 0.0f, maxScroll);
    if (maxScroll > 0.0f) {
        float frac = float(viewH) / tmax(1.0f, paramContentH_);
        int th = tmax(S(28), int(frac * viewH));
        int ty = view.top + int((viewH - th) * clampf(paramScroll_ / maxScroll, 0.0f, 1.0f));
        const int barX = view.right + S(7);
        RECT track{barX, view.top, barX + S(5), view.bottom};
        fillRound(dc, track, S(2), kBg2, kBg2);
        RECT sb{barX, ty, barX + S(5), ty + th};
        fillRound(dc, sb, S(2), kLine2, kLine2);
    }
}

void App::drawParamWidget(HDC dc, const EffectDefinition& def, const ParamDef& pd,
                          EffectInstance* inst, ParamValue& pv, int x, int y, int w,
                          int paramIndex, int& outHeight) {
    std::wstring label = tr(widen(pd.label));
    const int resetW = S(28);
    const int resetH = S(24);
    const int labelW = w - resetW - S(8);

    auto resetAt = [&](int rowY) {
        resetButton(dc, RECT{x + w - resetW, rowY + S(1), x + w, rowY + S(1) + resetH},
                    ResetParam, paramIndex);
    };

    // Editable number field with its two step arrows. Returns the field rect so
    // the caller can lay the label out against it.
    const int fieldW = S(58);
    const int arrowW = S(15);
    const int fieldH = S(22);
    auto counter = [&](int rightEdge, int rowY) -> RECT {
        RECT fbox{rightEdge - fieldW - arrowW, rowY, rightEdge - arrowW, rowY + fieldH};
        RECT arrows{rightEdge - arrowW, rowY, rightEdge, rowY + fieldH};
        RECT up{arrows.left, rowY, arrows.right, rowY + fieldH / 2};
        RECT dn{arrows.left, rowY + fieldH / 2, arrows.right, rowY + fieldH};
        const bool editing = (editParam_ == paramIndex);

        fillRound(dc, fbox, S(4), editing ? RGB(22, 24, 30) : kBg2,
                  editing ? kAccent : kLine);
        std::wstring shown = editing ? editBuf_ : formatValue(pd, pv);
        RECT tr{fbox.left + S(6), fbox.top, fbox.right - S(6), fbox.bottom};
        drawText(dc, shown, tr, editing ? kText : kAccent, fBold_,
                 (editing ? DT_LEFT : DT_RIGHT) | DT_SINGLELINE | DT_VCENTER);
        if (editing) {
            int cx = fbox.left + S(6) + textW(dc, fBold_, shown) + S(1);
            RECT caret{cx, fbox.top + S(4), cx + tmax(1, S(1)), fbox.bottom - S(4)};
            HBRUSH cb = CreateSolidBrush(kAccent);
            FillRect(dc, &caret, cb);
            DeleteObject(cb);
        }

        fillRound(dc, arrows, S(4), kBg2, kLine);
        RECT div{arrows.left, rowY + fieldH / 2, arrows.right, rowY + fieldH / 2 + 1};
        HBRUSH db = CreateSolidBrush(kLine);
        FillRect(dc, &div, db);
        DeleteObject(db);

        auto arrow = [&](RECT r, bool upward) {
            const bool hot = inRect(r, hotX_, hotY_);
            if (hot) fillRound(dc, r, S(3), kBg3, kBg3);
            const int acx = (r.left + r.right) / 2;
            const int acy = (r.top + r.bottom) / 2;
            const int hw = S(3), hh = S(2);
            POINT pts[3];
            if (upward) {
                pts[0] = {acx, acy - hh};
                pts[1] = {acx - hw, acy + hh};
                pts[2] = {acx + hw, acy + hh};
            } else {
                pts[0] = {acx, acy + hh};
                pts[1] = {acx - hw, acy - hh};
                pts[2] = {acx + hw, acy - hh};
            }
            HBRUSH ab = CreateSolidBrush(hot ? kAccent : kDim);
            HGDIOBJ aob = SelectObject(dc, ab);
            HGDIOBJ aop = SelectObject(dc, GetStockObject(NULL_PEN));
            Polygon(dc, pts, 3);
            SelectObject(dc, aob);
            SelectObject(dc, aop);
            DeleteObject(ab);
        };
        arrow(up, true);
        arrow(dn, false);

        hits_.push_back({fbox, HitKind::ParamValueEdit, paramIndex, 0});
        hits_.push_back({up, HitKind::ParamStepUp, paramIndex, 0});
        hits_.push_back({dn, HitKind::ParamStepDown, paramIndex, 0});
        return fbox;
    };

    switch (pd.type) {
        case ParamType::Info: {
            drawText(dc, label, RECT{x, y, x + w, y + S(24)}, kDim2, fSmall_,
                     DT_LEFT | DT_SINGLELINE | DT_VCENTER);
            outHeight = S(28);
            break;
        }
        case ParamType::Bool: {
            RECT cb{x, y + S(3), x + S(18), y + S(21)};
            drawCheck(dc, cb, pv.b, inRect(cb, hotX_, hotY_));
            RECT lb{cb.right + S(10), y, x + labelW, y + S(26)};
            drawText(dc, label, lb, pv.b ? kText : kDim, fBody_,
                     DT_LEFT | DT_SINGLELINE | DT_VCENTER);
            hits_.push_back({RECT{cb.left, y, lb.right, y + S(26)}, HitKind::ParamCheck,
                             paramIndex, 0});
            resetAt(y + S(2));
            outHeight = S(34);
            break;
        }
        case ParamType::Choice: {
            RECT lab{x, y, x + labelW, y + S(20)};
            drawText(dc, label, lab, kDim, fBody_, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
            resetAt(y);
            RECT box{x, y + S(32), x + w, y + S(62)};
            bool hot = inRect(box, hotX_, hotY_);
            fillRound(dc, box, S(6), hot ? kBg3 : kBg2, hot ? kLine2 : kLine);
            int ci = tmax(0, tmin(int(pd.choices.size()) - 1, pv.i));
            std::wstring val = pd.choices.empty() ? L"" : widen(pd.choices[size_t(ci)]);
            drawText(dc, elide(dc, fBody_, val, w - S(44)),
                     RECT{box.left + S(12), box.top, box.right - S(28), box.bottom},
                     kText, fBody_, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
            drawText(dc, L"v", RECT{box.right - S(22), box.top, box.right - S(10), box.bottom},
                     kDim, fBody_, DT_CENTER | DT_SINGLELINE | DT_VCENTER);
            hits_.push_back({box, HitKind::ParamChoice, paramIndex, 0});
            outHeight = S(70);
            break;
        }
        case ParamType::Color: {
            RECT lab{x, y, x + labelW - S(96), y + S(26)};
            drawText(dc, label, lab, kDim, fBody_, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
            RECT sw{x + w - resetW - S(94), y + S(3), x + w - resetW - S(50), y + S(23)};
            HBRUSH b = CreateSolidBrush(RGB(int(saturate(pv.color.r) * 255),
                                            int(saturate(pv.color.g) * 255),
                                            int(saturate(pv.color.b) * 255)));
            HPEN p = CreatePen(PS_SOLID, 1, kLine2);
            HGDIOBJ ob = SelectObject(dc, b);
            HGDIOBJ op = SelectObject(dc, p);
            Rectangle(dc, sw.left, sw.top, sw.right, sw.bottom);
            SelectObject(dc, ob);
            SelectObject(dc, op);
            DeleteObject(b);
            DeleteObject(p);
            wchar_t hex[16];
            std::swprintf(hex, 16, L"#%02X%02X%02X", Image::toU8(pv.color.r),
                          Image::toU8(pv.color.g), Image::toU8(pv.color.b));
            RECT ht{sw.right + S(6), y, x + w - resetW - S(6), y + S(26)};
            drawText(dc, hex, ht, kDim, fTiny_, DT_RIGHT | DT_SINGLELINE | DT_VCENTER);
            hits_.push_back({RECT{x, y, x + w - resetW - S(2), y + S(26)}, HitKind::ParamColor,
                             paramIndex, 0});
            resetAt(y + S(3));
            outHeight = S(34);
            break;
        }
        case ParamType::ColorWheel: {
            RECT lab{x, y, x + labelW, y + S(20)};
            drawText(dc, label, lab, kDim, fBody_, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
            resetAt(y);
            RECT pick{x+w-S(91),y,x+w-S(34),y+S(22)};
            fillRound(dc,pick,S(4),pickParam_==paramIndex ? mixColor(kBg2,kAccent,0.25f) : kBg2,kLine2);
            drawText(dc,L"PICK",pick,kDim,fTiny_,DT_CENTER|DT_SINGLELINE|DT_VCENTER);
            if(pick.bottom > paramView_.top && pick.top < paramView_.bottom) {
                RECT clipped{tmax(pick.left,paramView_.left),tmax(pick.top,paramView_.top),tmin(pick.right,paramView_.right),tmin(pick.bottom,paramView_.bottom)};
                hits_.push_back({clipped,HitKind::ParamPick,paramIndex,0});
            }
            const int size = S(90);            // wheel diameter
            const int ringGap = S(4);          // gap between wheel and rings
            const int ringW = S(11);           // half ring thickness
            const float gapAng = 0.10f;        // visible break between the halves
            const int outer = size + 2 * (ringGap + ringW);
            RECT box{x, y + S(32), x + outer, y + S(32) + outer};
            // The wheel sits inside the two half rings.
            RECT wr{box.left + ringGap + ringW, box.top + ringGap + ringW,
                    box.right - ringGap - ringW, box.bottom - ringGap - ringW};

            const float centre = outer * 0.5f;
            const float rWheel = size * 0.5f - 0.5f;
            const float rMid = rWheel + float(ringGap) + float(ringW) * 0.5f;
            const float capR = float(ringW) * 0.5f;
            const float hueNow = rgbToHsv(pv.color.rgb()).r;

            // One shaded sample of the disc or of one half ring; four of them are
            // averaged per pixel so the wheel edge and the ring ends are smooth.
            auto shade = [&](float sx, float sy, float hue, float& cr, float& cg, float& cb) {
                cr = 19.0f / 255.0f;
                cg = 21.0f / 255.0f;
                cb = 26.0f / 255.0f;
                const float dx = sx - centre;
                const float dy = sy - centre;
                const float dist = std::sqrt(dx * dx + dy * dy);
                float ang = std::atan2(dy, dx);
                if (ang < 0.0f) ang += 2.0f * kPi;
                if (dist <= rWheel) {
                    const Vec3 rgb = hsvToRgb({ang / (2.0f * kPi), 1.0f, 1.0f});
                    const float sat = clampf(dist / rWheel, 0.0f, 1.0f);
                    cr = 0.5f + (rgb.r - 0.5f) * sat;
                    cg = 0.5f + (rgb.g - 0.5f) * sat;
                    cb = 0.5f + (rgb.b - 0.5f) * sat;
                    return;
                }
                // Half rings: an arc band closed by round caps at both ends.
                const bool bottom = ang < kPi;
                const float a0 = bottom ? gapAng : kPi + gapAng;
                const float a1 = bottom ? kPi - gapAng : 2.0f * kPi - gapAng;
                bool inside = false;
                float t = 0.0f;
                if (ang >= a0 && ang <= a1 && std::fabs(dist - rMid) <= capR) {
                    inside = true;
                    t = (ang - a0) / (a1 - a0);
                } else {
                    const float e0x = std::cos(a0) * rMid;
                    const float e0y = std::sin(a0) * rMid;
                    const float e1x = std::cos(a1) * rMid;
                    const float e1y = std::sin(a1) * rMid;
                    if ((dx - e0x) * (dx - e0x) + (dy - e0y) * (dy - e0y) <= capR * capR) {
                        inside = true;
                        t = 0.0f;
                    } else if ((dx - e1x) * (dx - e1x) + (dy - e1y) * (dy - e1y) <= capR * capR) {
                        inside = true;
                        t = 1.0f;
                    }
                }
                if (!inside) return;
                if (bottom) {
                    // Brightness: black on the left, white on the right.
                    // Starts at a dark grey: a pure black end would vanish into the
                    // panel background and look like a gap in the ring.
                    const float tb = 1.0f - t;
                    cr = cg = cb = 0.18f + 0.82f * tb;
                } else {
                    // Saturation: grey on the left, the picked colour on the right.
                    const Vec3 hc = hsvToRgb({hue, 1.0f, 1.0f});
                    cr = 0.5f + (hc.r - 0.5f) * t;
                    cg = 0.5f + (hc.g - 0.5f) * t;
                    cb = 0.5f + (hc.b - 0.5f) * t;
                }
            };

            auto rebuildWheel = [&](float hue, bool ringsOnly) {
                if (!wheelBits_) return;
                uint32_t* px = reinterpret_cast<uint32_t*>(wheelBits_);
                const float skipBelow = rMid - capR - 2.0f;
                for (int yy = 0; yy < outer; ++yy) {
                    for (int xx = 0; xx < outer; ++xx) {
                        if (ringsOnly) {
                            const float dx = (float(xx) + 0.5f) - centre;
                            const float dy = (float(yy) + 0.5f) - centre;
                            if (dx * dx + dy * dy < skipBelow * skipBelow) continue;
                        }
                        float r = 0.0f, g = 0.0f, b = 0.0f;
                        for (int s = 0; s < 16; ++s) {
                            float cr = 0.0f, cg = 0.0f, cb = 0.0f;
                            shade(float(xx) + (float(s % 4) + 0.5f) * 0.25f,
                                  float(yy) + (float(s / 4) + 0.5f) * 0.25f, hue, cr, cg, cb);
                            r += cr;
                            g += cg;
                            b += cb;
                        }
                        px[size_t(yy) * outer + xx] =
                            (uint32_t(255) << 24) |
                            (uint32_t(Image::toU8(r * 0.0625f)) << 16) |
                            (uint32_t(Image::toU8(g * 0.0625f)) << 8) |
                            uint32_t(Image::toU8(b * 0.0625f));
                    }
                }
            };

            if (wheelBmp_ && wheelBmpSize_ != outer) {
                DeleteObject(wheelBmp_);
                wheelBmp_ = nullptr;
                wheelBits_ = nullptr;
            }
            if (!wheelBmp_) {
                BITMAPINFO bi{};
                bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
                bi.bmiHeader.biWidth = outer;
                bi.bmiHeader.biHeight = -outer;
                bi.bmiHeader.biPlanes = 1;
                bi.bmiHeader.biBitCount = 32;
                bi.bmiHeader.biCompression = BI_RGB;
                void* bits = nullptr;
                wheelBmp_ = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
                if (wheelBmp_ && bits) {
                    wheelBits_ = bits;
                    rebuildWheel(hueNow, false);
                    wheelBmpSize_ = outer;
                    wheelBmpHue_ = hueNow;
                }
            } else if (std::fabs(hueNow - wheelBmpHue_) > 0.002f) {
                // The saturation ring follows the picked colour; only its band is
                // repainted, the disc and the brightness ring stay untouched.
                rebuildWheel(hueNow, true);
                wheelBmpHue_ = hueNow;
            }
            if (wheelBmp_) {
                HDC mem = CreateCompatibleDC(dc);
                HGDIOBJ oldSel = SelectObject(mem, wheelBmp_);
                BitBlt(dc, box.left, box.top, outer, outer, mem, 0, 0, SRCCOPY);
                SelectObject(mem, oldSel);
                DeleteDC(mem);
            }

            const Vec3 d{pv.color.r - 0.5f, pv.color.g - 0.5f, pv.color.b - 0.5f};
            // The tint is a grey level plus the hue vector; level and chroma are
            // read back as mid range and half span, which is exact. The radius is
            // exactly the one the drag code uses, so the handle sits on the
            // cursor instead of drifting or jumping to the other side.
            const Vec3 hsl = rgbToHsl({pv.color.r, pv.color.g, pv.color.b});
            const float level = clampf(hsl.b, 0.0f, 1.0f);   // brightness ring
            const float sat = clampf(hsl.g, 0.0f, 1.0f);     // saturation ring
            const float hue = hueNow;
            const int cx = (wr.left + wr.right) / 2;
            const int cy = (wr.top + wr.bottom) / 2;
            const int rad = tmax(1, (wr.right - wr.left) / 2 - S(1));
            int mx = cx + int(std::cos(hue * 2.0f * kPi) * sat * rad);
            int my = cy + int(std::sin(hue * 2.0f * kPi) * sat * rad);
            // Shared antialiased marker geometry for wheel and rings.
            auto marker = [&](int px, int py, int radius, COLORREF fill, float width) {
                Gdiplus::Graphics g(dc);
                g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
                Gdiplus::SolidBrush brush(Gdiplus::Color(255,GetRValue(fill),GetGValue(fill),GetBValue(fill)));
                Gdiplus::Pen pen(Gdiplus::Color(255,10,11,14),width);
                g.FillEllipse(&brush,px-radius,py-radius,radius*2,radius*2);
                g.DrawEllipse(&pen,px-radius,py-radius,radius*2,radius*2);
            };
            marker(mx,my,S(5),RGB(225,229,236),float(tmax(1,S(1))));
            auto ringDot = [&](float angle) {
                int dxp = cx + int(std::cos(angle)*rMid), dyp = cy + int(std::sin(angle)*rMid);
                marker(dxp,dyp,tmax(2,S(2)),RGB(180,188,201),1.0f);
            };
            // Brightness runs left (0) to right (1) along the bottom half, the
            // saturation ring the same along the top half.
            auto ringAngle = [&](float t, bool bottom) {
                const float a0 = bottom ? gapAng : kPi + gapAng;
                const float a1 = bottom ? kPi - gapAng : 2.0f * kPi - gapAng;
                const float tt = clampf(t, 0.0f, 1.0f);
                return bottom ? (a1 - tt * (a1 - a0)) : (a0 + tt * (a1 - a0));
            };
            ringDot(ringAngle(level, true));
            ringDot(ringAngle(sat, false));

            int tx = box.right + S(10);
            wchar_t buf[64];
            std::swprintf(buf, 64, L"R   %+.2f", double(d.r * 2.0f));
            drawText(dc, buf, RECT{tx, y + S(40), x + w, y + S(62)}, RGB(226, 116, 106),
                     fBody_, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
            std::swprintf(buf, 64, L"G   %+.2f", double(d.g * 2.0f));
            drawText(dc, buf, RECT{tx, y + S(62), x + w, y + S(84)}, RGB(126, 200, 132),
                     fBody_, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
            std::swprintf(buf, 64, L"B   %+.2f", double(d.b * 2.0f));
            drawText(dc, buf, RECT{tx, y + S(84), x + w, y + S(106)}, RGB(112, 156, 236),
                     fBody_, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
            RECT hint{tx, y + S(108), x + w, y + S(140)};
            drawText(dc, L"Drag to tint\nRings: brightness, saturation",
                     hint, kDim2, fTiny_, DT_LEFT | DT_WORDBREAK);
            hits_.push_back({box, HitKind::ParamWheel, paramIndex, 0});
            outHeight = S(154);
            break;
        }
        case ParamType::Curve: {
            // One graph for master and RGB. The channel buttons switch what the
            // preview (and the point handles) refer to, instead of stacking a
            // separate graph for every channel.
            const bool grouped = findParam(def, "master") != nullptr;
            int channelIndex[4] = {paramIndex, -1, -1, -1};
            if (grouped) {
                const char* ids[4] = {"master", "red", "green", "blue"};
                for (int c = 0; c < 4; ++c) {
                    channelIndex[c] = -1;
                    for (int k = 0; k < int(def.params.size()); ++k)
                        if (def.params[size_t(k)].id == ids[c]) channelIndex[c] = k;
                }
            }
            int channel = grouped ? tmax(0, tmin(3, curveChannel_)) : 0;
            if (channelIndex[channel] < 0) channel = 0;
            const int activeIndex = channelIndex[channel] >= 0 ? channelIndex[channel] : paramIndex;
            const ParamDef& activePd = def.params[size_t(activeIndex)];
            ParamValue& activePv = (inst && activePd.id != pd.id) ? inst->params[activePd.id] : pv;
            const COLORREF col = curveChannelColor(channel);

            RECT lab{x, y, x + labelW, y + S(24)};
            drawText(dc, L"Curve", lab, kDim, fBody_, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
            resetAt(y);

            int boxTop = y + S(32);
            if (grouped && channelIndex[1] >= 0) {
                const wchar_t* names[4] = {L"MASTER", L"R", L"G", L"B"};
                int tx = x;
                for (int c = 0; c < 4; ++c) {
                    if (channelIndex[c] < 0) continue;
                    int bw = tmax(S(30), textW(dc, fSmall_, names[c]) + S(18));
                    RECT b{tx, boxTop, tx + bw, boxTop + S(22)};
                    bool active = (c == channel);
                    COLORREF cc = curveChannelColor(c);
                    fillRound(dc, b, S(5), active ? mixColor(kBg2, cc, 0.26f) : kBg2,
                              active ? cc : kLine);
                    drawText(dc, names[c], b, active ? RGB(240, 242, 247) : kDim,
                             active ? fBold_ : fSmall_,
                             DT_CENTER | DT_SINGLELINE | DT_VCENTER);
                    hits_.push_back({b, HitKind::ParamCurveChannel, paramIndex, c});
                    tx = b.right + S(4);
                }
                boxTop += S(30);
            }

            // 1:1 editing area, centred in the panel.
            const int side = tmin(w, S(300));
            const int boxX = x + (w - side) / 2;
            RECT box{boxX, boxTop, boxX + side, boxTop + side};
            fillRound(dc, box, S(6), RGB(13, 14, 18), kLine);
            RECT g{box.left + S(7), box.top + S(7), box.right - S(7), box.bottom - S(7)};
            HPEN gp = CreatePen(PS_SOLID, 1, RGB(33, 36, 44));
            HGDIOBJ op = SelectObject(dc, gp);
            for (int i = 1; i < 4; ++i) {
                int gx = g.left + (g.right - g.left) * i / 4;
                int gy = g.top + (g.bottom - g.top) * i / 4;
                MoveToEx(dc, gx, g.top, nullptr); LineTo(dc, gx, g.bottom);
                MoveToEx(dc, g.left, gy, nullptr); LineTo(dc, g.right, gy);
            }
            MoveToEx(dc, g.left, g.bottom, nullptr);
            LineTo(dc, g.right, g.top);
            SelectObject(dc, op);
            DeleteObject(gp);

            const auto& pts = activePv.curve;
            const int gw = tmax(1, int(g.right - g.left));
            const int gh = tmax(1, int(g.bottom - g.top));

            // Faint guide through the editable points. Both lines are drawn as
            // a single polyline, which avoids the staircase of per-pixel
            // segments.
            std::vector<POINT> guide;
            guide.reserve(size_t(gw) + 1);
            for (int px = 0; px <= gw; ++px) {
                float t = float(px) / float(gw);
                float v = clampf(evaluateCurve(pts, t), 0.0f, 1.0f);
                guide.push_back(POINT{g.left + px, g.bottom - int(gh * v)});
            }
            auto smoothLine = [&](const std::vector<POINT>& points, COLORREF color, float width) {
                if (points.size() < 2) return;
                std::vector<Gdiplus::PointF> path;
                path.reserve(points.size());
                for (const auto& pt : points) path.emplace_back(float(pt.x), float(pt.y));
                Gdiplus::Graphics graphics(dc);
                graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
                Gdiplus::Pen pen(Gdiplus::Color(255, GetRValue(color), GetGValue(color), GetBValue(color)), width);
                pen.SetLineJoin(Gdiplus::LineJoinRound);
                graphics.DrawLines(&pen, path.data(), int(path.size()));
            };
            smoothLine(guide, RGB(78,84,98), 1.0f);

            // Composite result: the parametric sliders shape this line.
            std::vector<POINT> line;
            line.reserve(size_t(gw) + 1);
            for (int px = 0; px <= gw; ++px) {
                float t = float(px) / float(gw);
                float v = inst ? curveTransfer(*inst, channel, t)
                               : clampf(evaluateCurve(pts, t), 0.0f, 1.0f);
                line.push_back(POINT{g.left + px, g.bottom - int(gh * clampf(v, 0.0f, 1.0f))});
            }
            smoothLine(line, col, float(tmax(2, S(2))));

            // Registered before the handles so the points win the hit test.
            hits_.push_back({g, HitKind::ParamCurve, activeIndex, 0});
            for (int i = 0; i < int(pts.size()); ++i) {
                int px = g.left + int(clampf(pts[size_t(i)].x, 0.0f, 1.0f) * gw);
                int py = g.bottom - int(clampf(pts[size_t(i)].y, 0.0f, 1.0f) * gh);
                bool active = (drag_ == Drag::CurvePoint && dragParam_ == activeIndex &&
                               dragIndex_ == i);
                int rr = active ? S(6) : S(5);
                COLORREF hc = active ? col : RGB(240,243,248);
                Gdiplus::Graphics hg(dc);
                hg.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
                Gdiplus::SolidBrush brush(Gdiplus::Color(255, GetRValue(hc), GetGValue(hc), GetBValue(hc)));
                Gdiplus::Pen pen(Gdiplus::Color(255,18,19,23), 1.0f);
                hg.FillEllipse(&brush, px-rr, py-rr, rr*2, rr*2);
                hg.DrawEllipse(&pen, px-rr, py-rr, rr*2, rr*2);
                RECT hr{px - S(9), py - S(9), px + S(9), py + S(9)};
                hits_.push_back({hr, HitKind::ParamCurvePoint, activeIndex, i});
            }
            outHeight = (boxTop - y) + side + S(14);
            break;
        }
        case ParamType::Gradient: {
            RECT lab{x, y, x + labelW - S(64), y + S(20)};
            drawText(dc, label, lab, kDim, fBody_, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
            RECT add{x + w - resetW - S(62), y, x + w - resetW - S(38), y + S(20)};
            RECT del{x + w - resetW - S(34), y, x + w - resetW - S(10), y + S(20)};
            fillRound(dc, add, S(4), kBg2, kLine);
            fillRound(dc, del, S(4), kBg2, kLine);
            drawText(dc, L"+", add, kText, fBold_, DT_CENTER | DT_SINGLELINE | DT_VCENTER);
            drawText(dc, L"-", del, kText, fBold_, DT_CENTER | DT_SINGLELINE | DT_VCENTER);
            hits_.push_back({add, HitKind::ParamGradientAdd, paramIndex, 0});
            hits_.push_back({del, HitKind::ParamGradientRemove, paramIndex, 0});
            resetAt(y);
            RECT bar{x, y + S(32), x + w, y + S(58)};
            int steps = tmax(16, (bar.right - bar.left) / S(4));
            for (int i = 0; i < steps; ++i) {
                float t0 = float(i) / steps;
                float t1 = float(i + 1) / steps;
                Vec4 c = gradientAt(pv.gradient, (t0 + t1) * 0.5f);
                RECT seg{bar.left + int((bar.right - bar.left) * t0), bar.top,
                         bar.left + int((bar.right - bar.left) * t1) + 1, bar.bottom};
                HBRUSH b = CreateSolidBrush(RGB(Image::toU8(c.r), Image::toU8(c.g),
                                                Image::toU8(c.b)));
                FillRect(dc, &seg, b);
                DeleteObject(b);
            }
            HPEN bp = CreatePen(PS_SOLID, 1, kLine2);
            HGDIOBJ obp = SelectObject(dc, bp);
            HGDIOBJ obr = SelectObject(dc, GetStockObject(NULL_BRUSH));
            Rectangle(dc, bar.left, bar.top, bar.right, bar.bottom);
            SelectObject(dc, obp);
            SelectObject(dc, obr);
            DeleteObject(bp);
            hits_.push_back({bar, HitKind::ParamGradient, paramIndex, 0});
            for (int i = 0; i < int(pv.gradient.size()); ++i) {
                int px = bar.left + (bar.right - bar.left) *
                         clampf(pv.gradient[size_t(i)].position, 0.0f, 1.0f) / 1;
                int py = bar.bottom + S(12);
                Vec4 c = pv.gradient[size_t(i)].color;
                HBRUSH b = CreateSolidBrush(RGB(Image::toU8(c.r), Image::toU8(c.g),
                                                Image::toU8(c.b)));
                HPEN p = CreatePen(PS_SOLID, 2, RGB(235, 238, 244));
                HGDIOBJ ob = SelectObject(dc, b);
                HGDIOBJ opp = SelectObject(dc, p);
                Ellipse(dc, px - S(8), py - S(8), px + S(8), py + S(8));
                SelectObject(dc, ob);
                SelectObject(dc, opp);
                DeleteObject(b);
                DeleteObject(p);
                RECT hr{px - S(10), py - S(10), px + S(10), py + S(10)};
                hits_.push_back({hr, HitKind::ParamGradientStop, paramIndex, i});
            }
            outHeight = S(122);
            break;
        }
        case ParamType::Point: {
            RECT lab{x, y, x + labelW, y + S(20)};
            wchar_t buf[64];
            std::swprintf(buf, 64, L"%s   %.2f / %.2f", label.c_str(), double(pv.point.x),
                          double(pv.point.y));
            drawText(dc, buf, lab, kDim, fBody_, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
            resetAt(y);
            int pw = tmin(w, S(210));
            RECT pad{x, y + S(34), x + pw, y + S(34) + S(84)};
            fillRound(dc, pad, S(5), kBg2, kLine);
            RECT inner{pad.left + S(2), pad.top + S(2), pad.right - S(2), pad.bottom - S(2)};
            HPEN gp = CreatePen(PS_SOLID, 1, kLine);
            HGDIOBJ op = SelectObject(dc, gp);
            int mx = (inner.left + inner.right) / 2;
            int my = (inner.top + inner.bottom) / 2;
            MoveToEx(dc, mx, inner.top, nullptr); LineTo(dc, mx, inner.bottom);
            MoveToEx(dc, inner.left, my, nullptr); LineTo(dc, inner.right, my);
            int px = inner.left + int((inner.right - inner.left) * clampf(pv.point.x, 0.0f, 1.0f));
            int py = inner.top + int((inner.bottom - inner.top) * clampf(pv.point.y, 0.0f, 1.0f));
            HBRUSH b = CreateSolidBrush(kAccent);
            HGDIOBJ ob = SelectObject(dc, b);
            Ellipse(dc, px - S(6), py - S(6), px + S(6), py + S(6));
            SelectObject(dc, ob);
            SelectObject(dc, op);
            DeleteObject(b);
            DeleteObject(gp);
            hits_.push_back({inner, HitKind::ParamPoint, paramIndex, 0});
            outHeight = S(124);
            break;
        }
        case ParamType::Seed: {
            const int fieldRight = x + w - resetW - S(6);
            RECT rnd{fieldRight - S(52), y + S(2), fieldRight, y + S(2) + S(22)};
            drawButton(dc, rnd, L"RND", false, inRect(rnd, hotX_, hotY_));
            hits_.push_back({rnd, HitKind::ParamSeedRandom, paramIndex, 0});
            RECT fbox = counter(rnd.left - S(6), y + S(2));
            RECT lab{x, y, fbox.left - S(10), y + S(24)};
            drawText(dc, label, lab, kDim, fBody_, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
            resetAt(y);
            outHeight = S(34);
            break;
        }
        default: { // Float / Int
            bool isInt = pd.type == ParamType::Int;
            RECT fbox = counter(x + w - resetW - S(6), y + S(2));
            RECT lab{x, y, fbox.left - S(10), y + S(22)};
            drawText(dc, label, lab, kDim, fBody_, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
            // Colour chip right behind the label for colour-bound sliders.
            if (pd.hasSwatch) {
                int tw = textW(dc, fBody_, label);
                int sx = x + tmin(tw + S(7), tmax(0, (fbox.left - x) - S(20)));
                RECT chip{sx, y + S(6), sx + S(10), y + S(16)};
                COLORREF cc = RGB(Image::toU8(pd.swatchColor.r),
                                  Image::toU8(pd.swatchColor.g),
                                  Image::toU8(pd.swatchColor.b));
                fillRound(dc, chip, S(2), cc, cc);
            }
            float mn = pd.minValue, mx = pd.maxValue;
            float v = isInt ? float(pv.i) : pv.f;
            float t = (mx - mn) > 1e-6f ? (v - mn) / (mx - mn) : 0.0f;
            RECT sl{x, y + S(28), x + w, y + S(46)};
            bool hot = inRect(sl, hotX_, hotY_) ||
                       (drag_ == Drag::Param && dragParam_ == paramIndex);
            drawSlider(dc, sl, t, kAccent, hot);
            hits_.push_back({RECT{sl.left, y + S(26), sl.right, y + S(52)},
                             HitKind::ParamSlider, paramIndex, 0});
            resetAt(y + S(2));
            outHeight = S(56);
            break;
        }
    }
}

// ------------------------------------------------------------------ Chain
void App::cardMetrics(int& cardW, int& cardH, int& gap, int& startY) const {
    // Exactly the library tile size, so both rows read as the same tiles.
    tileMetrics(cardW, cardH);
    gap = S(10);
    startY = layout().chain.top + S(32);
}

int App::chainContentWidth() const {
    int cardW = 0, cardH = 0, gap = 0, startY = 0;
    cardMetrics(cardW, cardH, gap, startY);
    const int n = int(chain_.effects.size());
    if (n <= 0) return 0;
    return n * cardW + (n - 1) * gap;
}

int App::chainStartX() const {
    int cardW = 0, cardH = 0, gap = 0, startY = 0;
    cardMetrics(cardW, cardH, gap, startY);
    const Layout L = layout();
    const int viewLeft = L.chain.left + S(10);
    const int viewW = tmax(0, int(L.chain.right - S(10)) - viewLeft);
    const int contentW = chainContentWidth();
    const int offset = contentW < viewW ? (viewW - contentW) / 2 : 0;
    return viewLeft + offset - int(chainScroll_);
}

RECT App::chainCardRect(int index) const {
    int cardW = 0, cardH = 0, gap = 0, startY = 0;
    cardMetrics(cardW, cardH, gap, startY);
    int left = chainStartX() + index * (cardW + gap);
    return RECT{left, startY, left + cardW, startY + cardH};
}

int App::chainCardInsertAt(int x) const {
    int cardW = 0, cardH = 0, gap = 0, startY = 0;
    cardMetrics(cardW, cardH, gap, startY);
    int startX = chainStartX();
    int idx = (x - startX + (cardW + gap) / 2) / (cardW + gap);
    return tmax(0, tmin(int(chain_.effects.size()), idx));
}

void App::paintChain(HDC dc, const Layout& L) {
    HBRUSH bg = CreateSolidBrush(kBg1);
    FillRect(dc, &L.chain, bg);
    DeleteObject(bg);
    RECT line{L.chain.left, L.chain.top, L.chain.right, L.chain.top + 1};
    HBRUSH lb = CreateSolidBrush(kLine);
    FillRect(dc, &line, lb);
    DeleteObject(lb);

    RECT head{L.chain.left + S(16), L.chain.top + S(9), L.chain.right - S(16),
              L.chain.top + S(31)};
    drawText(dc, L"EFFECT CHAIN", head, kText, fHeading_, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    wchar_t cb[64];
    std::swprintf(cb, 64, L"%zu EFFECT%s", chain_.effects.size(),
                  chain_.effects.size() == 1 ? L"" : L"S");
    RECT cnt{L.chain.left + S(128), head.top, L.chain.left + S(250), head.bottom};
    drawText(dc, cb, cnt, kDim2, fSmall_, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    RECT hint{L.chain.right - S(470), head.top, L.chain.right - S(16), head.bottom};
    drawText(dc, L"Drag cards to reorder  |  Click to edit  |  Wheel to scroll", hint,
             kDim2, fTiny_, DT_RIGHT | DT_SINGLELINE | DT_VCENTER);

    RECT view{L.chain.left + S(10), L.chain.top + S(30), L.chain.right - S(10),
              L.chain.bottom - S(8)};
    int old = SaveDC(dc);
    IntersectClipRect(dc, view.left, view.top, view.right, view.bottom);

    int cardW = 0, cardH = 0, gap = 0, startY = 0;
    cardMetrics(cardW, cardH, gap, startY);
    chainContentW_ = float(chainContentWidth());
    chainScroll_ = clampf(chainScroll_, 0.0f, chainScrollMax());
    const bool moving = drag_ == Drag::ChainCard && chainDragMoved_ && dragChainFrom_ >= 0 && dragChainFrom_ < int(chain_.effects.size());
    if (chainShift_.size() != chain_.effects.size()) chainShift_.assign(chain_.effects.size(), 0.0f);
    const int dest = moving ? tmax(0, tmin(int(chain_.effects.size()) - 1,
        dragChainTo_ - (dragChainTo_ > dragChainFrom_ ? 1 : 0))) : -1;

    if (chain_.effects.empty()) {
        RECT msg{view.left + S(16), view.top, view.right - S(16), view.bottom};
        drawText(dc, L"No effects yet. Click a tile in the library to add one, then drag "
                     L"the cards here to reorder the chain.",
                 msg, kDim2, fBody_, DT_LEFT | DT_WORDBREAK);
    }

    for (int pass = 0; pass < int(chain_.effects.size()); ++pass) {
        const int n = int(chain_.effects.size());
        const int i = moving ? (pass == n - 1 ? dragChainFrom_ : (pass < dragChainFrom_ ? pass : pass + 1)) : pass;
        const EffectInstance& inst = chain_.effects[size_t(i)];
        const EffectDefinition* def = defFor(inst);
        RECT card = chainCardRect(i);
        float target = 0.0f;
        if (moving && i != dragChainFrom_) {
            if (dest < dragChainFrom_ && i >= dest && i < dragChainFrom_) target = float(cardW + gap);
            if (dest > dragChainFrom_ && i > dragChainFrom_ && i <= dest) target = -float(cardW + gap);
        }
        chainShift_[size_t(i)] += (target - chainShift_[size_t(i)]) * 0.30f;
        if (std::fabs(chainShift_[size_t(i)] - target) < 0.25f) chainShift_[size_t(i)] = target;
        OffsetRect(&card, int(std::lround(chainShift_[size_t(i)])), 0);
        if (moving && i == dragChainFrom_) {
            const int left = hotX_ - chainGrabX_, top = hotY_ - chainGrabY_;
            card = RECT{left, top, left + cardW, top + cardH};
        }
        if (card.right < view.left || card.left > view.right || card.bottom < view.top || card.top > view.bottom) continue;
        bool selected = (i == sel_);
        bool hover = inRect(card, hotX_, hotY_);
        // Registered first so the two corner buttons win the hit test (it walks
        // the list backwards).
        hits_.push_back({card, HitKind::ChainCard, i, 0});
        bool dragging = (drag_ == Drag::ChainCard && chainDragMoved_ && dragChainFrom_ == i);

        // Same tile as the library: header band, icon screen with glow, footer with the name.
        std::wstring nm = def ? widen(def->name) : L"Missing Effect";
        drawEffectTile(dc, card, &inst, inst.defId, nm, selected, hover);

        if (dragging) {
            HPEN dp = CreatePen(PS_SOLID, S(2), kAccent2);
            HGDIOBJ odp = SelectObject(dc, dp);
            HGDIOBJ odb = SelectObject(dc, GetStockObject(NULL_BRUSH));
            RoundRect(dc, card.left, card.top, card.right, card.bottom, S(16), S(16));
            SelectObject(dc, odb);
            SelectObject(dc, odp);
            DeleteObject(dp);
        }

        if (!inst.enabled) {
            // Dim the artwork instead of covering it with an opaque rectangle.
            const int saved = SaveDC(dc);
            RECT inner{card.left + S(2), card.top + S(2), card.right - S(2), card.bottom - S(2)};
            clipRoundRect(dc, inner, S(4));
            {
                Gdiplus::Graphics g(dc);
                Gdiplus::SolidBrush shade(Gdiplus::Color(145, 12, 13, 16));
                g.FillRectangle(&shade, int(inner.left), int(inner.top), int(inner.right-inner.left), int(inner.bottom-inner.top));
            }
            RestoreDC(dc, saved);
        }

        // The square hit targets occupy the full height of the top band and
        // meet the card corners. Clip their paint inside the existing outline.
        const int band = tileBandH();
        RECT en{card.left, card.top, card.left + band, card.top + band};
        RECT xr{card.right - band, card.top, card.right, card.top + band};
        bool enHot = inRect(en, hotX_, hotY_);
        bool xHot = inRect(xr, hotX_, hotY_);
        const COLORREF enFill = enHot ? mixColor(kBg3, kAccent, 0.22f) : kBg3;
        const COLORREF xFill = xHot ? mixColor(kBg3, kRed, 0.30f) : kBg3;
        const int clip = SaveDC(dc);
        int inset = (selected ? S(3) : (hover ? S(2) : S(1))) + S(2);
        RECT interior{card.left + inset, card.top + inset,
                      card.right - inset, card.bottom - inset};
        clipRoundRect(dc, interior, tmax(S(2), S(6) - inset));
        HBRUSH eb = CreateSolidBrush(enFill), xb = CreateSolidBrush(xFill);
        FillRect(dc, &en, eb); FillRect(dc, &xr, xb);
        DeleteObject(eb); DeleteObject(xb);
        {
            Gdiplus::Graphics g(dc);
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            const COLORREF c = inst.enabled ? (enHot ? kAccent : RGB(208,213,222)) : RGB(125,132,145);
            Gdiplus::Pen pen(Gdiplus::Color(255, GetRValue(c), GetGValue(c), GetBValue(c)), float(tmax(1, S(2))));
            pen.SetStartCap(Gdiplus::LineCapRound); pen.SetEndCap(Gdiplus::LineCapRound);
            const float cx = float(en.left + en.right) / 2, cy = float(en.top + en.bottom) / 2;
            const float rx = float(band) * 0.28f, ry = float(band) * 0.18f;
            // Eye: visible when enabled; diagonal slash makes bypass explicit.
            Gdiplus::GraphicsPath eye;
            eye.AddBezier(cx-rx,cy, cx-rx*0.45f,cy-ry*1.6f, cx+rx*0.45f,cy-ry*1.6f, cx+rx,cy);
            eye.AddBezier(cx+rx,cy, cx+rx*0.45f,cy+ry*1.6f, cx-rx*0.45f,cy+ry*1.6f, cx-rx,cy);
            g.DrawPath(&pen, &eye);
            Gdiplus::SolidBrush pupil(Gdiplus::Color(255, GetRValue(c), GetGValue(c), GetBValue(c)));
            const float pr = float(band)*0.065f;
            g.FillEllipse(&pupil, cx-pr, cy-pr, pr*2, pr*2);
            if (!inst.enabled) g.DrawLine(&pen, cx-rx, cy+ry*1.35f, cx+rx, cy-ry*1.35f);
            const COLORREF xc = xHot ? kRed : RGB(198,203,214);
            Gdiplus::Pen cross(Gdiplus::Color(255, GetRValue(xc), GetGValue(xc), GetBValue(xc)), float(tmax(1,S(2))));
            cross.SetStartCap(Gdiplus::LineCapRound); cross.SetEndCap(Gdiplus::LineCapRound);
            const float xx = float(xr.left+xr.right)/2, xy = float(xr.top+xr.bottom)/2, d = float(band)*0.20f;
            g.DrawLine(&cross, xx-d, xy-d, xx+d, xy+d);
            g.DrawLine(&cross, xx+d, xy-d, xx-d, xy+d);
        }
        RestoreDC(dc, clip);
        hits_.push_back({en, HitKind::ChainEnable, i, 0});
        hits_.push_back({xr, HitKind::ChainRemove, i, 0});
    }
    RestoreDC(dc, old);

    int viewW = view.right - view.left;
    float maxScroll = tmax(0.0f, chainContentW_ - float(viewW));
    chainScroll_ = clampf(chainScroll_, 0.0f, maxScroll);
    if (maxScroll > 0.0f) {
        float frac = float(viewW) / tmax(1.0f, chainContentW_);
        int tw = tmax(S(34), int(frac * viewW));
        int tx = view.left + int((viewW - tw) * clampf(chainScroll_ / maxScroll, 0.0f, 1.0f));
        RECT sb{tx, view.bottom - S(3), tx + tw, view.bottom - S(1)};
        fillRound(dc, sb, S(1), kLine2, kLine2);
    }
}

void App::paintStatus(HDC dc, const Layout& L) {
    HBRUSH bg = CreateSolidBrush(kBg);
    FillRect(dc, &L.status, bg);
    DeleteObject(bg);
    RECT line{0, L.status.top, L.status.right, L.status.top + 1};
    HBRUSH lb = CreateSolidBrush(kLine);
    FillRect(dc, &line, lb);
    DeleteObject(lb);

    ULONGLONG now = GetTickCount64();
    bool fresh = !status_.empty() && now - statusTime_ < 6000;
    std::wstring left;
    if (fresh) {
        left = status_;
    } else if (hasImage_) {
        wchar_t buf[256];
        std::swprintf(buf, 256, L"%s   |   %d x %d   |   %zu effect%s   |   Ctrl+Z undo",
                      imagePath_.empty() ? L"Sample Scene" : imagePath_.c_str(),
                      source_.width, source_.height, chain_.effects.size(),
                      chain_.effects.size() == 1 ? L"" : L"s");
        left = buf;
    } else {
        left = L"Open an image to begin.";
    }
    RECT lr{L.status.left + S(14), L.status.top, L.status.right - S(420), L.status.bottom};
    drawText(dc, left, lr, fresh ? kAccent : kDim2, fTiny_,
             DT_LEFT | DT_SINGLELINE | DT_VCENTER);

    wchar_t right[200];
    std::swprintf(right, 200, L"CPU  |  F32 INTERNAL  |  %.1f ms  |  CHROMAFORGE 1.0",
                  lastStats_.elapsedMs);
    RECT rr{L.status.right - S(520), L.status.top, L.status.right - S(14), L.status.bottom};
    drawText(dc, right, rr, kDim2, fTiny_, DT_RIGHT | DT_SINGLELINE | DT_VCENTER);
}

void App::paintPopup(HDC dc, int width, int height) {
    popupHits_.clear();
    if (popupKind_ == 0 || popupItems_.empty()) return;

    int itemH = S(30);
    int pad = S(4);
    int w = tmax(int(popupAnchor_.right - popupAnchor_.left), S(200));
    int shown = popupKind_ == 3 ? tmin(12, int(popupItems_.size())) : int(popupItems_.size());
    int first = popupKind_ == 3 ? popupScroll_ : 0;
    int h = itemH * shown + pad * 2;
    int x = popupAnchor_.left;
    int y = popupAnchor_.bottom + S(2);
    if (y + h > height - S(8)) y = popupAnchor_.top - h - S(2);
    x = tmax(S(6), tmin(x, width - w - S(6)));
    RECT box{x, y, x + w, y + h};

    RECT shadow{box.left + 3, box.top + 4, box.right + 3, box.bottom + 4};
    fillRound(dc, shadow, S(5), RGB(5, 6, 8), RGB(5, 6, 8));
    fillRound(dc, box, S(5), kBg2, kLine2);

    int selected = -1;
    if (popupKind_ == 1) {
        EffectInstance* inst = selectedInst();
        if (inst && popupParam_ >= 0) {
            const EffectDefinition* def = selectedDef();
            if (def && popupParam_ < int(def->params.size()))
                selected = inst->params[def->params[size_t(popupParam_)].id].i;
        }
    } else if (popupKind_ == 2) {
        EffectInstance* inst = selectedInst();
        if (inst) selected = int(inst->blend);
    }

    for (int j = 0; j < shown; ++j) {
        int i=first+j;
        RECT row{box.left + pad, box.top + pad + j * itemH, box.right - pad,
                 box.top + pad + (j + 1) * itemH};
        bool hover = inRect(row, hotX_, hotY_);
        if (hover) fillRound(dc, row, S(4), kBg3, kBg3);
        if (i == selected) {
            RECT bar{row.left, row.top + S(4), row.left + S(2), row.bottom - S(4)};
            HBRUSH b = CreateSolidBrush(kAccent);
            FillRect(dc, &bar, b);
            DeleteObject(b);
        }
        drawText(dc, popupItems_[size_t(i)],
                 RECT{row.left + S(12), row.top, row.right - S(8), row.bottom},
                 i == selected ? kAccent : kText, fBody_,
                 DT_LEFT | DT_SINGLELINE | DT_VCENTER);
        popupHits_.push_back({row, HitKind::PopupItem, i, 0});
    }
}

} // namespace cf
