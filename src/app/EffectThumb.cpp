// ChromaForge - procedural effect tiles
//
// Every tile picture is drawn here with GDI, from the effect's own parameters:
// a letter sign, a live diagram of the parameter (curve, RGB circles, saturation
// bars) or a small motif that the effect itself is then applied to. Nothing is
// loaded from disk, so the tiles follow every slider in the chain.
#include "App.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <string>

namespace cf {
namespace {

// ---------------------------------------------------------------- palette
const COLORREF kInk = RGB(238, 240, 244);
const COLORREF kInkDim = RGB(28, 30, 36);
const COLORREF kDeep = RGB(13, 15, 19);
const COLORREF kFlat = RGB(44, 48, 56);

COLORREF mix(COLORREF a, COLORREF b, float t) {
    t = clampf(t, 0.0f, 1.0f);
    const int r = int(GetRValue(a) + (GetRValue(b) - GetRValue(a)) * t + 0.5f);
    const int g = int(GetGValue(a) + (GetGValue(b) - GetGValue(a)) * t + 0.5f);
    const int bl = int(GetBValue(a) + (GetBValue(b) - GetBValue(a)) * t + 0.5f);
    return RGB(r, g, bl);
}

COLORREF rgbOf(const Vec4& v) {
    return RGB(int(clampf(v.r, 0.0f, 1.0f) * 255.0f + 0.5f),
               int(clampf(v.g, 0.0f, 1.0f) * 255.0f + 0.5f),
               int(clampf(v.b, 0.0f, 1.0f) * 255.0f + 0.5f));
}

// ---------------------------------------------------------------- drawing
void box(HDC dc, int l, int t, int r, int b, COLORREF c) {
    if (r <= l || b <= t) return;
    HBRUSH br = CreateSolidBrush(c);
    RECT rr{l, t, r, b};
    FillRect(dc, &rr, br);
    DeleteObject(br);
}

void fill(HDC dc, int w, int h, COLORREF c) { box(dc, 0, 0, w, h, c); }

void vgrad(HDC dc, int w, int h, COLORREF top, COLORREF bottom) {
    for (int y = 0; y < h; ++y)
        box(dc, 0, y, w, y + 1, mix(top, bottom, float(y) / float(tmax(1, h - 1))));
}

void hgrad(HDC dc, int w, int h, COLORREF left, COLORREF right) {
    for (int x = 0; x < w; ++x)
        box(dc, x, 0, x + 1, h, mix(left, right, float(x) / float(tmax(1, w - 1))));
}

// Shared backdrop for the light/lens motifs: near-black with a hint of depth so
// a dark tile still reads as a surface instead of an empty hole.
void darkBg(HDC dc, int w, int h) { vgrad(dc, w, h, RGB(23, 26, 32), RGB(8, 9, 12)); }

void disc(HDC dc, int cx, int cy, int r, COLORREF c) {
    if (r <= 0) return;
    HBRUSH br = CreateSolidBrush(c);
    HGDIOBJ ob = SelectObject(dc, br);
    HGDIOBJ op = SelectObject(dc, GetStockObject(NULL_PEN));
    Ellipse(dc, cx - r, cy - r, cx + r, cy + r);
    SelectObject(dc, op);
    SelectObject(dc, ob);
    DeleteObject(br);
}

void ring(HDC dc, int cx, int cy, int r, int width, COLORREF c) {
    if (r <= 0) return;
    HPEN pen = CreatePen(PS_SOLID, tmax(1, width), c);
    HGDIOBJ op = SelectObject(dc, pen);
    HGDIOBJ ob = SelectObject(dc, GetStockObject(NULL_BRUSH));
    Ellipse(dc, cx - r, cy - r, cx + r, cy + r);
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(pen);
}

void seg(HDC dc, int x0, int y0, int x1, int y1, int width, COLORREF c) {
    HPEN pen = CreatePen(PS_SOLID, tmax(1, width), c);
    HGDIOBJ op = SelectObject(dc, pen);
    MoveToEx(dc, x0, y0, nullptr);
    LineTo(dc, x1, y1);
    SelectObject(dc, op);
    DeleteObject(pen);
}

void poly(HDC dc, const POINT* pts, int n, int width, COLORREF c, bool closed, bool filled) {
    if (n < 2) return;
    HPEN pen = CreatePen(PS_SOLID, tmax(1, width), c);
    HGDIOBJ op = SelectObject(dc, pen);
    HGDIOBJ ob = filled ? SelectObject(dc, CreateSolidBrush(c))
                        : SelectObject(dc, GetStockObject(NULL_BRUSH));
    if (filled) {
        Polygon(dc, pts, n);
    } else if (closed) {
        Polyline(dc, pts, n);
        MoveToEx(dc, pts[n - 1].x, pts[n - 1].y, nullptr);
        LineTo(dc, pts[0].x, pts[0].y);
    } else {
        Polyline(dc, pts, n);
    }
    DeleteObject(SelectObject(dc, ob));
    SelectObject(dc, op);
    DeleteObject(pen);
}

// Soft radial light: concentric discs fading into the backdrop colour.
void glow(HDC dc, int cx, int cy, int r, COLORREF c, COLORREF bg, float amt) {
    if (r <= 1) return;
    const int steps = tmax(7, r / 2);
    for (int i = steps; i >= 1; --i) {
        const float t = float(i) / float(steps);
        const float k = amt * (1.0f - t) * (1.0f - t);
        disc(dc, cx, cy, int(r * t), mix(bg, c, clampf(k, 0.0f, 1.0f)));
    }
}

void grid(HDC dc, int w, int h, int step, COLORREF c) {
    for (int x = step; x < w; x += step) box(dc, x, 0, x + 1, h, c);
    for (int y = step; y < h; y += step) box(dc, 0, y, w, y + 1, c);
}

// One type style for every sign tile: Segoe UI Semibold, tight tracking, centred.
void glyph(HDC dc, int w, int h, const wchar_t* s, COLORREF c, float frac = 0.88f,
           int dx = 0, int dy = 0) {
    int px = tmax(7, int(float(h) * frac));
    LOGFONTW lf{};
    lf.lfHeight = -px;
    lf.lfWeight = FW_HEAVY;
    lf.lfItalic = TRUE;
    lf.lfQuality = ANTIALIASED_QUALITY;
    lf.lfPitchAndFamily = DEFAULT_PITCH | FF_SWISS;
    std::wcsncpy(lf.lfFaceName, L"Segoe UI", LF_FACESIZE - 1);
    HFONT f = CreateFontIndirectW(&lf);
    if (!f) return;
    HGDIOBJ old = SelectObject(dc, f);
    int mode = SetBkMode(dc, TRANSPARENT);
    COLORREF oc = SetTextColor(dc, c);
    SetTextCharacterExtra(dc, -tmax(1, px / 26));
    if (std::wcslen(s) == 1) {
        // Position the visible ink, not the font's ascent/descent box, centrally.
        GLYPHMETRICS gm{};
        MAT2 mat{{0,1},{0,0},{0,0},{0,1}};
        if (GetGlyphOutlineW(dc, s[0], GGO_METRICS, &gm, 0, nullptr, &mat) != GDI_ERROR && gm.gmBlackBoxY > 0) {
            UINT align = SetTextAlign(dc, TA_LEFT | TA_BASELINE | TA_NOUPDATECP);
            int x = w / 10 + dx - gm.gmptGlyphOrigin.x;
            int baseline = (h - int(gm.gmBlackBoxY)) / 2 + gm.gmptGlyphOrigin.y + dy;
            TextOutW(dc, x, baseline, s, 1);
            TextOutW(dc, x+tmax(1,h/180), baseline, s, 1);
            SetTextAlign(dc, align);
        } else {
            RECT r{w/10+dx, dy, w-w/20+dx, h+dy};
            DrawTextW(dc, s, -1, &r, DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX);
        }
    } else {
        RECT r{w/10+dx,dy,w-w/20+dx,h+dy};
        DrawTextW(dc,s,-1,&r,DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX);
    }
    SetTextCharacterExtra(dc, 0);
    SetTextColor(dc, oc);
    SetBkMode(dc, mode);
    SelectObject(dc, old);
    DeleteObject(f);
}

float evalCurve(const std::vector<CurvePoint>& pts, float x) {
    if (pts.empty()) return x;
    if (x <= pts.front().x) return pts.front().y;
    for (size_t i = 1; i < pts.size(); ++i) {
        if (x <= pts[i].x) {
            const float d = tmax(0.0001f, pts[i].x - pts[i - 1].x);
            const float t = (x - pts[i - 1].x) / d;
            return pts[i - 1].y + (pts[i].y - pts[i - 1].y) * t;
        }
    }
    return pts.back().y;
}

float smooth01(float t) { return t * t * (3.0f - 2.0f * t); }

std::string bareId(const std::string& id) {
    return id.compare(0, 3, "cf.") == 0 ? id.substr(3) : id;
}

// ---------------------------------------------------------------- motifs
// A small graph paper frame shared by the curve diagrams.
void graphPaper(HDC dc, int w, int h) {
    fill(dc, w, h, kDeep);
    grid(dc, w, h, tmax(8, w / 4), RGB(34, 38, 45));
    // reference diagonal, bottom-left to top-right
    seg(dc, 0, h - 1, w - 1, 0, 1, RGB(50, 55, 64));
}

void curveDiagram(HDC dc, int w, int h, const ParamSet& p) {
    graphPaper(dc, w, h);
    const float contrast = p.has("contrast") ? p.f("contrast") : 0.0f;
    const float sCurve = p.has("sCurveStrength") ? p.f("sCurveStrength") : 0.0f;
    const float pivot = p.has("pivot") ? p.f("pivot") : 0.5f;
    std::vector<CurvePoint> master;
    if (p.has("master")) master = p.curve("master");

    if (p.has("rgbEnabled") && p.b("rgbEnabled")) {
        const char* chans[3] = {"red", "green", "blue"};
        const COLORREF cols[3] = {RGB(210, 92, 88), RGB(104, 178, 110), RGB(96, 128, 214)};
        for (int c = 0; c < 3; ++c) {
            std::vector<POINT> pts;
            for (int i = 0; i <= 48; ++i) {
                const float x = float(i) / 48.0f;
                const float y = clampf(evalCurve(p.curve(chans[c]), x), 0.0f, 1.0f);
                pts.push_back({int(x * (w - 1)), int((1.0f - y) * (h - 1))});
            }
            poly(dc, pts.data(), int(pts.size()), 1, mix(kDeep, cols[c], 0.85f), false, false);
        }
    }

    std::vector<POINT> pts;
    for (int i = 0; i <= 72; ++i) {
        const float x = float(i) / 72.0f;
        float y = evalCurve(master, x);
        if (contrast != 0.0f) y = pivot + (y - pivot) * (1.0f + contrast * 0.9f);
        if (sCurve != 0.0f) y += sCurve * (smooth01(x) - x);
        y = clampf(y, 0.0f, 1.0f);
        pts.push_back({int(x * (w - 1)), int((1.0f - y) * (h - 1))});
    }
    poly(dc, pts.data(), int(pts.size()), tmax(2, w / 60), kInk, false, false);
    for (const auto& cp : master) {
        if (cp.x <= 0.0f || cp.x >= 1.0f) continue;
        disc(dc, int(cp.x * (w - 1)), int((1.0f - cp.y) * (h - 1)), tmax(2, w / 55), kInk);
    }
}

void softClipDiagram(HDC dc, int w, int h, const ParamSet& p) {
    graphPaper(dc, w, h);
    const float thr = p.has("threshold") ? clampf(p.f("threshold"), 0.0f, 1.0f) : 0.8f;
    const float knee = p.has("softKnee") ? tmax(0.01f, p.f("softKnee")) : 0.2f;
    const float comp = p.has("compression") ? p.f("compression") : 0.0f;
    const float maximum = p.has("maximum") ? p.f("maximum") : 1.0f;
    auto transfer = [&](float v) {
        if (comp <= 0.0f || v <= thr) return v;
        const float amount = clampf(comp, 0.0f, 1.0f);
        const float limit = tmax(maximum-thr, 0.0001f), over = v-thr;
        const float rolled = thr + limit * (1.0f-std::exp(-over/limit*3.0f*amount));
        const float t = clampf(over/tmax(knee,0.001f),0.0f,1.0f);
        return lerpf(v, rolled, t*t*(3.0f-2.0f*t)*amount);
    };
    std::vector<POINT> pts;
    for (int i = 0; i <= 96; ++i) {
        const float x = float(i) / 96.0f;
        float y = transfer(x);
        if (p.has("preserveColor") && p.b("preserveColor")) y = transfer(y);
        pts.push_back({int(x*(w-1)), int((1.0f-clampf(y,0.0f,1.0f))*(h-1))});
    }
    poly(dc, pts.data(), int(pts.size()), tmax(2, w / 60), kInk, false, false);
    // the knee band
    seg(dc, int(thr * (w - 1)), 0, int(thr * (w - 1)), h - 1, 1, RGB(66, 72, 84));
}

void threeStripMotif(HDC dc, int w, int h, const ParamSet& p) {
    darkBg(dc, w, h);
    const float strength = p.has("amount") ? std::fabs(p.f("amount")) / 10.0f * p.f("strength", 1.0f) : 1.0f;
    const int cx = w / 2, cy = h / 2;
    const int r = tmax(6, int(float(tmin(w, h)) * 0.34f));
    const float amount = 0.62f + 0.28f * clampf(strength, 0.0f, 1.0f);
    const COLORREF colors[3] = {mix(kDeep, RGB(226,62,58), amount),
                                mix(kDeep, RGB(74,208,96), amount),
                                mix(kDeep, RGB(64,104,232), amount)};
    std::vector<uint32_t> pixels(size_t(w)*h);
    for(int y=0;y<h;++y) for(int x=0;x<w;++x) {
        float dx=float(x-cx),dy=float(y-cy),dist=std::sqrt(dx*dx+dy*dy);
        COLORREF c=kDeep;
        if(dist<float(r)) {
            float angle=std::atan2(dy,dx)*180.0f/3.14159265f;
            while(angle < -150.0f) angle+=360.0f;
            int sector=tmin(2,int((angle+150.0f)/120.0f));
            c=mix(colors[sector],kDeep,0.48f*dist/float(r));
        }
        pixels[size_t(y)*w+x]=uint32_t(GetBValue(c))|(uint32_t(GetGValue(c))<<8)|(uint32_t(GetRValue(c))<<16);
    }
    BITMAPINFO info{}; info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER); info.bmiHeader.biWidth=w; info.bmiHeader.biHeight=-h;
    info.bmiHeader.biPlanes=1; info.bmiHeader.biBitCount=32; info.bmiHeader.biCompression=BI_RGB;
    SetDIBitsToDevice(dc,0,0,w,h,0,0,0,h,pixels.data(),&info,DIB_RGB_COLORS);
}

void saturationBars(HDC dc, int w, int h, const ParamSet& p) {
    fill(dc, w, h, kDeep);
    struct Bar { const char* id; COLORREF hue; };
    const Bar bars[3] = {{"shadowSaturation", RGB(226, 64, 58)},
                         {"midtoneSaturation", RGB(70, 206, 100)},
                         {"highlightSaturation", RGB(70, 108, 236)}};
    const int gap = tmax(1, w / 40);
    const int bw = (w - gap * 4) / 3;
    for (int i = 0; i < 3; ++i) {
        const int x0 = gap + i * (bw + gap);
        const float sat = p.has(bars[i].id) ? p.f(bars[i].id) : 1.0f;
        const float chroma = clampf(sat * 0.68f, 0.05f, 1.0f);
        const COLORREF low = mix(kDeep, bars[i].hue, 0.10f);
        const COLORREF high = mix(kDeep, bars[i].hue, chroma);
        for (int y = 0; y < h; ++y)
            box(dc, x0, y, x0 + bw, y + 1, mix(low, high, 1.0f - float(y) / float(tmax(1, h - 1))));
    }
}

void arrowUp(HDC dc, int w, int h, COLORREF c) {
    const int cx = w / 2;
    const int top = int(h * 0.16f);
    const int bottom = int(h * 0.86f);
    const int lw = tmax(3, w / 9);
    const int head = tmax(6, int(w * 0.24f));
    box(dc, cx - lw / 2, top + head, cx + lw / 2, bottom, c);
    POINT tri[3] = {{cx - head, top + head}, {cx + head, top + head}, {cx, top}};
    poly(dc, tri, 3, 1, c, true, true);
}

void spokes(HDC dc, int w, int h, int count, int len, int width, COLORREF c) {
    const int cx = w / 2, cy = h / 2;
    for (int i = 0; i < count; ++i) {
        const float a = float(i) * 6.2831853f / float(tmax(1, count));
        seg(dc, cx, cy, cx + int(std::cos(a) * len), cy + int(std::sin(a) * len), width, c);
    }
}

// Small deterministic scatter for the dirt/grain motifs.
unsigned int lcg(unsigned int& s) {
    s = s * 1664525u + 1013904223u;
    return s >> 8;
}

void speckles(HDC dc, int w, int h, int count, unsigned int seed, COLORREF c) {
    for (int i = 0; i < count; ++i) {
        const int x = int(lcg(seed) % unsigned(w));
        const int y = int(lcg(seed) % unsigned(h));
        const int r = tmax(1, int(lcg(seed) % 3u));
        disc(dc, x, y, r, mix(c, kInk, 0.25f));
    }
}

// ---------------------------------------------------------------- artwork
// Draws the tile picture for one effect. `p` always holds a full parameter set,
// so a slider move changes the drawing immediately.
void paintArt(HDC dc, int w, int h, const std::string& id, const ParamSet& p, int remapActive) {
    auto F = [&](const char* key, float d) { return p.has(key) ? p.f(key, d) : d; };
    auto C = [&](const char* key, Vec4 d) { return rgbOf(p.color(key, d)); };
    auto Bv = [&](const char* key, bool d) { return p.has(key) ? p.b(key, d) : d; };
    auto Iv = [&](const char* key, int d) { return p.has(key) ? p.i(key, d) : d; };

    const wchar_t* ch = nullptr;

    if (id == "exposure") {
        vgrad(dc, w, h, RGB(240, 242, 246), RGB(66, 70, 78));
        ch = L"E";
        glyph(dc, w, h, ch, kInkDim);
    } else if (id == "lift_gamma_gain") {
        const float lb = F("liftBrightness", 0.0f);
        const float gb = F("gammaBrightness", 0.0f);
        const float nb = F("gainBrightness", 0.0f);
        auto band = [&](int i, COLORREF wheel, float br) {
            COLORREF c = mix(wheel, br >= 0.0f ? kInk : RGB(0, 0, 0), clampf(std::fabs(br) * 1.4f, 0.0f, 0.55f));
            const int y0 = i * h / 3;
            box(dc, 0, y0, w, (i + 1) * h / 3, c);
            if (i > 0) box(dc, 0, y0, w, y0 + tmax(1, h / 45), kDeep);
        };
        fill(dc, w, h, kDeep);
        band(0, C("liftWheel", {0.5f, 0.5f, 0.5f, 1}), lb);
        band(1, C("gammaWheel", {0.5f, 0.5f, 0.5f, 1}), gb);
        band(2, C("gainWheel", {0.5f, 0.5f, 0.5f, 1}), nb);
    } else if (id == "three_way") {
        darkBg(dc, w, h);
        const COLORREF cols[3] = {C("shadowWheel", {0.5f,0.5f,0.5f,1}),
                                  C("midtoneWheel", {0.5f,0.5f,0.5f,1}),
                                  C("highlightWheel", {0.5f,0.5f,0.5f,1})};
        const int radius = tmax(3,tmin(w/9,h/4));
        for (int i=0;i<3;++i) {
            int cx=(2*i+1)*w/6, cy=h/2;
            COLORREF shade=mix(cols[i], RGB(12,14,18), 0.18f);
            disc(dc,cx,cy,radius,shade);
            ring(dc,cx,cy,radius,tmax(2,w/65),mix(cols[i],kInk,0.48f));
            // A clear twelve-o'clock marker keeps the dials legible at tile size.
            seg(dc,cx,cy-radius*2/3,cx,cy-radius/4,tmax(2,w/65),mix(cols[i],kInk,0.75f));
        }
    } else if (id == "color_filter") {
        fill(dc, w, h, RGB(116, 120, 126));
        const float dens = clampf(F("density", 0.0f), 0.0f, 1.0f);
        box(dc, w / 2, 0, w, h, mix(RGB(116, 120, 126), C("filterColor", {1, 0.55f, 0.2f, 1}), dens));
    } else if (id == "temperature_tint") {
        const COLORREF neutral = RGB(124, 128, 134);
        hgrad(dc, w, h, mix(RGB(96, 138, 200), neutral, 0.42f),
              mix(RGB(230, 168, 96), neutral, 0.42f));
    } else if (id == "curves") {
        curveDiagram(dc, w, h, p);
    } else if (id == "ranged_saturation") {
        saturationBars(dc, w, h, p);
    } else if (id == "intelligent_vibrance") {
        darkBg(dc, w, h);
        const float vib = F("vibrance", 0.0f), sat = F("saturation", 1.0f);
        const COLORREF hues[6] = {RGB(225,74,68), RGB(233,155,63), RGB(221,206,77),
                                  RGB(78,198,116), RGB(71,181,207), RGB(111,116,227)};
        const float chroma = clampf(sat*0.58f + vib*0.28f,0.08f,1.0f);
        const int cx=w/2, cy=h/2, outer=tmax(8,int(tmin(w,h)*0.39f)), inner=outer*3/5;
        // A segmented spectrum ring conveys selective color enhancement.
        for (int i=0;i<6;++i) {
            std::vector<POINT> pts;
            for(int j=0;j<=16;++j) {
                float a=(-90.0f+i*60.0f+3.0f+j*54.0f/16.0f)*3.14159265f/180.0f;
                pts.push_back({cx+int(std::cos(a)*outer),cy+int(std::sin(a)*outer)});
            }
            for(int j=16;j>=0;--j) {
                float a=(-90.0f+i*60.0f+3.0f+j*54.0f/16.0f)*3.14159265f/180.0f;
                pts.push_back({cx+int(std::cos(a)*inner),cy+int(std::sin(a)*inner)});
            }
            poly(dc,pts.data(),int(pts.size()),1,mix(kDeep,hues[i],chroma),true,true);
        }
        ring(dc,cx,cy,inner- tmax(1,w/150),tmax(1,w/200),RGB(81,88,102));
        disc(dc,cx,cy,tmax(2,inner/3),RGB(170,179,194));
        seg(dc,cx,cy-inner/3,cx,cy+inner/3,tmax(1,w/150),RGB(240,242,245));
        seg(dc,cx-inner/3,cy,cx+inner/3,cy,tmax(1,w/150),RGB(240,242,245));
    } else if (id == "cinematic_balance") {
        hgrad(dc, w, h, RGB(34, 88, 100), RGB(176, 96, 52));
        glyph(dc, w, h, L"C", kInk);
    } else if (id == "color_remap") {
        darkBg(dc,w,h);
        // Two rows: source and target side by side for each of four ranges.
        const Vec4 neutral{0.5f,0.5f,0.5f,1};
        const int half=tmax(3,tmin(w/15,h/7));
        for(int i=0;i<4;++i) {
            std::string suffix=std::to_string(i+1);
            COLORREF src=rgbOf(p.color("source"+suffix,neutral));
            COLORREF dst=rgbOf(p.color("target"+suffix,neutral));
            float strength=clampf(p.f("strength"+suffix,0.0f),0.0f,1.0f);
            int y=(i/2==0) ? h*29/100 : h*71/100;
            int left=(i%2==0) ? w*14/100 : w*62/100;
            int right=left+w*23/100;
            box(dc,left-half,y-half,left+half,y+half,src);
            box(dc,right-half,y-half,right+half,y+half,dst);
            COLORREF arrow=mix(RGB(70,75,84),kInk,0.25f+strength*0.55f);
            int x0=left+half+w/80, x1=right-half-w/80, head=tmax(1,h/40);
            seg(dc,x0,y,x1,y,tmax(1,w/200),arrow);
            POINT tip[3]={{x1-head,y-head},{x1-head,y+head},{x1+head,y}};
            poly(dc,tip,3,1,arrow,true,true);
        }
    } else if (id == "pop") {
        hgrad(dc, w, h, RGB(206, 68, 116), RGB(242, 176, 62));
        glyph(dc, w, h, L"P", kInk);
    } else if (id == "clarity") {
        fill(dc, w, h, RGB(52, 56, 64));
        grid(dc, w, h, tmax(4, w / 22), RGB(70, 75, 84));
        glyph(dc, w, h, L"C", kInk);
    } else if (id == "deflare") {
        fill(dc, w, h, RGB(46, 50, 58));
        const float amt = clampf(F("amount", 0.0f), 0.0f, 1.0f);
        glow(dc, int(w * 0.74f), int(h * 0.24f), int(h * 0.62f), RGB(238, 236, 224),
             RGB(46, 50, 58), 0.55f * (1.0f - amt));
        glyph(dc, w, h, L"F", RGB(186,190,197));
    } else if (id == "soft_clip") {
        softClipDiagram(dc, w, h, p);
    } else if (id == "black_crush") {
        vgrad(dc, w, h, RGB(132, 136, 144), RGB(10, 11, 13));
        glyph(dc, w, h, L"B", kInk);
    } else if (id == "shadow_recovery") {
        const float amount = clampf(F("recovery", 0.0f), 0.0f, 1.0f);
        vgrad(dc, w, h, mix(RGB(72,76,84),RGB(142,146,153),amount*0.65f),
              mix(RGB(7,8,10),RGB(82,88,99),amount*0.75f));
        const int cx = w / 2, unit = tmax(3, tmin(w, h) * 3 / 20);
        const COLORREF light = mix(RGB(72,76,84), kInk, 0.40f + 0.30f*amount);
        const COLORREF shadow = mix(RGB(44,47,54), RGB(110,115,126), 0.25f + 0.48f*amount);
        POINT up[3] = {{cx-unit,h/2-unit},{cx+unit,h/2-unit},{cx,h/2-2*unit}};
        POINT down[3] = {{cx-unit,h/2+unit},{cx+unit,h/2+unit},{cx,h/2+2*unit}};
        box(dc,cx-unit/3,h/2-unit,cx+unit/3,h/2,light);
        poly(dc,up,3,1,light,true,true);
        box(dc,cx-unit/3,h/2,cx+unit/3,h/2+unit,shadow);
        poly(dc,down,3,1,shadow,true,true);
    } else if (id == "highlight_rolloff") {
        vgrad(dc, w, h, RGB(250, 250, 252), RGB(70, 74, 82));
        glyph(dc, w, h, L"H", kInkDim);
    } else if (id == "sharpen") {
        fill(dc, w, h, RGB(84, 88, 96));
        for (int y = 0; y < h; y += tmax(3, h / 14))
            for (int x = 0; x < w; x += tmax(3, w / 14))
                box(dc, x, y, x + tmax(2, w / 26), y + tmax(2, h / 26), RGB(104, 108, 116));
        glyph(dc, w, h, L"S", kInk);
    } else if (id == "dodge_burn") {
        // Combine both soft brush fields before drawing so neither overwrites the other.
        std::vector<uint32_t> pixels(size_t(w)*h);
        for (int y=0;y<h;++y) for (int x=0;x<w;++x) {
            auto field = [&](float cx) {
                float dx=(float(x)/w-cx)*1.8f, dy=(float(y)/h-0.5f)*2.1f;
                return std::exp(-(dx*dx+dy*dy)*5.0f);
            };
            float value=clampf(0.40f + 0.40f*field(0.32f) - 0.34f*field(0.68f),0.0f,1.0f);
            int v=int(value*255.0f+0.5f);
            pixels[size_t(y)*w+x]=uint32_t(v)|(uint32_t(v)<<8)|(uint32_t(v)<<16);
        }
        BITMAPINFO info{}; info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth=w; info.bmiHeader.biHeight=-h; info.bmiHeader.biPlanes=1;
        info.bmiHeader.biBitCount=32; info.bmiHeader.biCompression=BI_RGB;
        SetDIBitsToDevice(dc,0,0,w,h,0,0,0,h,pixels.data(),&info,DIB_RGB_COLORS);
    } else if (id == "bloom") {
        darkBg(dc, w, h);
        disc(dc, int(w * 0.5f), int(h * 0.5f), tmax(2, h / 14), RGB(252, 246, 232));
    } else if (id == "anamorphic_streaks") {
        darkBg(dc,w,h);
        // Several fine, tapered flare rays around a small star rather than a solid bar.
        const int cx=w/2, cy=h/2;
        const COLORREF blue=RGB(120,174,235), core=RGB(231,239,250), bg=RGB(14,17,23);
        for (int x=0; x<w; ++x) {
            const float fall=1.0f-std::fabs(float(x-cx))/tmax(1.0f,float(w)/2.0f);
            box(dc,x,cy,x+1,cy+tmax(1,h/100),mix(bg,blue,0.28f+0.65f*fall));
            if (fall>0.22f) {
                box(dc,x,cy-h/14,x+1,cy-h/14+tmax(1,h/120),mix(bg,blue,0.30f*fall));
                box(dc,x,cy+h/12,x+1,cy+h/12+tmax(1,h/120),mix(bg,blue,0.22f*fall));
            }
        }
        seg(dc,cx,cy-h/8,cx,cy+h/8,tmax(1,w/160),mix(bg,core,0.65f));
        disc(dc,cx,cy,tmax(1,h/45),core);
    } else if (id == "diffusion") {
        fill(dc, w, h, RGB(40, 44, 52));
        glyph(dc, w, h, L"D", kInk);
    } else if (id == "halation") {
        darkBg(dc, w, h);
        box(dc, int(w * 0.16f), int(h * 0.32f), int(w * 0.84f), int(h * 0.56f), RGB(246, 242, 232));
    } else if (id == "lens_flare") {
        darkBg(dc, w, h);
        disc(dc, int(w * 0.30f), int(h * 0.30f), tmax(2, h / 16), RGB(255, 252, 244));
    } else if (id == "star_filter") {
        darkBg(dc, w, h);
        disc(dc, w / 2, h / 2, tmax(2, h / 16), RGB(255, 253, 246));
    } else if (id == "light_rays") {
        darkBg(dc, w, h);
        disc(dc, int(w * 0.36f), int(h * 0.30f), tmax(2, h / 15), RGB(255, 248, 232));
    } else if (id == "lightflex") {
        const Vec4 selected = p.color("color", {1, 1, 1, 1});
        const Vec3 light = fx::lightFlexColor(selected.rgb());
        const COLORREF color = rgbOf(Vec4(light, 1.0f));
        fill(dc, w, h, color);
        const float brightness = 0.2126f * GetRValue(color) +
                                 0.7152f * GetGValue(color) +
                                 0.0722f * GetBValue(color);
        glyph(dc, w, h, L"L", brightness > 145.0f ? kInkDim : kInk);
    } else if (id == "atmospheric_haze") {
        vgrad(dc, w, h, RGB(152, 164, 178), RGB(30, 34, 40));
        box(dc, 0, int(h * 0.62f), w, h, mix(RGB(30, 34, 40), C("color", {0.65f, 0.72f, 0.8f, 1}), 0.35f));
    } else if (id == "camera_dirt") {
        fill(dc, w, h, RGB(54, 58, 66));
        grid(dc, w, h, tmax(5, w / 14), RGB(120, 124, 132));
        unsigned int seed = unsigned(Iv("randomSeed", 1)) * 7919u + 17u;
        // Dirt sits mainly at the edges, leaving the grid readable in the middle.
        for (int i = 0; i < 32; ++i) {
            int x = int(lcg(seed) % unsigned(w)), y = int(lcg(seed) % unsigned(h));
            if (x > w/4 && x < 3*w/4 && y > h/4 && y < 3*h/4) continue;
            int r = tmax(1, int(lcg(seed) % unsigned(tmax(2, w/22))));
            disc(dc, x, y, r, RGB(70, 67, 61));
            ring(dc, x, y, r + 1, 1, RGB(103, 97, 82));
        }
    } else if (id == "prism") {
        darkBg(dc, w, h);
        ring(dc, w / 2, h / 2, int(float(tmin(w, h)) * 0.28f), tmax(2, w / 34), kInk);
    } else if (id == "edge_blur") {
        fill(dc, w, h, RGB(72, 76, 84));
        grid(dc, w, h, tmax(5, w / 16), RGB(112, 116, 124));
    } else if (id == "vignette") {
        fill(dc, w, h, RGB(148, 152, 158));
    } else if (id == "lens_distortion") {
        fill(dc, w, h, RGB(54, 58, 66));
        grid(dc, w, h, tmax(5, w / 14), RGB(120, 124, 132));
    } else if (id == "lens_breathing") {
        darkBg(dc, w, h);
        const float amt = clampf(F("distortion", 0.0f) * 0.5f + 0.5f, 0.05f, 1.0f);
        const int iw = int(w * 0.62f * (0.86f + 0.3f * amt));
        const int ih = int(h * 0.62f * (0.86f + 0.3f * amt));
        ring(dc, w / 2, h / 2, tmax(4, iw / 2), tmax(2, w / 40), kInk);
        ring(dc, w / 2, h / 2, tmax(3, int(iw / 2 * 0.62f)), 1, RGB(110, 116, 128));
    } else if (id == "rgb_split") {
        darkBg(dc, w, h);
        // The three channels are drawn from their own offsets, so the label shows
        // the split at tile scale instead of the physical (very small) one.
        const float dir = F("direction", 0.0f) * 3.14159265f / 180.0f;
        const float scale = float(w) * 0.0032f;
        auto chan = [&](const wchar_t* s, COLORREF c, float off) {
            const int dx = int(std::cos(dir) * off * scale);
            const int dy = int(std::sin(dir) * off * scale);
            glyph(dc, w, h, s, c, 0.34f, dx, dy);
        };
        chan(L"RGB", RGB(226, 64, 58), F("redOffset", 0.0f));
        chan(L"RGB", RGB(74, 208, 96), F("greenOffset", 0.0f));
        chan(L"RGB", RGB(70, 108, 236), F("blueOffset", 0.0f));
        glyph(dc, w, h, L"RGB", mix(kInk, RGB(200, 204, 212), 0.35f), 0.34f);
    } else if (id == "radial_blur") {
        darkBg(dc, w, h);
        spokes(dc, w, h, 16, tmax(4, int(float(tmax(w, h)) * 0.42f)), tmax(2, w / 34), RGB(196, 200, 210));
        disc(dc, w / 2, h / 2, tmax(2, h / 18), kInk);
    } else if (id == "zoom_blur") {
        darkBg(dc, w, h);
        for (int i = 1; i <= 3; ++i)
            ring(dc, w / 2, h / 2, int(float(tmin(w, h)) * 0.14f * float(i)),
                 tmax(2, w / 44), mix(RGB(30, 33, 40), kInk, 0.30f + 0.22f * float(3 - i)));
        disc(dc, w / 2, h / 2, tmax(2, h / 22), kInk);
    } else if (id == "three_strip") {
        threeStripMotif(dc, w, h, p);
    } else if (id == "color_reversal") {
        vgrad(dc, w, h, RGB(236, 200, 74), RGB(108, 64, 162));
        glyph(dc, w, h, L"R", kInk);
    } else if (id == "bleach_bypass") {
        vgrad(dc, w, h, RGB(92, 138, 196), RGB(198, 170, 130));
        disc(dc, int(w * 0.72f), int(h * 0.24f), tmax(2, h / 12), RGB(255, 250, 236));
    } else if (id == "film_grain") {
        fill(dc, w, h, RGB(92, 96, 102));
        glyph(dc, w, h, L"G", kInkDim);
    } else if (id == "gradient") {
        const COLORREF a = C("startColor", {0, 0, 0, 1});
        const COLORREF b = C("endColor", {1, 1, 1, 1});
        const int type = Iv("gradientType", 0);
        if (type == 1 || type == 3) {
            fill(dc, w, h, a);
            const int rmax = int(std::sqrt(float(w * w + h * h)) * 0.5f);
            const int steps = tmax(8, rmax / 2);
            for (int i = steps; i >= 1; --i) {
                const float t = float(i) / float(steps);
                if (type == 3) {
                    const int s = int(rmax * t);
                    box(dc, w / 2 - s, h / 2 - s / 2, w / 2 + s, h / 2 + s / 2,
                        mix(a, b, 1.0f - t));
                } else {
                    disc(dc, w / 2, h / 2, int(rmax * t), mix(a, b, 1.0f - t));
                }
            }
        } else {
            const float ang = clampf(F("angle", 0.0f), -180.0f, 180.0f);
            if (std::fabs(ang) < 45.0f) hgrad(dc, w, h, a, b);
            else if (std::fabs(ang) > 135.0f) hgrad(dc, w, h, b, a);
            else if (ang > 0.0f) vgrad(dc, w, h, a, b);
            else vgrad(dc, w, h, b, a);
        }
    } else if (id == "cube_lut") {
        // A true isometric RGB cube: all projected edges have the same length.
        // Its colours encode the RGB axes and remain subject to the live LUT.
        const float cx=w*0.5f, cy=h*0.5f;
        const float edge=std::min(w*0.30f,h*0.41f), halfWidth=edge*0.8660254f;
        std::vector<uint32_t> pixels(size_t(w)*h);
        for(int y=0;y<h;++y) for(int x=0;x<w;++x) {
            float sx=(float(x)+0.5f-cx)/halfWidth;
            float sy=(float(y)+0.5f-(cy-edge))/edge;
            float r=0,g=0,b=0; bool face=false; float shade=1.0f;
            float tr=sy+sx*0.5f, tg=sy-sx*0.5f;
            if(tr>=0 && tr<=1 && tg>=0 && tg<=1) {
                r=tr; g=tg; b=1.0f; face=true;
            } else if(sx<=0) {
                r=sx+1.0f; g=1.0f; float depth=sy-0.5f-0.5f*r;
                if(r>=0 && r<=1 && depth>=0 && depth<=1) {b=1.0f-depth; face=true; shade=0.86f;}
            } else {
                r=1.0f; g=1.0f-sx; float depth=sy-0.5f-0.5f*g;
                if(g>=0 && g<=1 && depth>=0 && depth<=1) {b=1.0f-depth; face=true; shade=0.91f;}
            }
            int red,green,blue;
            if(face) {
                red=int((0.08f+0.92f*r)*shade*255.0f);
                green=int((0.08f+0.92f*g)*shade*255.0f);
                blue=int((0.08f+0.92f*b)*shade*255.0f);
            } else {
                float dx=(float(x)+0.5f-cx)/(edge*1.35f),dy=(float(y)+0.5f-cy)/(edge*1.35f);
                float glow=std::max(0.0f,1.0f-std::sqrt(dx*dx+dy*dy)); glow*=glow;
                red=int(13+glow*18); green=int(15+glow*23); blue=int(19+glow*38);
            }
            pixels[size_t(y)*w+x]=uint32_t(blue)|(uint32_t(green)<<8)|(uint32_t(red)<<16);
        }
        BITMAPINFO info{}; info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth=w; info.bmiHeader.biHeight=-h; info.bmiHeader.biPlanes=1;
        info.bmiHeader.biBitCount=32; info.bmiHeader.biCompression=BI_RGB;
        SetDIBitsToDevice(dc,0,0,w,h,0,0,0,h,pixels.data(),&info,DIB_RGB_COLORS);
    } else if (id == "dither") {
        fill(dc,w,h,RGB(20,22,27));
        int spacing=tmax(5,w/18);
        for(int y=spacing/2;y<h;y+=spacing) for(int x=spacing/2;x<w;x+=spacing) {
            float level=float(x)/tmax(1,w-1); int r=tmax(1,int(spacing*0.43f*std::sqrt(1.0f-level)));
            disc(dc,x,y,r,RGB(220,224,230));
        }
    } else if (id == "cinematic_bars") {
        vgrad(dc, w, h, RGB(120, 152, 196), RGB(196, 168, 132));
        const int ratio = Iv("aspectRatio", 7);
        float bar = F("barSize", 0.0f);
        if (ratio >= 0 && ratio <= 5) {
            static const float ratios[6] = {1.85f, 2.00f, 2.20f, 2.35f, 2.39f, 2.76f};
            const float frameAr = 2.39f;
            bar = clampf(1.0f - frameAr / ratios[ratio] * (1.0f - 0.0f), 0.0f, 0.45f) * 0.5f;
            if (bar <= 0.0f) bar = 0.10f;
        }
        const int bh = int(float(h) * clampf(bar, 0.05f, 0.16f));
        box(dc, 0, 0, w, bh, RGB(6, 7, 9));
        box(dc, 0, h - bh, w, h, RGB(6, 7, 9));
    } else {
        fill(dc, w, h, kFlat);
        const wchar_t mono[2] = {wchar_t('A' + (int(bareId(id).size()) % 26)), 0};
        glyph(dc, w, h, mono, kInk);
    }
    (void)Bv;
}

// Effects that already are the drawing (a graph, the colour model) must not be
// applied a second time on top of their own diagram.
bool skipsApply(const std::string& id) {
    return id == "curves" || id == "ranged_saturation" || id == "three_strip" ||
           id == "soft_clip" || id == "gradient" || id == "cinematic_bars" ||
           id == "rgb_split" || id == "sharpen" || id == "three_way" ||
           id == "anamorphic_streaks" || id == "shadow_recovery" || id == "color_remap" || id == "dither";
}

// Library tiles show the effect at a sensible demo setting instead of its
// neutral defaults, so a tile is not an empty frame.
void demoParams(ParamSet& p, const std::vector<ParamDef>& defs) {
    p.reset(defs);
    for (const auto& d : defs) {
        if (d.type != ParamType::Float) continue;
        if (d.minValue >= d.maxValue) continue;
        if (d.defValue <= d.minValue + 1e-5f) {
            p[d.id].f = d.minValue + (d.maxValue - d.minValue) * 0.58f;
            break;
        }
    }
    // Glow effects only react above a threshold; keep the demo threshold low
    // enough that the library tile actually shows the effect.
    for (const auto& d : defs) {
        if (d.type != ParamType::Float) continue;
        if (d.id.find("hreshold") == std::string::npos) continue;
        if (d.maxValue <= d.minValue) continue;
        p[d.id].f = d.minValue + (d.maxValue - d.minValue) * 0.15f;
    }
}

// A few effects are neutral at their defaults (every offset at zero). The
// library tile still has to show what they do, so it starts from a small, clearly
// visible setting of its own.
void demoOverride(ParamSet& p, const std::string& id) {
    if (id == "lift_gamma_gain") {
        p["liftWheel"].color = {0.40f,0.46f,0.56f,1.0f};
        p["gammaWheel"].color = {0.54f,0.49f,0.46f,1.0f};
        p["gainWheel"].color = {0.64f,0.57f,0.47f,1.0f};
    } else if (id == "three_way") {
        p["shadowWheel"].color = {0.37f,0.45f,0.56f,1.0f};
        p["midtoneWheel"].color = {0.51f,0.49f,0.50f,1.0f};
        p["highlightWheel"].color = {0.65f,0.57f,0.46f,1.0f};
    } else if (id == "intelligent_vibrance") {
        p["vibrance"].f = 0.5f; p["saturation"].f = 1.15f;
    } else if (id == "shadow_recovery") {
        p["recovery"].f = 0.55f;
    } else if (id == "color_remap") {
        const Vec4 sources[4] = {{0.82f,0.25f,0.20f,1}, {0.90f,0.62f,0.20f,1},
                                 {0.25f,0.72f,0.44f,1}, {0.48f,0.40f,0.82f,1}};
        const Vec4 targets[4] = {{0.24f,0.54f,0.88f,1}, {0.76f,0.31f,0.65f,1},
                                 {0.82f,0.70f,0.30f,1}, {0.25f,0.74f,0.75f,1}};
        for (int i=0;i<4;++i) {
            std::string n=std::to_string(i+1);
            p["source"+n].color=sources[i]; p["target"+n].color=targets[i];
            p["strength"+n].f=1.0f;
        }
    }
    if (id == "rgb_split") {
        p["redOffset"].f = 14.0f;
        p["greenOffset"].f = -4.0f;
        p["blueOffset"].f = -18.0f;
        p["direction"].f = 20.0f;
    }
}

// Cache key: the picture changes with every parameter, so the key has to carry
// them. Sliders therefore invalidate exactly the tile that is being edited.
std::string paramsKey(const EffectInstance* inst) {
    if (!inst) return "demo";
    std::string k = inst->enabled ? "1" : "0";
    char buf[96];
    std::snprintf(buf, sizeof buf, "%.3f;", inst->mix);
    k += buf;
    for (const auto& kv : inst->params.values()) {
        const ParamValue& v = kv.second;
        std::snprintf(buf, sizeof buf, "%.3f,%d,%d,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f;",
                      v.f, v.i, v.b ? 1 : 0, v.color.r, v.color.g, v.color.b, v.color.a,
                      v.point.x, v.point.y);
        k += kv.first;
        k += buf;
        k += v.text;
        for (const auto& cp : v.curve) {
            std::snprintf(buf, sizeof buf, "%.3f:%.3f,", cp.x, cp.y);
            k += buf;
        }
        for (const auto& gs : v.gradient) {
            std::snprintf(buf, sizeof buf, "%.3f/%.2f.%.2f.%.2f;", gs.position, gs.color.r,
                          gs.color.g, gs.color.b);
            k += buf;
        }
    }
    return k;
}

} // namespace

