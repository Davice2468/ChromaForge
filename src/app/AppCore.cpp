#include "App.h"
#include "ImageIO.h"
#include "../engine/CubeLut.h"
#include <filesystem>
#include "../tools/TestImage.h"
#include "../tools/PngWrite.h"
#include <algorithm>
#include <cmath>
#include <cwchar>
#include <commdlg.h>
#include <shellapi.h>
#include <cwctype>

namespace cf {
namespace {

std::wstring lower(std::wstring s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](wchar_t c) { return wchar_t(std::towlower(c)); });
    return s;
}

std::wstring baseName(const std::wstring& path) {
    size_t p = path.find_last_of(L"\\/");
    return p == std::wstring::npos ? path : path.substr(p + 1);
}

std::wstring stemOf(const std::wstring& path) {
    std::wstring name = baseName(path);
    size_t dot = name.find_last_of(L'.');
    return dot == std::wstring::npos ? name : name.substr(0, dot);
}

std::wstring dirOf(const std::wstring& path) {
    size_t p = path.find_last_of(L"\\/");
    return p == std::wstring::npos ? std::wstring() : path.substr(0, p);
}

std::string narrowAscii(const std::wstring& s) {
    std::string out;
    out.reserve(s.size());
    for (wchar_t c : s) out.push_back(c < 128 ? char(c) : '?');
    return out;
}

} // namespace

App::App() {
    chain_ = Chain();
}

App::~App() {
    shutdown();
}

void App::shutdown() {
    stopPreviewWorker();
    BmpCache* caches[] = {&resultBmp_, &sourceBmp_};
    for (BmpCache* c : caches) {
        if (c->dc) {
            DeleteDC(c->dc);
            c->dc = nullptr;
        }
        if (c->bmp) {
            DeleteObject(c->bmp);
            c->bmp = nullptr;
        }
        c->bits = nullptr;
        c->w = c->h = 0;
        c->version = 0;
    }
    HFONT* fonts[] = {&fTitle_, &fHeading_, &fBody_, &fSmall_, &fTiny_, &fBold_, &fTile_};
    for (HFONT* f : fonts) {
        if (*f) DeleteObject(*f);
        *f = nullptr;
    }
    if (wheelBmp_) {
        DeleteObject(wheelBmp_);
        wheelBmp_ = nullptr;
    }
    wheelBits_ = nullptr;
    for (auto& kv : thumbCache_)
        if (kv.second) DeleteObject(kv.second);
    thumbCache_.clear();
}

static HFONT makeFont(int dpi, int pt, int weight, const wchar_t* face, bool italic = false) {
    LOGFONTW lf{};
    lf.lfHeight = -MulDiv(pt, dpi, 72);
    lf.lfWeight = weight;
    lf.lfItalic = italic ? TRUE : FALSE;
    lf.lfQuality = CLEARTYPE_QUALITY;
    std::wcsncpy(lf.lfFaceName, face, LF_FACESIZE - 1);
    return CreateFontIndirectW(&lf);
}

bool App::init(HWND hwnd) {
    hwnd_ = hwnd;
    registry_ = createDefaultRegistry();
    wchar_t preferenceRoot[MAX_PATH]{}; DWORD n=GetEnvironmentVariableW(L"LOCALAPPDATA",preferenceRoot,MAX_PATH);
    if(n>0 && n<MAX_PATH-40) {
        std::wstring ini=std::wstring(preferenceRoot)+L"\\ChromaForge\\preferences.ini";
        for(const auto& def:registry_.all()) { std::wstring key(def.id.begin(),def.id.end()); if(GetPrivateProfileIntW(L"Favorites",key.c_str(),0,ini.c_str())) favorites_.insert(def.id); }
    }
    setDpi(96);
    DragAcceptFiles(hwnd, TRUE);
    startPreviewWorker();

    // Ship a usable procedural scene so the editor is never empty on start.
    source_ = makeTestImage(1440, 810, 0);
    original_ = source_;
    hasImage_ = true;
    source16_ = false;
    imagePath_.clear();
    rebuildSourceProxy();
    markDirty();
    updateTitle();
    setStatus(L"Sample scene loaded. Open an image or add an effect from the library.");
    return true;
}

void App::setDpi(int dpi) {
    if (dpi <= 0) dpi = 96;
    dpi_ = dpi;
    HFONT* fonts[] = {&fTitle_, &fHeading_, &fBody_, &fSmall_, &fTiny_, &fBold_, &fTile_};
    for (HFONT* f : fonts) {
        if (*f) DeleteObject(*f);
        *f = nullptr;
    }
    // Segoe UI ships with Windows, providing a consistent face in both hosts.
    fTitle_ = makeFont(dpi_, 17, FW_BOLD, L"Segoe UI", true);
    fHeading_ = makeFont(dpi_, 10, FW_BOLD, L"Segoe UI", true);
    fBody_ = makeFont(dpi_, 11, FW_SEMIBOLD, L"Segoe UI", true);
    fSmall_ = makeFont(dpi_, 10, FW_SEMIBOLD, L"Segoe UI", true);
    fTiny_ = makeFont(dpi_, 9, FW_SEMIBOLD, L"Segoe UI", true);
    fBold_ = makeFont(dpi_, 11, FW_BOLD, L"Segoe UI", true);
    fTile_ = makeFont(dpi_, 9, FW_BOLD, L"Segoe UI", true);
    if (wheelBmp_) {
        DeleteObject(wheelBmp_);
        wheelBmp_ = nullptr;
    }
    wheelBits_ = nullptr;
    wheelBmpHue_ = -1.0f;
    // Tile pictures are cached at their pixel size, which follows the DPI.
    for (auto& kv : thumbCache_)
        if (kv.second) DeleteObject(kv.second);
    thumbCache_.clear();
    markDirty(true);
}