HBITMAP App::effectThumb(const EffectInstance* inst, const std::string& defId, int w, int h) const {
    if (w <= 0 || h <= 0) return nullptr;
    const std::string key =
        defId + "|" + std::to_string(w) + "x" + std::to_string(h) + "|" + paramsKey(inst) + (inst && defId=="cf.color_remap" ? std::to_string(remapActive_) : "");
    auto hit = thumbCache_.find(key);
    if (hit != thumbCache_.end()) return hit->second;

    const EffectDefinition* def = registry_.find(defId);
    ParamSet demo;
    const ParamSet* params = inst ? &inst->params : &demo;
    if (!inst && def) {
        if (bareId(defId) == "soft_clip" || bareId(defId) == "curves" || bareId(defId) == "cube_lut") demo.reset(def->params);
        else { demoParams(demo, def->params); demoOverride(demo, bareId(defId)); }
    }

    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HDC mem = CreateCompatibleDC(nullptr);
    HBITMAP bmp = mem ? CreateDIBSection(mem, &bi, DIB_RGB_COLORS, &bits, nullptr, 0) : nullptr;
    if (!mem || !bmp || !bits) {
        if (bmp) DeleteObject(bmp);
        if (mem) DeleteDC(mem);
        return nullptr;
    }
    HGDIOBJ oldBmp = SelectObject(mem, bmp);
    // Render at 4x and average coverage without sharpening or halftone dithering.
    const int scale = 4, hw = w*scale, hh = h*scale;
    BITMAPINFO hiInfo{};
    hiInfo.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    hiInfo.bmiHeader.biWidth = hw; hiInfo.bmiHeader.biHeight = -hh;
    hiInfo.bmiHeader.biPlanes = 1; hiInfo.bmiHeader.biBitCount = 32;
    hiInfo.bmiHeader.biCompression = BI_RGB;
    void* hiBits = nullptr;
    HDC hi = CreateCompatibleDC(mem);
    HBITMAP hiBmp = hi ? CreateDIBSection(hi, &hiInfo, DIB_RGB_COLORS, &hiBits, nullptr, 0) : nullptr;
    if (hi && hiBmp && hiBits) {
        HGDIOBJ oldHi = SelectObject(hi, hiBmp);
        paintArt(hi, hw, hh, bareId(defId), *params, inst ? remapActive_ : 0);
        GdiFlush();
        const uint8_t* src = static_cast<const uint8_t*>(hiBits);
        uint8_t* dst = static_cast<uint8_t*>(bits);
        for (int y=0; y<h; ++y) for (int x=0; x<w; ++x) {
            unsigned sum[3] = {0,0,0};
            for (int sy=0; sy<scale; ++sy) for (int sx=0; sx<scale; ++sx) {
                const uint8_t* px = src + (size_t(y*scale+sy)*hw+x*scale+sx)*4;
                for (int c=0;c<3;++c) sum[c]+=px[c];
            }
            uint8_t* out = dst+(size_t(y)*w+x)*4;
            for (int c=0;c<3;++c) out[c]=uint8_t((sum[c]+8)/16);
            out[3]=255;
        }
        SelectObject(hi, oldHi);
    } else paintArt(mem, w, h, bareId(defId), *params, inst ? remapActive_ : 0);
    if (hiBmp) DeleteObject(hiBmp);
    if (hi) DeleteDC(hi);
    GdiFlush();

    // Apply the effect to its own picture: every slider then shows on the tile.
    const bool wantApply = def && def->apply && !skipsApply(bareId(defId)) &&
                           (!inst || (inst->enabled && inst->mix > 0.001f));
    if (wantApply) {
        uint8_t* px = static_cast<uint8_t*>(bits);
        Image art(w, h, PixelFormat::U8);
        Image base(w, h, PixelFormat::U8);
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                const uint8_t* s = px + (size_t(y) * w + x) * 4;
                const Vec4 c{s[2] / 255.0f, s[1] / 255.0f, s[0] / 255.0f, 1.0f};
                art.set(x, y, c);
                base.set(x, y, c);
            }
        }
        RenderContext ctx;
        ctx.time = 0.0;
        ctx.frame = 0;
        ctx.renderScale = 1.0f;
        ctx.targetFormat = PixelFormat::U8;
        ctx.fullWidth = w;
        ctx.fullHeight = h;
        ctx.preview = true;
        ctx.quality = 1;
        def->apply(art, *params, ctx);
        const float k = inst ? clampf(inst->mix, 0.0f, 1.0f) : 1.0f;
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                const Vec4 e = art.get(x, y);
                const Vec4 o = base.get(x, y);
                const Vec4 c{lerpf(o.r, e.r, k), lerpf(o.g, e.g, k), lerpf(o.b, e.b, k), 1.0f};
                uint8_t* d = px + (size_t(y) * w + x) * 4;
                d[0] = Image::toU8(c.b);
                d[1] = Image::toU8(c.g);
                d[2] = Image::toU8(c.r);
                d[3] = 255;
            }
        }
    }
    // A very small coverage filter keeps the high-contrast Deflare letter
    // smooth even after the effect has been applied to its thumbnail.
    if (bareId(defId) == "deflare" && w > 2 && h > 2) {
        uint8_t* dst = static_cast<uint8_t*>(bits);
        std::vector<uint8_t> original(dst, dst + size_t(w)*h*4);
        for (int y=1; y<h-1; ++y) for (int x=1; x<w-1; ++x) {
            size_t i=(size_t(y)*w+x)*4;
            for (int c=0;c<3;++c) {
                int value=original[i+c]*8 + 2*(original[i-4+c] + original[i+4+c]
                          + original[i-size_t(w)*4+c] + original[i+size_t(w)*4+c]);
                dst[i+c]=uint8_t((value+8)/16);
            }
        }
    }
    SelectObject(mem, oldBmp);
    DeleteDC(mem);

    // Parameters churn while dragging; cap the cache instead of growing forever.
    if (thumbCache_.size() > 96) {
        for (auto& kv : thumbCache_)
            if (kv.second) DeleteObject(kv.second);
        thumbCache_.clear();
    }
    thumbCache_[key] = bmp;
    return bmp;
}

} // namespace cf