App::Layout App::layout() const {
    Layout L;
    int W = width_, H = height_;
    int topH = S(64), toolH = S(48), chainH = S(200), statusH = S(28);
    int leftW = S(330), rightW = S(376);
    L.top = {0, 0, W, topH};
    L.toolbar = {0, topH, W, topH + toolH};
    L.status = {0, H - statusH, W, H};
    int contentTop = topH + toolH;
    int contentBottom = L.status.top;
    if (contentBottom < contentTop + S(140)) contentBottom = contentTop + S(140);
    // Library and parameter panel use the full height. The chain strip only
    // spans the centre column, so those two panels keep their space.
    L.left = {0, contentTop, tmin(leftW, W / 2), contentBottom};
    L.right = {tmax(L.left.right, W - rightW), contentTop, W, contentBottom};
    int stripH = tmin(chainH, tmax(S(120), (contentBottom - contentTop) / 2));
    L.chain = {L.left.right, contentBottom - stripH, L.right.left, contentBottom};
    L.center = {L.left.right, contentTop, L.right.left, L.chain.top};

    L.search = {L.left.left + S(14), L.left.top + S(46),
                L.left.right - S(14), L.left.top + S(46) + S(34)};

    // The category buttons sit in a permanent strip at the very bottom of the
    // library; the list keeps a free gutter on the right for its scrollbar.
    int catH = S(32);
    int catBottom = L.left.bottom - S(10);
    L.libCats = {L.left.left + S(8), catBottom - catH, L.left.right - S(10), catBottom};
    L.libraryList = {L.left.left + S(8), L.search.bottom + S(10),
                     L.left.right - S(20), L.libCats.top - S(10)};
    if (L.libraryList.bottom < L.libraryList.top + S(40))
        L.libraryList.bottom = L.libraryList.top + S(40);
    return L;
}

void App::resize(int w, int h) {
    width_ = tmax(0, w);
    height_ = tmax(0, h);
    updateImageRects();
    if (hasImage_) rebuildSourceProxy();
    markDirty(true);
}

void App::updateImageRects() {
    if (!hasImage_) return;
}

RECT App::previewImageRect() const {
    if (!hasImage_ || source_.empty() || width_ <= 0 || height_ <= 0) return RECT{0, 0, 0, 0};
    Layout L = layout();
    int margin = S(12);
    int availW = tmax(1, (L.center.right - L.center.left) - margin * 2);
    int availH = tmax(1, (L.center.bottom - L.center.top) - margin * 2);
    float ar = float(source_.width) / float(source_.height);
    // Fill the whole preview area: the image is scaled up as well as down.
    int w = availW;
    int h = int(std::lround(float(w) / ar));
    if (h > availH) {
        h = availH;
        w = int(std::lround(float(h) * ar));
    }
    w = tmax(1, w);
    h = tmax(1, h);
    int cx = (L.center.left + L.center.right) / 2;
    int cy = (L.center.top + L.center.bottom) / 2;
    w = tmax(1, int(w * previewZoom_)); h = tmax(1, int(h * previewZoom_));
    cx += previewPanX_; cy += previewPanY_;
    RECT r{cx - w / 2, cy - h / 2, cx - w / 2 + w, cy - h / 2 + h};
    return r;
}

const EffectDefinition* App::selectedDef() const {
    const EffectInstance* inst = selectedInst();
    return inst ? defFor(*inst) : nullptr;
}

EffectInstance* App::selectedInst() {
    if (sel_ < 0 || sel_ >= int(chain_.effects.size())) return nullptr;
    return &chain_.effects[size_t(sel_)];
}

const EffectInstance* App::selectedInst() const {
    if (sel_ < 0 || sel_ >= int(chain_.effects.size())) return nullptr;
    return &chain_.effects[size_t(sel_)];
}

const EffectDefinition* App::defFor(const EffectInstance& inst) const {
    return registry_.find(inst.defId);
}

void App::selectEffect(int index) {
    if (editParam_ >= 0) commitValueEdit();
    sel_ = index;
    paramScroll_ = 0.0f;
    paramScrollTarget_ = 0.0f;
    curveChannel_ = 0;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void App::addEffect(const std::string& defId) {
    if (editParam_ >= 0) commitValueEdit();
    const EffectDefinition* def = registry_.find(defId);
    if (!def) return;
    pushUndo(L"Add " + std::wstring(def->name.begin(), def->name.end()));
    EffectInstance inst = registry_.makeInstance(defId);
    const int insertAt = sel_ >= 0 && sel_ < int(chain_.effects.size()) ? sel_ + 1 : int(chain_.effects.size());
    chain_.effects.insert(chain_.effects.begin() + insertAt, std::move(inst));
    sel_ = insertAt;
    chainShift_.clear();
    const Layout L = layout();
    const RECT card = chainCardRect(sel_);
    const int left = L.chain.left + S(10), right = L.chain.right - S(10);
    if (card.right > right) chainScroll_ += float(card.right - right);
    if (card.left < left) chainScroll_ -= float(left - card.left);
    chainScroll_ = chainScrollTarget_ = clampf(chainScroll_, 0.0f, chainScrollMax());
    paramScroll_ = 0.0f;
    paramScrollTarget_ = 0.0f;
    curveChannel_ = 0;
    dirty_ = true;
    markDirty();
    setStatus(L"Added " + std::wstring(def->name.begin(), def->name.end()));
}

void App::duplicateSelected() {
    const EffectInstance* src = selectedInst();
    if (!src) return;
    pushUndo(L"Duplicate effect");
    EffectInstance copy = registry_.makeInstance(src->defId);
    copy.params = src->params;
    copy.mix = src->mix;
    copy.blend = src->blend;
    copy.mask = src->mask;
    copy.enabled = src->enabled;
    chain_.effects.insert(chain_.effects.begin() + sel_ + 1, copy);
    ++sel_;
    dirty_ = true;
    markDirty();
    setStatus(L"Effect duplicated");
}

void App::removeSelected() {
    if (sel_ < 0 || sel_ >= int(chain_.effects.size())) return;
    const EffectDefinition* def = defFor(chain_.effects[size_t(sel_)]);
    pushUndo(L"Remove effect");
    chain_.effects.erase(chain_.effects.begin() + sel_);
    if (sel_ >= int(chain_.effects.size())) sel_ = int(chain_.effects.size()) - 1;
    dirty_ = true;
    markDirty();
    setStatus(def ? L"Effect removed" : L"Effect removed");
}

void App::applyReset(int target, int paramIndex) {
    EffectInstance* inst = selectedInst();
    const EffectDefinition* def = selectedDef();
    if (!inst || !def) return;
    pushUndo(L"Reset setting");
    if (target == ResetParam) {
        if (paramIndex < 0 || paramIndex >= int(def->params.size())) return;
        const ParamDef& pd = def->params[size_t(paramIndex)];
        inst->params[pd.id] = ParamValue::fromDef(pd);
        setStatus(L"Reset " + std::wstring(pd.label.begin(), pd.label.end()));
    } else if (target == ResetMix) {
        inst->mix = 1.0f;
        setStatus(L"Mix reset to 100 %");
    } else if (target == ResetBlend) {
        inst->blend = BlendMode::Normal;
        setStatus(L"Blend mode reset to Normal");
    } else {
        MaskSettings& m = inst->mask;
        switch (target) {
            case ResetMaskLumaLow: m.lumaLow = 0.0f; break;
            case ResetMaskLumaHigh: m.lumaHigh = 1.0f; break;
            case ResetMaskLumaFeather: m.lumaFeather = 0.15f; break;
            case ResetMaskLumaInvert: m.invert = false; break;
            case ResetMaskRadialCenter: m.radialCenter = {0.5f, 0.5f}; break;
            case ResetMaskRadialRadius: m.radialRadius = 0.45f; break;
            case ResetMaskRadialFeather: m.radialFeather = 0.25f; break;
            case ResetMaskRadialInvert: m.radialInvert = false; break;
            case ResetMaskLinearStart: m.linearStart = {0.5f, 0.0f}; break;
            case ResetMaskLinearEnd: m.linearEnd = {0.5f, 1.0f}; break;
            case ResetMaskLinearFeather: m.linearFeather = 0.25f; break;
            case ResetMaskLinearInvert: m.linearInvert = false; break;
            default: break;
        }
        setStatus(L"Mask setting reset");
    }
    dirty_ = true;
    markDirty();
}

// Step size of the counter arrows: about 100 clicks across the parameter
// range, snapped to 1 / 2 / 5, but never finer than the parameter's own step.
float App::valueStep(const ParamDef& pd) const {
    if (pd.type == ParamType::Int || pd.type == ParamType::Seed) return 1.0f;
    const float span = pd.maxValue - pd.minValue;
    if (span <= 1e-6f) return tmax(0.001f, pd.step);
    const float target = span / 100.0f;
    const float mag = std::pow(10.0f, std::floor(std::log10(tmax(target, 1e-6f))));
    const float norm = target / mag;
    const float mult = norm <= 1.5f ? 1.0f : (norm <= 3.5f ? 2.0f : 5.0f);
    float step = mult * mag;
    if (pd.step > step) step = pd.step;
    return tmax(step, 1e-5f);
}

void App::beginValueEdit(int paramIndex) {
    const EffectDefinition* def = selectedDef();
    EffectInstance* inst = selectedInst();
    if (!def || !inst || paramIndex < 0 || paramIndex >= int(def->params.size())) return;
    const ParamDef& pd = def->params[size_t(paramIndex)];
    if (pd.type != ParamType::Float && pd.type != ParamType::Int &&
        pd.type != ParamType::Seed)
        return;
    editParam_ = paramIndex;
    editBuf_ = formatValue(pd, inst->params[pd.id]);
    editReplace_ = true;
    if (hwnd_) SetFocus(hwnd_);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void App::commitValueEdit() {
    if (editParam_ < 0) return;
    const int index = editParam_;
    const std::wstring text = editBuf_;
    editParam_ = -1;
    editBuf_.clear();
    editReplace_ = true;

    EffectInstance* inst = selectedInst();
    const EffectDefinition* def = selectedDef();
    if (!inst || !def || index < 0 || index >= int(def->params.size())) {
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    const ParamDef& pd = def->params[size_t(index)];
    ParamValue& pv = inst->params[pd.id];

    std::wstring buf = text;
    for (auto& c : buf)
        if (c == L',') c = L'.';
    bool ok = !buf.empty();
    double value = 0.0;
    if (ok) {
        wchar_t* end = nullptr;
        value = std::wcstod(buf.c_str(), &end);
        ok = end != nullptr && *end == L'\0' && end != buf.c_str();
    }
    if (ok) {
        pushUndo(L"Set value");
        if (pd.type == ParamType::Int || pd.type == ParamType::Seed) {
            const int v = int(std::lround(value));
            pv.i = int(tmax(pd.minValue, tmin(pd.maxValue, float(v))));
        } else {
            pv.f = clampf(float(value), pd.minValue, pd.maxValue);
        }
        dirty_ = true;
        updateTitle();
        markDirty();
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void App::cancelValueEdit() {
    if (editParam_ < 0) return;
    editParam_ = -1;
    editBuf_.clear();
    editReplace_ = true;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void App::stepParamValue(int paramIndex, int direction) {
    const EffectDefinition* def = selectedDef();
    EffectInstance* inst = selectedInst();
    if (!def || !inst || paramIndex < 0 || paramIndex >= int(def->params.size())) return;
    const ParamDef& pd = def->params[size_t(paramIndex)];
    if (pd.type != ParamType::Float && pd.type != ParamType::Int &&
        pd.type != ParamType::Seed)
        return;
    ParamValue& pv = inst->params[pd.id];
    const float step = valueStep(pd);

    pushUndo(L"Step value");
    if (pd.type == ParamType::Int || pd.type == ParamType::Seed) {
        const int v = pv.i + direction * int(tmax(1.0f, step));
        pv.i = int(tmax(pd.minValue, tmin(pd.maxValue, float(v))));
    } else {
        float v = pv.f + float(direction) * step;
        v = clampf(v, pd.minValue, pd.maxValue);
        // Snap onto the step grid so repeated clicks give clean numbers.
        v = pd.minValue + std::round((v - pd.minValue) / step) * step;
        pv.f = clampf(v, pd.minValue, pd.maxValue);
    }
    dirty_ = true;
    updateTitle();
    markDirty();
}

void App::resetSelectedParams() {
    EffectInstance* inst = selectedInst();
    const EffectDefinition* def = selectedDef();
    if (!inst || !def) return;
    pushUndo(L"Reset parameters");
    inst->params.reset(def->params);
    dirty_ = true;
    markDirty();
    setStatus(L"Parameters reset to defaults");
}

void App::markDirty(bool layoutChanged) {
    previewDirty_ = true;
    lastChange_ = GetTickCount64();
    (void)layoutChanged;
    // Repaint everything: sliders, chain cards and the preview all change.
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void App::ensureSourceProxy(bool force) {
    if (!hasImage_ || source_.empty()) return;
    RECT dst = previewImageRect();
    int w = tmax(1, int(dst.right - dst.left));
    int h = tmax(1, int(dst.bottom - dst.top));
    if (!force && sourceProxy_.width == w && sourceProxy_.height == h) return;
    sourceProxy_ = (source_.width == w && source_.height == h)
                       ? source_
                       : resizeBilinear(source_, w, h);
    buildDisplayBuffer(sourceProxy_, sourceBGRA_);
    sourceVersion_++;
}

RenderContext App::previewContext(int w, int h) const {
    RenderContext ctx;
    ctx.preview = true;
    ctx.quality = 2;
    ctx.renderScale = float(h) / float(tmax(1, source_.height));
    ctx.fullWidth = source_.width;
    ctx.fullHeight = source_.height;
    ctx.pixelAspect = 1.0f;
    ctx.time = 0.0;
    ctx.frame = 0;
    ctx.targetFormat = PixelFormat::F32;
    (void)w;
    return ctx;
}

void App::renderPreview() {
    if (!hasImage_ || source_.empty()) return;
    ensureSourceProxy();
    if (sourceProxy_.empty()) return;

    Image out = sourceProxy_;
    RenderStats stats;
    renderFailed_ = !engine_.render(out, chain_, previewContext(out.width, out.height), &stats);
    out.unpremultiply();

    result_ = std::move(out);
    proxyW_ = result_.width;
    proxyH_ = result_.height;
    lastStats_ = stats;
    buildDisplayBuffer(result_, resultBGRA_);
    resultVersion_++;
    previewRendered_ = true;
}

void App::buildDisplayBuffer(const Image& img, std::vector<uint32_t>& out) const {
    if (img.empty()) {
        out.clear();
        return;
    }
    out.resize(size_t(img.width) * size_t(img.height));
    for (int y = 0; y < img.height; ++y) {
        for (int x = 0; x < img.width; ++x) {
            Vec4 c = img.get(x, y);
            c = safeColor(c);
            float a = clampf(c.a, 0.0f, 1.0f);
            uint8_t A = Image::toU8(a);
            uint8_t R = Image::toU8(clampf(c.r, 0.0f, 1.0f) * a);
            uint8_t G = Image::toU8(clampf(c.g, 0.0f, 1.0f) * a);
            uint8_t B = Image::toU8(clampf(c.b, 0.0f, 1.0f) * a);
            out[size_t(y) * size_t(img.width) + size_t(x)] =
                (uint32_t(A) << 24) | (uint32_t(R) << 16) | (uint32_t(G) << 8) | uint32_t(B);
        }
    }
}

void App::rebuildSourceProxy() {
    if (!hasImage_) {
        sourceProxy_ = Image();
        sourceBGRA_.clear();
        return;
    }
    ensureSourceProxy(true);
}

bool App::renderFullResolution(Image& out, RenderStats* stats) {
    if (!hasImage_ || source_.empty()) return false;
    out = source_;
    RenderContext ctx;
    ctx.preview = false;
    ctx.quality = 2;
    ctx.renderScale = 1.0f;
    ctx.fullWidth = source_.width;
    ctx.fullHeight = source_.height;
    ctx.pixelAspect = 1.0f;
    Image copy = source_;
    bool ok = engine_.render(copy, chain_, ctx, stats);
    copy.unpremultiply();
    out = std::move(copy);
    return ok;
}

float App::libScrollMax() const {
    Layout L = layout();
    return tmax(0.0f, libContentH_ - float(L.libraryList.bottom - L.libraryList.top));
}

float App::paramScrollMax() const {
    int viewH = int(paramView_.bottom - paramView_.top);
    if (viewH <= 0) return 0.0f;
    return tmax(0.0f, paramContentH_ - float(viewH));
}

float App::chainScrollMax() const {
    Layout L = layout();
    return tmax(0.0f, float(chainContentWidth()) - float(L.chain.right - L.chain.left - S(20)));
}

// Scroll offsets snap to their target and are only clamped to the current
// content size; there is no easing (smooth scrolling was removed).
void App::tickScrollAnimation() {
    libScrollTarget_ = clampf(libScrollTarget_, 0.0f, libScrollMax());
    paramScrollTarget_ = clampf(paramScrollTarget_, 0.0f, paramScrollMax());
    chainScrollTarget_ = clampf(chainScrollTarget_, 0.0f, chainScrollMax());
    libScroll_ = libScrollTarget_;
    paramScroll_ = paramScrollTarget_;
    chainScroll_ = chainScrollTarget_;
}

void App::timer() {
    tickScrollAnimation();
    if (drag_ == Drag::ChainCard && chainDragMoved_) {
        const Layout L = layout();
        float delta = 0.0f;
        if (hotX_ < L.chain.left + S(42)) delta = -float(S(9));
        else if (hotX_ > L.chain.right - S(42)) delta = float(S(9));
        if (delta != 0.0f) {
            chainScroll_ = chainScrollTarget_ = clampf(chainScroll_ + delta, 0.0f, chainScrollMax());
            dragChainTo_ = chainCardInsertAt(hotX_);
        }
        InvalidateRect(hwnd_, &L.chain, FALSE);
    }
    if (!hasImage_ || !previewDirty_ || width_ <= 0 || height_ <= 0) return;
    if (IsIconic(hwnd_)) return;
    if (GetTickCount64() - lastChange_ < 25) return;
    // Hand the render to the worker thread so dragging a slider never stalls.
    previewDirty_ = false;
    submitPreview();
}

void App::applyToSource() {
    if (!hasImage_) return;
    if (chain_.effects.empty()) {
        setStatus(L"Nothing to apply - the effect chain is empty.");
        return;
    }
    pushUndo(L"Apply effects", true);
    int saved = sel_;
    SetCursor(LoadCursorW(nullptr, IDC_WAIT));
    Image out;
    RenderStats stats;
    bool ok = renderFullResolution(out, &stats);
    if (!ok) {
        setStatus(L"Render failed - image left unchanged.");
        return;
    }
    source_ = std::move(out);
    chain_.effects.clear();
    chain_.bypass = false;
    chain_.globalMix = 1.0f;
    sel_ = -1;
    (void)saved;
    previewDirty_ = true;
    dirty_ = true;
    rebuildSourceProxy();
    renderPreview();
    previewDirty_ = false;
    InvalidateRect(hwnd_, nullptr, FALSE);
    wchar_t buf[160];
    std::swprintf(buf, 160, L"Applied to image (%.1f ms). Chain cleared.", stats.elapsedMs);
    setStatus(buf);
}

void App::revertImage() {
    if (!hasImage_) return;
    pushUndo(L"Revert image", true);
    source_ = original_;
    chain_.effects.clear();
    chain_.bypass = false;
    chain_.globalMix = 1.0f;
    sel_ = -1;
    previewDirty_ = true;
    dirty_ = false;
    rebuildSourceProxy();
    renderPreview();
    previewDirty_ = false;
    InvalidateRect(hwnd_, nullptr, FALSE);
    setStatus(L"Image reverted to the original import.");
}

void App::pushUndo(const std::wstring& label, bool withImage) {
    Snapshot s;
    s.chain = chain_;
    s.hasImage = withImage;
    if (withImage) s.image = source_;
    undo_.push_back(std::move(s));
    if (undo_.size() > 32) undo_.erase(undo_.begin());
    redo_.clear();
    dirty_ = true;
    (void)label;
}

void App::undo() {
    if (undo_.empty()) {
        setStatus(L"Nothing to undo.");
        return;
    }
    Snapshot s = std::move(undo_.back());
    undo_.pop_back();
    Snapshot cur;
    cur.chain = chain_;
    cur.hasImage = s.hasImage;
    if (s.hasImage) cur.image = source_;
    redo_.push_back(std::move(cur));
    chain_ = std::move(s.chain);
    if (s.hasImage) {
        source_ = std::move(s.image);
        rebuildSourceProxy();
    }
    if (sel_ >= int(chain_.effects.size())) sel_ = int(chain_.effects.size()) - 1;
    previewDirty_ = true;
    dirty_ = true;
    renderPreview();
    previewDirty_ = false;
    InvalidateRect(hwnd_, nullptr, FALSE);
    setStatus(L"Undo");
}

void App::redo() {
    if (redo_.empty()) {
        setStatus(L"Nothing to redo.");
        return;
    }
    Snapshot s = std::move(redo_.back());
    redo_.pop_back();
    Snapshot cur;
    cur.chain = chain_;
    cur.hasImage = s.hasImage;
    if (s.hasImage) cur.image = source_;
    undo_.push_back(std::move(cur));
    chain_ = std::move(s.chain);
    if (s.hasImage) {
        source_ = std::move(s.image);
        rebuildSourceProxy();
    }
    if (sel_ >= int(chain_.effects.size())) sel_ = int(chain_.effects.size()) - 1;
    previewDirty_ = true;
    dirty_ = true;
    renderPreview();
    previewDirty_ = false;
    InvalidateRect(hwnd_, nullptr, FALSE);
    setStatus(L"Redo");
}

void App::setStatus(const std::wstring& text) {
    status_ = text;
    statusTime_ = GetTickCount64();
    Layout L = layout();
    InvalidateRect(hwnd_, &L.status, FALSE);
}

void App::updateTitle() {
    std::wstring title = L"ChromaForge";
    if (embedded_ && !depthLabel_.empty()) {
        title += L" - ";
        title += depthLabel_;
    }
    if (hasImage_) {
        title += L" - ";
        title += imagePath_.empty() ? L"Sample Scene" : baseName(imagePath_);
    }
    if (dirty_ && hasImage_) title += L" *";
    SetWindowTextW(hwnd_, title.c_str());
}

void App::openDroppedFile(const std::wstring& path) {
    Image img;
    ImageLoadResult res = loadImageFile(path, img);
    if (!res.ok) {
        MessageBoxW(hwnd_, res.error.c_str(), L"ChromaForge", MB_ICONERROR | MB_OK);
        return;
    }
    pushUndo(L"Open image", true);
    source_ = std::move(img);
    original_ = source_;
    imagePath_ = path;
    hasImage_ = true;
    source16_ = res.sixteenBit;
    chain_.effects.clear();
    chain_.bypass = false;
    chain_.globalMix = 1.0f;
    sel_ = -1;
    undo_.clear();
    redo_.clear();
    dirty_ = false;
    previewDirty_ = true;
    rebuildSourceProxy();
    renderPreview();
    previewDirty_ = false;
    InvalidateRect(hwnd_, nullptr, FALSE);
    updateTitle();
    wchar_t buf[256];
    std::swprintf(buf, 256, L"Loaded %s (%d x %d%s)", baseName(path).c_str(),
                  source_.width, source_.height, res.sixteenBit ? L", 16-bit" : L"");
    setStatus(buf);
}

void App::openImageDialog() {
    wchar_t file[MAX_PATH * 2] = L"";
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd_;
    ofn.lpstrFilter =
        L"Images\0*.png;*.jpg;*.jpeg;*.bmp;*.tif;*.tiff;*.webp\0"
        L"PNG\0*.png\0JPEG\0*.jpg;*.jpeg\0All files\0*.*\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH * 2;
    ofn.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
    if (GetOpenFileNameW(&ofn)) openDroppedFile(file);
}

void App::saveImageDialog() {
    if (!hasImage_) {
        setStatus(L"No image to save.");
        return;
    }
    std::wstring name = imagePath_.empty() ? L"ChromaForge.png"
                                           : stemOf(imagePath_) + L"_graded.png";
    wchar_t file[MAX_PATH * 2] = L"";
    std::wcsncpy(file, name.c_str(), MAX_PATH * 2 - 1);
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd_;
    ofn.lpstrFilter = L"16-bit PNG\0*.png\0PNG (8-bit)\0*.png\0JPEG\0*.jpg\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH * 2;
    ofn.lpstrDefExt = L"png";
    std::wstring initialDir = dirOf(imagePath_);
    if (!initialDir.empty()) ofn.lpstrInitialDir = initialDir.c_str();
    ofn.Flags = OFN_EXPLORER | OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
    ofn.nFilterIndex = source16_ ? 1 : 2;
    if (!GetSaveFileNameW(&ofn)) return;

    int filter = int(ofn.nFilterIndex);
    std::wstring path = file;
    if (path.find_last_of(L'.') == std::wstring::npos)
        path += (filter == 3) ? L".jpg" : L".png";
    saveResultTo(path, filter == 1);
}

void App::saveResultTo(const std::wstring& path, bool png16) {
    SetCursor(LoadCursorW(nullptr, IDC_WAIT));
    Image out;
    RenderStats stats;
    if (!chain_.effects.empty()) {
        if (!renderFullResolution(out, &stats)) {
            MessageBoxW(hwnd_, L"The effect chain could not be rendered.", L"ChromaForge",
                        MB_ICONERROR | MB_OK);
            return;
        }
    } else {
        out = source_;
    }
    std::wstring error;
    bool ok;
    if (png16) ok = savePng16File(path, out, error);
    else ok = saveImageFile(path, out, path.size() >= 4 &&
                                  lower(path.substr(path.size() - 4)) == L".jpg", error);
    if (!ok) MessageBoxW(hwnd_, error.c_str(), L"ChromaForge", MB_ICONERROR | MB_OK);
    else {
        dirty_ = false;
        updateTitle();
        wchar_t buf[300];
        std::swprintf(buf, 300, L"Saved %s (%d x %d, %s)",
                      baseName(path).c_str(), out.width, out.height,
                      png16 ? L"16-bit PNG" : L"8-bit");
        setStatus(buf);
    }
}

static std::string utf8Path(const std::wstring& path) {
    if(path.empty()) return {};
    int n=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,path.data(),int(path.size()),nullptr,0,nullptr,nullptr);
    if(n<=0) return {};
    std::string result(size_t(n),'\0'); WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,path.data(),int(path.size()),result.data(),n,nullptr,nullptr); return result;
}
std::wstring App::sharedLutFolder() const {
    wchar_t root[MAX_PATH]{}; DWORD n=GetEnvironmentVariableW(L"ProgramFiles",root,MAX_PATH);
    if(n==0 || n>=MAX_PATH) return {};
    const std::wstring mediaCore=std::wstring(root)+L"\\Adobe\\Common\\Plug-ins\\7.0\\MediaCore";
    const std::wstring presets=mediaCore+L"\\Sora Plugins\\ChromaForge\\Presets";
    std::error_code ec;
    return std::filesystem::is_directory(presets,ec) ? presets : mediaCore+L"\\ChromaForge\\Presets";
}
std::wstring App::userLutFolder() const {
    wchar_t root[MAX_PATH]{}; DWORD n=GetEnvironmentVariableW(L"APPDATA",root,MAX_PATH);
    if(n==0 || n>=MAX_PATH) return {};
    std::wstring dir=std::wstring(root)+L"\\ChromaForge"; CreateDirectoryW(dir.c_str(),nullptr);
    dir+=L"\\Presets"; CreateDirectoryW(dir.c_str(),nullptr); return dir;
}
void App::setCubePath(const std::wstring& path) {
    EffectInstance* inst=selectedInst(); const EffectDefinition* def=selectedDef();
    if(!inst || !def || def->id!="cf.cube_lut") return;
    std::string utf8=utf8Path(path);
    if(!path.empty()) {
        CubeLut lut; std::string error;
        if(utf8.empty() || !readCube(utf8,lut,error)) {
            std::wstring message=L"Could not load this .cube LUT: "+std::wstring(error.begin(),error.end());
            MessageBoxW(hwnd_,message.c_str(),L"ChromaForge",MB_OK|MB_ICONERROR); return;
        }
    }
    pushUndo(L"Change LUT"); inst->params["lutPath"].text=utf8; dirty_=true; markDirty();
    setStatus(path.empty() ? L"LUT cleared." : L"LUT loaded: "+baseName(path));
}
void App::chooseLutPreset(RECT anchor) {
    popupItems_.clear(); lutPresetPaths_.clear(); popupScroll_=0;
    popupItems_.push_back(L"Identity (no LUT)"); lutPresetPaths_.push_back(L"");
    for(const auto& folder:{sharedLutFolder(),userLutFolder()}) {
        if(folder.empty()) continue;
        std::error_code ec;
        std::vector<std::filesystem::path> paths;
        for(std::filesystem::directory_iterator it(std::filesystem::path(folder),ec),end; !ec && it!=end; it.increment(ec)) {
            if(!it->is_regular_file(ec)) continue;
            std::wstring ext=lower(it->path().extension().wstring()); if(ext==L".cube") paths.push_back(it->path());
        }
        std::sort(paths.begin(),paths.end());
        for(const auto& p:paths) {popupItems_.push_back(p.stem().wstring()); lutPresetPaths_.push_back(p.wstring());}
    }
    popupKind_=3; popupAnchor_=anchor; popupParam_=-1; InvalidateRect(hwnd_,nullptr,FALSE);
}
void App::loadCubeDialog() {
    wchar_t file[MAX_PATH*4]{}; OPENFILENAMEW ofn{}; ofn.lStructSize=sizeof(ofn); ofn.hwndOwner=hwnd_;
    ofn.lpstrFilter=L"Cube LUT (*.cube)\0*.cube\0All files\0*.*\0"; ofn.lpstrFile=file; ofn.nMaxFile=MAX_PATH*4;
    ofn.Flags=OFN_EXPLORER|OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR;
    if(GetOpenFileNameW(&ofn)) setCubePath(file);
}
void App::saveCubeDialog() {
    EffectInstance* inst=selectedInst(); const EffectDefinition* def=selectedDef();
    if(!inst || !def || def->id!="cf.cube_lut") return;
    wchar_t file[MAX_PATH*4]=L"My ChromaForge Look.cube"; std::wstring initial=userLutFolder();
    OPENFILENAMEW ofn{}; ofn.lStructSize=sizeof(ofn); ofn.hwndOwner=hwnd_; ofn.lpstrFilter=L"3D Cube LUT (*.cube)\0*.cube\0";
    ofn.lpstrFile=file; ofn.nMaxFile=MAX_PATH*4; ofn.lpstrDefExt=L"cube"; ofn.lpstrInitialDir=initial.empty()?nullptr:initial.c_str();
    ofn.Flags=OFN_EXPLORER|OFN_OVERWRITEPROMPT|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR;
    if(!GetSaveFileNameW(&ofn)) return;
    std::string error; if(!writeCube(utf8Path(file),inst->params,error)) {
        std::wstring msg=L"Could not save this LUT: "+std::wstring(error.begin(),error.end()); MessageBoxW(hwnd_,msg.c_str(),L"ChromaForge",MB_OK|MB_ICONERROR); return;
    }
    pushUndo(L"Save LUT look"); inst->params["lutPath"].text=utf8Path(file);
    for(const auto& param:def->params) if(param.type==ParamType::Float) inst->params[param.id]=ParamValue::fromDef(param);
    dirty_=true; markDirty(); setStatus(std::wstring(L"LUT saved: ")+baseName(file));
}
void App::openLutFolder(bool shared) {
    std::wstring path=shared?sharedLutFolder():userLutFolder();
    if(path.empty() || GetFileAttributesW(path.c_str())==INVALID_FILE_ATTRIBUTES) {
        MessageBoxW(hwnd_,L"The presets folder does not exist yet. Reinstall the ChromaForge presets or use My LUTs.",L"ChromaForge",MB_OK|MB_ICONINFORMATION); return;
    }
    if((INT_PTR)ShellExecuteW(hwnd_,L"open",path.c_str(),nullptr,nullptr,SW_SHOWNORMAL)<=32)
        MessageBoxW(hwnd_,L"Could not open the presets folder.",L"ChromaForge",MB_OK|MB_ICONERROR);
}

void App::savePresetDialog() {
    wchar_t file[MAX_PATH * 2] = L"ChromaForge_Chain.json";
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd_;
    ofn.lpstrFilter = L"ChromaForge Chain\0*.json\0All files\0*.*\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH * 2;
    ofn.lpstrDefExt = L"json";
    ofn.Flags = OFN_EXPLORER | OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
    if (!GetSaveFileNameW(&ofn)) return;
    if (!savePresetFile(file)) {
        MessageBoxW(hwnd_, L"Could not write the preset file.", L"ChromaForge",
                    MB_ICONERROR | MB_OK);
        return;
    }
    setStatus(std::wstring(L"Chain preset saved: ") + baseName(file));
}

void App::loadPresetDialog() {
    wchar_t file[MAX_PATH * 2] = L"";
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd_;
    ofn.lpstrFilter = L"ChromaForge Chain\0*.json\0All files\0*.*\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH * 2;
    ofn.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
    if (!GetOpenFileNameW(&ofn)) return;
    if (!loadPresetFile(file)) return;
    wchar_t buf[300];
    std::swprintf(buf, 300, L"Loaded chain preset: %s (%zu effects)",
                  baseName(file).c_str(), chain_.effects.size());
    setStatus(buf);
}

bool App::savePresetFile(const std::wstring& path) {
    std::string text = serializeChain(chain_, registry_, 2);
    FILE* f = _wfopen(path.c_str(), L"wb");
    if (!f) return false;
    std::fwrite(text.data(), 1, text.size(), f);
    std::fclose(f);
    return true;
}

bool App::loadPresetFile(const std::wstring& path) {
    FILE* f = _wfopen(path.c_str(), L"rb");
    if (!f) {
        setStatus(L"Could not open the preset file.");
        return false;
    }
    std::fseek(f, 0, SEEK_END);
    long size = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    std::string text;
    if (size > 0) {
        text.resize(size_t(size));
        size_t got = std::fread(&text[0], 1, size_t(size), f);
        text.resize(got);
    }
    std::fclose(f);
    Chain loaded;
    std::string error;
    if (!deserializeChain(text, registry_, loaded, error)) {
        std::wstring msg = L"Could not load preset: ";
        msg += std::wstring(error.begin(), error.end());
        MessageBoxW(hwnd_, msg.c_str(), L"ChromaForge", MB_ICONERROR | MB_OK);
        return false;
    }
    pushUndo(L"Load preset");
    chain_ = std::move(loaded);
    sel_ = chain_.effects.empty() ? -1 : 0;
    paramScroll_ = 0.0f;
    paramScrollTarget_ = 0.0f;
    curveChannel_ = 0;
    previewDirty_ = true;
    dirty_ = true;
    renderPreview();
    previewDirty_ = false;
    InvalidateRect(hwnd_, nullptr, FALSE);
    updateTitle();
    return true;
}

void App::buildDemoChain() {
    chain_.effects.clear();
    undo_.clear();
    redo_.clear();
    const char* ids[] = {"cf.exposure", "cf.three_way", "cf.lift_gamma_gain",
                         "cf.bloom", "cf.camera_dirt", "cf.vignette",
                         "cf.film_grain"};
    for (const char* id : ids) {
        if (!registry_.find(id)) continue;
        chain_.effects.push_back(registry_.makeInstance(id));
    }
    if (!chain_.effects.empty()) {
        // A couple of visible (but restrained) defaults so the demo reads clearly.
        for (auto& inst : chain_.effects) {
            if (inst.defId == "cf.exposure") inst.params["exposure"].f = 0.28f;
            if (inst.defId == "cf.bloom") inst.params["intensity"].f = 0.55f;
            if (inst.defId == "cf.lift_gamma_gain") inst.params["gammaBrightness"].f = 0.06f;
            if (inst.defId == "cf.vignette") inst.params["amount"].f = -0.7f;
        }
        sel_ = 2; // Lift Gamma Gain: shows the colour wheels
    }
    paramScroll_ = 0.0f;
    chainScroll_ = 0.0f;
    paramScrollTarget_ = 0.0f;
    chainScrollTarget_ = 0.0f;
    dirty_ = true;
    renderNow();
    InvalidateRect(hwnd_, nullptr, FALSE);
    updateTitle();
}

void App::renderNow() {
    if (!hasImage_) return;
    renderPreview();
    previewDirty_ = false;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

bool App::snapshotUi(const std::wstring& path) {
    if (width_ <= 0 || height_ <= 0) return false;
    HDC screen = GetDC(hwnd_);
    HDC mem = CreateCompatibleDC(screen);
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = width_;
    bi.bmiHeader.biHeight = -height_;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    bool ok = false;
    if (bmp && bits) {
        HGDIOBJ old = SelectObject(mem, bmp);
        paint(mem, width_, height_);
        GdiFlush();
        std::vector<uint8_t> rgba(size_t(width_) * size_t(height_) * 4);
        const uint8_t* src = reinterpret_cast<const uint8_t*>(bits);
        for (size_t i = 0; i < size_t(width_) * size_t(height_); ++i) {
            rgba[i * 4 + 0] = src[i * 4 + 2];
            rgba[i * 4 + 1] = src[i * 4 + 1];
            rgba[i * 4 + 2] = src[i * 4 + 0];
            rgba[i * 4 + 3] = 255;
        }
        ok = writePngRGBA8(narrowAscii(path), width_, height_, rgba);
        SelectObject(mem, old);
    }
    if (bmp) DeleteObject(bmp);
    DeleteDC(mem);
    ReleaseDC(hwnd_, screen);
    return ok;
}

void App::setDepthLabel(std::wstring label) {
    depthLabel_ = std::move(label);
    InvalidateRect(hwnd_, nullptr, FALSE);
    updateTitle();
}

void App::setEmbeddedSource(const Image& img, int bpc) {
    source_ = img;
    original_ = img;
    hasImage_ = !img.empty();
    bpc_ = bpc;
    chain_.effects.clear();
    chain_.bypass = false;
    chain_.globalMix = 1.0f;
    sel_ = -1;
    undo_.clear();
    redo_.clear();
    dirty_ = false;
    previewDirty_ = true;
    rebuildSourceProxy();
    if (hasImage_) {
        renderPreview();
        previewDirty_ = false;
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
    updateTitle();
}

void App::setEmbeddedChain(const Chain& chain) {
    chain_ = chain;
    sel_ = chain_.effects.empty() ? -1 : 0;
    paramScroll_ = 0.0f;
    chainScroll_ = 0.0f;
    paramScrollTarget_ = 0.0f;
    chainScrollTarget_ = 0.0f;
    curveChannel_ = 0;
    undo_.clear();
    redo_.clear();
    dirty_ = !chain_.effects.empty();
    previewDirty_ = true;
    if (hasImage_) {
        renderPreview();
        previewDirty_ = false;
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
    updateTitle();
}

void App::requestApply() {
    editorResult_ = EditorResult::Applied;
    if (hwnd_) PostMessageW(hwnd_, WM_CLOSE, 0, 0);
}

void App::requestCancel() {
    editorResult_ = EditorResult::Cancelled;
    if (hwnd_) PostMessageW(hwnd_, WM_CLOSE, 0, 0);
}

void App::reloadFrame() {
    if (!frameProvider_) return;
    Image frame = frameProvider_();
    if (frame.empty()) {
        setStatus(L"No host frame is available yet - render the timeline once, then try again.");
        return;
    }
    pushUndo(L"Reload frame", true);
    source_ = frame;
    original_ = frame;
    hasImage_ = true;
    rebuildSourceProxy();
    renderPreview();
    previewDirty_ = false;
    InvalidateRect(hwnd_, nullptr, FALSE);
    setStatus(L"Host frame reloaded from After Effects.");
}

void App::startPreviewWorker() {
    if (previewThread_.joinable()) return;
    previewQuit_ = false;
    previewThread_ = std::thread([this]() { previewWorkerLoop(); });
}

void App::stopPreviewWorker() {
    {
        std::lock_guard<std::mutex> lock(previewMutex_);
        previewQuit_ = true;
    }
    previewCv_.notify_all();
    if (previewThread_.joinable()) previewThread_.join();
}

void App::submitPreview() {
    if (!hasImage_ || sourceProxy_.empty()) return;
    PreviewJob job;
    job.chain = chain_;
    job.source = sourceProxy_;
    job.ctx = previewContext(sourceProxy_.width, sourceProxy_.height);
    job.serial = ++previewSerial_;
    {
        std::lock_guard<std::mutex> lock(previewMutex_);
        if (previewQuit_) return;
        previewJob_ = std::move(job);
        previewHasJob_ = true;
    }
    previewInFlight_ = true;
    previewCv_.notify_one();
}

void App::previewWorkerLoop() {
    for (;;) {
        PreviewJob job;
        {
            std::unique_lock<std::mutex> lock(previewMutex_);
            previewCv_.wait(lock, [this]() { return previewQuit_ || previewHasJob_; });
            if (previewQuit_) return;
            job = std::move(previewJob_);
            previewHasJob_ = false;
        }

        Image out = job.source;
        RenderStats stats;
        bool ok = engine_.render(out, job.chain, job.ctx, &stats);
        out.unpremultiply();

        {
            std::lock_guard<std::mutex> lock(previewMutex_);
            if (previewQuit_) return;
            previewOut_ = std::move(out);
            previewStats_ = stats;
            previewOk_ = ok;
            previewHasResult_ = true;
            previewDoneSerial_ = job.serial;
        }
        if (hwnd_) PostMessageW(hwnd_, kPreviewReadyMessage, 0, 0);
    }
}

void App::onPreviewReady() {
    Image out;
    RenderStats stats;
    bool ok = true;
    {
        std::lock_guard<std::mutex> lock(previewMutex_);
        if (!previewHasResult_) {
            previewInFlight_ = false;
            return;
        }
        out = std::move(previewOut_);
        stats = previewStats_;
        ok = previewOk_;
        previewHasResult_ = false;
    }
    previewInFlight_ = false;
    if (out.empty()) return;
    result_ = std::move(out);
    proxyW_ = result_.width;
    proxyH_ = result_.height;
    lastStats_ = stats;
    renderFailed_ = !ok;
    buildDisplayBuffer(result_, resultBGRA_);
    resultVersion_++;
    previewRendered_ = true;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

bool App::confirmClose() {
    if (embedded_) return true;
    if (!hasImage_ || (!dirty_ && chain_.effects.empty())) return true;
    int r = MessageBoxW(hwnd_,
                        L"Close ChromaForge without applying or saving the current chain?",
                        L"ChromaForge", MB_ICONQUESTION | MB_YESNO | MB_DEFBUTTON2);
    return r == IDYES;
}

} // namespace cf
