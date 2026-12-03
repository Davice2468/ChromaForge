#include "App.h"

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <commdlg.h>

namespace cf {
namespace {

bool inRect(const RECT& r, int x, int y) {
    return x >= r.left && x < r.right && y >= r.top && y < r.bottom;
}

std::wstring widen(const std::string& s) { return std::wstring(s.begin(), s.end()); }

// Slider tracks are inset by the knob radius, so the pointer is mapped onto
// the visible track rather than the full hit rectangle.
float sliderT(const RECT& r, int x, int inset) {
    int left = r.left + inset;
    int right = r.right - inset;
    if (right <= left) return 0.0f;
    return clampf(float(x - left) / float(right - left), 0.0f, 1.0f);
}

float sliderValue(const RECT& r, int x, float mn, float mx, int inset) {
    return mn + (mx - mn) * sliderT(r, x, inset);
}

} // namespace

Hit App::hitTest(int x, int y) const {
    for (auto it = hits_.rbegin(); it != hits_.rend(); ++it)
        if (inRect(it->r, x, y)) return *it;
    return Hit{};
}

void App::mouseDown(int x, int y, bool doubleClick) {
    hotX_ = x;
    hotY_ = y;

    if (popupKind_ != 0) {
        Hit ph{};
        for (auto it = popupHits_.rbegin(); it != popupHits_.rend(); ++it) {
            if (inRect(it->r, x, y)) { ph = *it; break; }
        }
        if (ph.kind == HitKind::PopupItem) {
            int index = ph.a;
            if (popupKind_ == 1) {
                EffectInstance* inst = selectedInst();
                const EffectDefinition* def = selectedDef();
                if (inst && def && popupParam_ >= 0 && popupParam_ < int(def->params.size())) {
                    pushUndo(L"Change parameter");
                    inst->params[def->params[size_t(popupParam_)].id].i =
                        tmax(0, tmin(int(def->params[size_t(popupParam_)].choices.size()) - 1,
                                            index));
                    dirty_ = true;
                    markDirty();
                }
            } else if (popupKind_ == 3) {
                if(index>=0 && index<int(lutPresetPaths_.size())) setCubePath(lutPresetPaths_[size_t(index)]);
            } else if (popupKind_ == 2) {
                EffectInstance* inst = selectedInst();
                if (inst) {
                    pushUndo(L"Change blend mode");
                    inst->blend = BlendMode(tmax(0, tmin(9, index)));
                    dirty_ = true;
                    markDirty();
                }
            }
        }
        popupKind_ = 0;
        popupItems_.clear();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }

    Hit h = hitTest(x, y);
    // Leaving an open number field commits what was typed.
    if (editParam_ >= 0 && !(h.kind == HitKind::ParamValueEdit && h.a == editParam_))
        commitValueEdit();
    if (h.kind != HitKind::SearchBox) searchFocus_ = false;

    switch (h.kind) {
        case HitKind::None:
            return;
        case HitKind::ButtonOpen:
            if (embedded_) reloadFrame();
            else openImageDialog();
            return;
        case HitKind::ButtonSave: saveImageDialog(); return;
        case HitKind::ButtonApply:
            if (embedded_) requestApply();
            else applyToSource();
            return;
        case HitKind::ButtonRevert:
            if (embedded_) requestCancel();
            else revertImage();
            return;
        case HitKind::ButtonLoadPreset: loadPresetDialog(); return;
        case HitKind::ButtonSavePreset: savePresetDialog(); return;
        case HitKind::ToggleBypass:
            pushUndo(L"Toggle bypass");
            chain_.bypass = !chain_.bypass;
            dirty_ = true;
            markDirty();
            return;
        case HitKind::CompareOrientation:
            compareHorizontal_ = !compareHorizontal_; compare_ = true;
            InvalidateRect(hwnd_, nullptr, FALSE); return;
        case HitKind::CompareDivider:
            drag_ = Drag::Compare; SetCapture(hwnd_); return;
        case HitKind::PreviewPan:
            drag_ = Drag::Pan; dragStart_ = POINT{x,y}; SetCapture(hwnd_); return;
        case HitKind::ParamGroup:
            if(h.a>=0 && h.a<4) { remapOpen_[h.a]=!remapOpen_[h.a]; remapActive_=h.a; InvalidateRect(hwnd_,nullptr,FALSE); } return;
        case HitKind::ParamPick:
            pickParam_=h.a; setStatus(L"Click the image to sample a colour. Press Escape to cancel."); InvalidateRect(hwnd_,nullptr,FALSE); return;
        case HitKind::PreviewPick: {
            const EffectDefinition* def=selectedDef(); EffectInstance* inst=selectedInst(); RECT dst=previewImageRect();
            if(def && inst && pickParam_>=0 && pickParam_<int(def->params.size()) && !result_.empty()) {
                int px=tmax(0,tmin(result_.width-1,int((x-dst.left)*float(result_.width)/tmax(1,int(dst.right-dst.left)))));
                int py=tmax(0,tmin(result_.height-1,int((y-dst.top)*float(result_.height)/tmax(1,int(dst.bottom-dst.top)))));
                Vec4 c=result_.get(px,py); pushUndo(L"Sample colour"); inst->params[def->params[size_t(pickParam_)].id].color=c; dirty_=true; markDirty();
            }
            pickParam_=-1; InvalidateRect(hwnd_,nullptr,FALSE); return;
        }
        case HitKind::LutPreset: chooseLutPreset(h.r); return;
        case HitKind::LutLoad: loadCubeDialog(); return;
        case HitKind::LutSave: saveCubeDialog(); return;
        case HitKind::LutFolder: openLutFolder(true); return;
        case HitKind::LutUserFolder: openLutFolder(false); return;
        case HitKind::ScopesToggle:
            showScopes_=!showScopes_; InvalidateRect(hwnd_,nullptr,FALSE); return;
        case HitKind::FavoritesFilter:
            favoritesOnly_=!favoritesOnly_; libScroll_=libScrollTarget_=0; InvalidateRect(hwnd_,nullptr,FALSE); return;
        case HitKind::LibraryFavorite:
            if(h.a>=0 && h.a<int(registry_.all().size())) {
                const std::string id=registry_.all()[size_t(h.a)].id;
                if(favorites_.count(id)) favorites_.erase(id); else favorites_.insert(id);
                wchar_t path[MAX_PATH]{}; DWORD n=GetEnvironmentVariableW(L"LOCALAPPDATA",path,MAX_PATH);
                if(n>0 && n<MAX_PATH-40) {
                    std::wstring dir=std::wstring(path)+L"\\ChromaForge"; CreateDirectoryW(dir.c_str(),nullptr);
                    std::wstring ini=dir+L"\\preferences.ini", key(id.begin(),id.end());
                    WritePrivateProfileStringW(L"Favorites",key.c_str(),favorites_.count(id)?L"1":L"0",ini.c_str());
                }
                InvalidateRect(hwnd_,nullptr,FALSE);
            } return;
        case HitKind::ToggleCompare:
            compare_ = !compare_;
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        case HitKind::GlobalMix:
            beginParamDrag(HitKind::GlobalMix, -1, 0);
            dragParamTo(x, y);
            return;
        case HitKind::LibraryItem:
            libSel_ = h.a;
            // A single click adds the effect; the follow-up WM_LBUTTONDBLCLK
            // must not add a second copy.
            if (!doubleClick && h.a >= 0 && h.a < int(registry_.all().size()))
                addEffect(registry_.all()[size_t(h.a)].id);
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        case HitKind::SearchBox:
            searchFocus_ = true;
            SetFocus(hwnd_);
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        case HitKind::ChainCard:
            selectEffect(h.a);
            // Start a potential drag: the card is only reordered once the
            // pointer really moved.
            drag_ = Drag::ChainCard;
            dragChainFrom_ = h.a;
            dragChainTo_ = h.a;
            dragStart_ = POINT{x, y};
            { RECT card = chainCardRect(h.a); chainGrabX_ = x - card.left; chainGrabY_ = y - card.top; }
            chainShift_.assign(chain_.effects.size(), 0.0f);
            chainDragMoved_ = false;
            SetCapture(hwnd_);
            return;
        case HitKind::LibraryCategory:
            libCat_ = h.a;
            libScroll_ = 0.0f;
            libScrollTarget_ = 0.0f;
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        case HitKind::ChainEnable: {
            if (h.a < 0 || h.a >= int(chain_.effects.size())) return;
            pushUndo(L"Toggle effect");
            chain_.effects[size_t(h.a)].enabled = !chain_.effects[size_t(h.a)].enabled;
            dirty_ = true;
            markDirty();
            return;
        }
        case HitKind::ChainRemove:
            sel_ = h.a;
            removeSelected();
            return;
        case HitKind::EffectEnable: {
            EffectInstance* inst = selectedInst();
            if (!inst) return;
            pushUndo(L"Toggle effect");
            inst->enabled = !inst->enabled;
            dirty_ = true;
            markDirty();
            return;
        }
        case HitKind::EffectDuplicate: duplicateSelected(); return;
        case HitKind::EffectDelete: removeSelected(); return;
        case HitKind::Reset: applyReset(h.a, h.b); return;
        case HitKind::ParamReset: resetSelectedParams(); return;
        case HitKind::ParamSlider:
            beginParamDrag(HitKind::ParamSlider, h.a, 0);
            dragParamTo(x, y);
            return;
        case HitKind::ParamValueEdit:
            beginValueEdit(h.a);
            return;
        case HitKind::ParamStepUp:
        case HitKind::ParamStepDown:
            stepParamValue(h.a, h.kind == HitKind::ParamStepUp ? 1 : -1);
            return;
        case HitKind::ParamCheck: {
            EffectInstance* inst = selectedInst();
            const EffectDefinition* def = selectedDef();
            if (!inst || !def || h.a < 0 || h.a >= int(def->params.size())) return;
            const ParamDef& pd = def->params[size_t(h.a)];
            if (pd.type != ParamType::Bool) return;
            pushUndo(L"Toggle parameter");
            ParamValue& pv = inst->params[pd.id];
            pv.b = !pv.b;
            dirty_ = true;
            markDirty();
            return;
        }
        case HitKind::ParamChoice: openChoicePopup(h.a, h.r, false); return;
        case HitKind::ParamColor: openColorPicker(h.a); return;
        case HitKind::ParamWheel:
            beginParamDrag(HitKind::ParamWheel, h.a, 0);
            dragParamTo(x, y);
            return;
        case HitKind::ParamCurvePoint: {
            const EffectDefinition* def = selectedDef();
            if (!def || h.a < 0 || h.a >= int(def->params.size())) return;
            ParamValue& pv = selectedInst()->params[def->params[size_t(h.a)].id];
            if (doubleClick) {
                if (pv.curve.size() > 2) {
                    pushUndo(L"Remove curve point");
                    pv.curve.erase(pv.curve.begin() + h.b);
                    dirty_ = true;
                    markDirty();
                }
                return;
            }
            beginParamDrag(HitKind::ParamCurvePoint, h.a, h.b);
            return;
        }
        case HitKind::ParamCurveChannel: {
            curveChannel_ = tmax(0, tmin(3, h.b));
            EffectInstance* inst = selectedInst();
            // Picking a colour channel switches the RGB curves on, otherwise
            // the selected preview would have no effect on the image.
            if (inst && h.b > 0 && inst->params.has("rgbEnabled") &&
                !inst->params["rgbEnabled"].b) {
                pushUndo(L"Enable RGB curves");
                inst->params["rgbEnabled"].b = true;
                dirty_ = true;
                markDirty();
            } else {
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return;
        }
        case HitKind::ParamCurve: {
            if (!doubleClick) return;
            const EffectDefinition* def = selectedDef();
            if (!def || h.a < 0 || h.a >= int(def->params.size())) return;
            const ParamDef& pd = def->params[size_t(h.a)];
            ParamValue& pv = selectedInst()->params[pd.id];
            if (pv.curve.size() >= 10) return;
            float tx = float(x - h.r.left) / float(tmax(1, int(h.r.right - h.r.left)));
            float ty = 1.0f - float(y - h.r.top) / float(tmax(1, int(h.r.bottom - h.r.top)));
            tx = clampf(tx, 0.0f, 1.0f);
            ty = clampf(ty, 0.0f, 1.0f);
            CurvePoint np(tx, ty);
            auto it = std::lower_bound(pv.curve.begin(), pv.curve.end(), np,
                                       [](const CurvePoint& a, const CurvePoint& b) {
                                           return a.x < b.x;
                                       });
            int idx = int(it - pv.curve.begin());
            pushUndo(L"Add curve point");
            pv.curve.insert(it, np);
            dirty_ = true;
            beginParamDrag(HitKind::ParamCurvePoint, h.a, idx);
            markDirty();
            return;
        }
        case HitKind::ParamGradientStop: {
            const EffectDefinition* def = selectedDef();
            if (!def || h.a < 0 || h.a >= int(def->params.size())) return;
            ParamValue& pv = selectedInst()->params[def->params[size_t(h.a)].id];
            if (doubleClick) {
                openGradientColor(h.a, h.b);
                return;
            }
            beginParamDrag(HitKind::ParamGradientStop, h.a, h.b);
            return;
        }
        case HitKind::ParamGradient: {
            const EffectDefinition* def = selectedDef();
            if (!def || h.a < 0 || h.a >= int(def->params.size())) return;
            ParamValue& pv = selectedInst()->params[def->params[size_t(h.a)].id];
            if (pv.gradient.empty()) return;
            float tx = float(x - h.r.left) / float(tmax(1, int(h.r.right - h.r.left)));
            int best = 0;
            float bd = 2.0f;
            for (int i = 0; i < int(pv.gradient.size()); ++i) {
                float d = std::fabs(pv.gradient[size_t(i)].position - tx);
                if (d < bd) { bd = d; best = i; }
            }
            beginParamDrag(HitKind::ParamGradientStop, h.a, best);
            dragParamTo(x, y);
            return;
        }
        case HitKind::ParamGradientAdd: {
            const EffectDefinition* def = selectedDef();
            if (!def || h.a < 0 || h.a >= int(def->params.size())) return;
            const ParamDef& pd = def->params[size_t(h.a)];
            ParamValue& pv = selectedInst()->params[pd.id];
            if (pv.gradient.size() >= 8) return;
            pushUndo(L"Add gradient stop");
            auto& g = pv.gradient;
            std::sort(g.begin(), g.end(), [](const GradientStop& a, const GradientStop& b) {
                return a.position < b.position;
            });
            float bestPos = 0.5f, bestGap = -1.0f;
            if (g.size() >= 2) {
                for (size_t i = 0; i + 1 < g.size(); ++i) {
                    float gap = g[i + 1].position - g[i].position;
                    if (gap > bestGap) { bestGap = gap; bestPos = (g[i].position + g[i + 1].position) * 0.5f; }
                }
            }
            Vec4 c = g.empty() ? Vec4{0, 0, 0, 1}
                               : (g.front().color + g.back().color) * 0.5f;
            g.push_back(GradientStop(bestPos, c));
            std::sort(g.begin(), g.end(), [](const GradientStop& a, const GradientStop& b) {
                return a.position < b.position;
            });
            dirty_ = true;
            markDirty();
            return;
        }
        case HitKind::ParamGradientRemove: {
            const EffectDefinition* def = selectedDef();
            if (!def || h.a < 0 || h.a >= int(def->params.size())) return;
            ParamValue& pv = selectedInst()->params[def->params[size_t(h.a)].id];
            if (pv.gradient.size() <= 2) return;
            pushUndo(L"Remove gradient stop");
            int idx = tmax(0, tmin(int(pv.gradient.size()) - 1, dragIndex_));
            if (idx < 0 || idx >= int(pv.gradient.size())) idx = int(pv.gradient.size()) - 1;
            pv.gradient.erase(pv.gradient.begin() + idx);
            dirty_ = true;
            markDirty();
            return;
        }
        case HitKind::ParamPoint:
            beginParamDrag(HitKind::ParamPoint, h.a, 0);
            dragParamTo(x, y);
            return;
        case HitKind::ParamSeedRandom: {
            const EffectDefinition* def = selectedDef();
            EffectInstance* inst = selectedInst();
            if (!def || !inst || h.a < 0 || h.a >= int(def->params.size())) return;
            pushUndo(L"Randomize seed");
            ParamValue& pv = inst->params[def->params[size_t(h.a)].id];
            pv.i = 1 + int(hashToFloat(uint32_t(GetTickCount())) * 99999.0f);
            dirty_ = true;
            markDirty();
            return;
        }
        case HitKind::MixSlider:
            beginParamDrag(HitKind::MixSlider, -2, 0);
            dragParamTo(x, y);
            return;
        case HitKind::BlendChoice: openChoicePopup(-1, h.r, true); return;
        case HitKind::MaskEnable:
        case HitKind::MaskLumaInvert:
        case HitKind::MaskRadialEnable:
        case HitKind::MaskRadialInvert:
        case HitKind::MaskLinearEnable:
        case HitKind::MaskLinearInvert: {
            EffectInstance* inst = selectedInst();
            if (!inst) return;
            pushUndo(L"Toggle mask");
            MaskSettings& m = inst->mask;
            if (h.kind == HitKind::MaskEnable) m.enabled = !m.enabled;
            else if (h.kind == HitKind::MaskLumaInvert) m.invert = !m.invert;
            else if (h.kind == HitKind::MaskRadialEnable) m.radialEnabled = !m.radialEnabled;
            else if (h.kind == HitKind::MaskRadialInvert) m.radialInvert = !m.radialInvert;
            else if (h.kind == HitKind::MaskLinearEnable) m.linearEnabled = !m.linearEnabled;
            else m.linearInvert = !m.linearInvert;
            dirty_ = true;
            markDirty();
            return;
        }
        case HitKind::MaskLumaLow:
        case HitKind::MaskLumaHigh:
        case HitKind::MaskLumaFeather:
        case HitKind::MaskRadialRadius:
        case HitKind::MaskRadialFeather:
        case HitKind::MaskLinearFeather:
            beginParamDrag(h.kind, -3, 0);
            dragParamTo(x, y);
            return;
        case HitKind::MaskRadialCenter:
        case HitKind::MaskLinearStart:
        case HitKind::MaskLinearEnd:
            beginParamDrag(h.kind, -4, 0);
            dragParamTo(x, y);
            return;
        case HitKind::PopupItem:
        default:
            return;
    }
}

void App::beginParamDrag(HitKind kind, int paramIndex, int pointIndex) {
    dragParam_ = paramIndex;
    dragIndex_ = pointIndex;
    dragMask_ = int(kind);
    dragStart_ = POINT{hotX_, hotY_};
    dragRect_ = RECT{0, 0, 0, 0};
    dragChanged_ = false;
    mouseDown_ = true;
    SetCapture(hwnd_);

    switch (kind) {
        case HitKind::GlobalMix:
            drag_ = Drag::Param;
            break;
        case HitKind::MixSlider:
            drag_ = Drag::Param;
            break;
        case HitKind::ParamWheel:
            drag_ = Drag::Wheel;
            break;
        case HitKind::ParamCurvePoint:
            drag_ = Drag::CurvePoint;
            break;
        case HitKind::ParamGradientStop:
            drag_ = Drag::GradientStop;
            break;
        case HitKind::ParamPoint:
            drag_ = Drag::PointPad;
            break;
        case HitKind::MaskRadialCenter:
        case HitKind::MaskLinearStart:
        case HitKind::MaskLinearEnd:
            drag_ = Drag::MaskPoint;
            break;
        default:
            drag_ = Drag::Param;
            break;
    }

    // Find the container rectangle for widgets whose handle is smaller than
    // their interaction area (curve points, gradient stops).
    HitKind container = HitKind::None;
    if (drag_ == Drag::CurvePoint) container = HitKind::ParamCurve;
    else if (drag_ == Drag::GradientStop) container = HitKind::ParamGradient;
    if (container != HitKind::None) {
        for (auto it = hits_.rbegin(); it != hits_.rend(); ++it) {
            if (it->kind == container && it->a == paramIndex) {
                dragRect_ = it->r;
                break;
            }
        }
    } else {
        Hit h = hitTest(hotX_, hotY_);
        if (h.kind == kind) dragRect_ = h.r;
    }

    // Colour wheel: decide from the press point whether the wheel itself or one
    // of the two half rings (brightness below, saturation above) was grabbed.
    if (drag_ == Drag::Wheel && dragRect_.right > dragRect_.left) {
        const float cx = (dragRect_.left + dragRect_.right) * 0.5f;
        const float cy = (dragRect_.top + dragRect_.bottom) * 0.5f;
        const float dx = float(hotX_) - cx;
        const float dy = float(hotY_) - cy;
        const float dist = std::sqrt(dx * dx + dy * dy);
        // Same wheel radius the paint code uses; everything outside it belongs
        // to one of the rings (the small gap included), so a press near the rim
        // never jumps the handle.
        const float wheelR = (dragRect_.right - dragRect_.left) * 0.5f - float(S(1)) -
                             float(S(11)) - float(S(4));
        wheelRing_ = dist > wheelR ? (dy < 0.0f ? 2 : 1) : 0;
    }

    // Snapshot once at the start of every edit gesture.
    pushUndo(L"Adjust parameter");
}

void App::dragParamTo(int x, int y) {
    if (drag_ == Drag::None) return;
    EffectInstance* inst = selectedInst();
    if (!inst) return;

    auto mark = [&]() {
        dragChanged_ = true;
        dirty_ = true;
        markDirty();
    };

    if (dragParam_ == -1) { // global mix
        chain_.globalMix = sliderT(dragRect_, x, sliderInset());
        mark();
        return;
    }
    if (dragParam_ == -2) { // effect mix
        inst->mix = sliderT(dragRect_, x, sliderInset());
        mark();
        return;
    }

    if (dragParam_ == -3) { // mask slider
        MaskSettings& m = inst->mask;
        HitKind k = HitKind(dragMask_);
        float t = sliderT(dragRect_, x, sliderInset());
        if (k == HitKind::MaskLumaLow) m.lumaLow = t;
        else if (k == HitKind::MaskLumaHigh) m.lumaHigh = t;
        else if (k == HitKind::MaskLumaFeather) m.lumaFeather = t * 0.5f;
        else if (k == HitKind::MaskRadialRadius) m.radialRadius = 0.01f + t * 1.49f;
        else if (k == HitKind::MaskRadialFeather) m.radialFeather = t;
        else if (k == HitKind::MaskLinearFeather) m.linearFeather = t;
        mark();
        return;
    }

    if (dragParam_ == -4) { // mask point pad
        MaskSettings& m = inst->mask;
        HitKind k = HitKind(dragMask_);
        float px = float(x - dragRect_.left) / float(tmax(1, int(dragRect_.right - dragRect_.left)));
        float py = float(y - dragRect_.top) / float(tmax(1, int(dragRect_.bottom - dragRect_.top)));
        px = clampf(px, 0.0f, 1.0f);
        py = clampf(py, 0.0f, 1.0f);
        if (k == HitKind::MaskRadialCenter) m.radialCenter = {px, py};
        else if (k == HitKind::MaskLinearStart) m.linearStart = {px, py};
        else if (k == HitKind::MaskLinearEnd) m.linearEnd = {px, py};
        mark();
        return;
    }

    const EffectDefinition* def = selectedDef();
    if (!def || dragParam_ < 0 || dragParam_ >= int(def->params.size())) return;
    const ParamDef& pd = def->params[size_t(dragParam_)];
    ParamValue& pv = inst->params[pd.id];

    switch (drag_) {
        case Drag::Param: {
            float v = sliderValue(dragRect_, x, pd.minValue, pd.maxValue, sliderInset());
            if (pd.type == ParamType::Int) {
                pv.i = int(std::lround(v));
            } else {
                float step = pd.step > 0.0f ? pd.step : 0.0f;
                if (step > 0.0f) v = std::round(v / step) * step;
                pv.f = clampf(v, pd.minValue, pd.maxValue);
            }
            mark();
            break;
        }
        case Drag::Wheel: {
            const float cx = (dragRect_.left + dragRect_.right) * 0.5f;
            const float cy = (dragRect_.top + dragRect_.bottom) * 0.5f;
            const float dx = float(x) - cx;
            const float dy = float(y) - cy;
            const float dist = std::sqrt(dx * dx + dy * dy);
            // Same radii the paint code uses, so handles land under the cursor.
            const float ringOuter = (dragRect_.right - dragRect_.left) * 0.5f - float(S(1));
            const float wheelR = tmax(1.0f, ringOuter - float(S(11)) - float(S(4)));
            const float gapAng = 0.10f;   // must match the painted ring break
            const Vec3 hslNow = rgbToHsl({pv.color.r, pv.color.g, pv.color.b});
            float hue = hslNow.r;
            float sat = clampf(hslNow.g, 0.0f, 1.0f);    // saturation ring
            float level = clampf(hslNow.b, 0.0f, 1.0f);  // brightness ring
            float ang = std::atan2(dy, dx);
            if (ang < 0.0f) ang += 2.0f * kPi;
            auto spanT = [&](bool bottom) {
                const float a0 = bottom ? gapAng : kPi + gapAng;
                const float a1 = bottom ? kPi - gapAng : 2.0f * kPi - gapAng;
                // Both rings run left (0) to right (1); the bottom one runs the
                // other way round the circle.
                return bottom ? clampf((a1 - ang) / (a1 - a0), 0.0f, 1.0f)
                              : clampf((ang - a0) / (a1 - a0), 0.0f, 1.0f);
            };

            if (wheelRing_ == 1) {
                // Brightness ring (bottom half): only the lightness changes, hue
                // and saturation of the current colour stay untouched.
                level = spanT(true);
            } else if (wheelRing_ == 2) {
                // Saturation ring (top half): only the saturation changes.
                sat = spanT(false);
                // At pure white or black HSL cannot represent a hue or saturation.
                if (inst->defId == "cf.lightflex" && pd.id == "color" && sat > 0.0f)
                    level = clampf(level, 0.08f, 0.92f);
            } else {
                // Wheel: new hue and saturation, brightness stays where it is.
                sat = clampf(dist / wheelR, 0.0f, 1.0f);
                hue = ang / (2.0f * kPi);
                // A tint that sits on black or white would swallow the new hue, so
                // the lightness is pulled into the visible range.
                level = clampf(level, 0.08f, 0.92f);
            }
            const Vec3 rgb = hslToRgb({hue, sat, level});
            pv.color = {clampf(rgb.r, 0.0f, 1.0f), clampf(rgb.g, 0.0f, 1.0f),
                        clampf(rgb.b, 0.0f, 1.0f), pv.color.a};
            mark();
            break;
        }
        case Drag::CurvePoint: {
            if (dragIndex_ < 0 || dragIndex_ >= int(pv.curve.size())) return;
            float tx = float(x - dragRect_.left) /
                       float(tmax(1, int(dragRect_.right - dragRect_.left)));
            float ty = 1.0f - float(y - dragRect_.top) /
                       float(tmax(1, int(dragRect_.bottom - dragRect_.top)));
            tx = clampf(tx, 0.0f, 1.0f);
            ty = clampf(ty, 0.0f, 1.0f);
            if (dragIndex_ == 0) tx = 0.0f;
            else if (dragIndex_ == int(pv.curve.size()) - 1) tx = 1.0f;
            else {
                float left = pv.curve[size_t(dragIndex_ - 1)].x + 0.002f;
                float right = pv.curve[size_t(dragIndex_ + 1)].x - 0.002f;
                tx = clampf(tx, left, tmax(left, right));
            }
            pv.curve[size_t(dragIndex_)] = CurvePoint(tx, ty);
            mark();
            break;
        }
        case Drag::GradientStop: {
            if (dragIndex_ < 0 || dragIndex_ >= int(pv.gradient.size())) return;
            float tx = float(x - dragRect_.left) /
                       float(tmax(1, int(dragRect_.right - dragRect_.left)));
            tx = clampf(tx, 0.0f, 1.0f);
            if (dragIndex_ > 0)
                tx = tmax(tx, pv.gradient[size_t(dragIndex_ - 1)].position + 0.002f);
            if (dragIndex_ + 1 < int(pv.gradient.size()))
                tx = tmin(tx, pv.gradient[size_t(dragIndex_ + 1)].position - 0.002f);
            pv.gradient[size_t(dragIndex_)].position = tx;
            mark();
            break;
        }
        case Drag::PointPad: {
            float px = float(x - dragRect_.left) /
                       float(tmax(1, int(dragRect_.right - dragRect_.left)));
            float py = float(y - dragRect_.top) /
                       float(tmax(1, int(dragRect_.bottom - dragRect_.top)));
            pv.point = {clampf(px, 0.0f, 1.0f), clampf(py, 0.0f, 1.0f)};
            mark();
            break;
        }
        default:
            break;
    }
}

void App::endDrag() {
    if (drag_ != Drag::None && dragChanged_) {
        dirty_ = true;
        updateTitle();
        markDirty();
    }
    drag_ = Drag::None;
    dragParam_ = -1;
    dragIndex_ = -1;
    dragMask_ = 0;
    dragChanged_ = false;
    mouseDown_ = false;
    if (GetCapture() == hwnd_) ReleaseCapture();
}

void App::mouseMove(int x, int y, bool down) {
    hotX_ = x;
    hotY_ = y;
    if (down && drag_ == Drag::Compare) {
        RECT r=previewImageRect(); comparePosition_=compareHorizontal_ ? clampf(float(y-r.top)/tmax(1,int(r.bottom-r.top)),0.0f,1.0f) : clampf(float(x-r.left)/tmax(1,int(r.right-r.left)),0.0f,1.0f);
        InvalidateRect(hwnd_,nullptr,FALSE); return;
    }
    if (down && drag_ == Drag::Pan) {
        previewPanX_+=x-dragStart_.x; previewPanY_+=y-dragStart_.y; dragStart_=POINT{x,y}; InvalidateRect(hwnd_,nullptr,FALSE); return;
    }
    if (down && drag_ == Drag::ChainCard) {
        if (!chainDragMoved_ &&
            (std::abs(x - dragStart_.x) > S(5) || std::abs(y - dragStart_.y) > S(5)))
            chainDragMoved_ = true;
        int to = chainCardInsertAt(x);
        if (dragChainTo_ != to) dragChainTo_ = to;
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (down && drag_ != Drag::None) {
        dragParamTo(x, y);
        return;
    }
    if (!down) InvalidateRect(hwnd_, nullptr, FALSE);
}

void App::mouseUp(int x, int y) {
    if (drag_ == Drag::ChainCard) {
        const int from = dragChainFrom_;
        int to = chainCardInsertAt(x);
        if (to > from) --to;
        if (chainDragMoved_ && from >= 0 && to >= 0 && to != from &&
            from < int(chain_.effects.size())) {
            pushUndo(L"Reorder effect");
            EffectInstance moved = chain_.effects[size_t(from)];
            chain_.effects.erase(chain_.effects.begin() + from);
            to = tmax(0, tmin(int(chain_.effects.size()), to));
            chain_.effects.insert(chain_.effects.begin() + to, std::move(moved));
            sel_ = to;
            dirty_ = true;
            markDirty();
            setStatus(L"Effect order changed");
        }
        drag_ = Drag::None;
        dragChainFrom_ = -1;
        dragChainTo_ = -1;
        chainDragMoved_ = false;
        chainShift_.clear();
        mouseDown_ = false;
        if (GetCapture() == hwnd_) ReleaseCapture();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    (void)x;
    (void)y;
    endDrag();
}

void App::mouseLeave() {
    hotX_ = -1;
    hotY_ = -1;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void App::mouseWheel(int x, int y, int delta) {
    Layout L = layout();
    if(popupKind_==3) { int maxScroll=tmax(0,int(popupItems_.size())-12); popupScroll_=tmax(0,tmin(maxScroll,popupScroll_+(delta<0?1:-1))); InvalidateRect(hwnd_,nullptr,FALSE); return; }
    // Trackpads and high-resolution wheels send small deltas; scale by the
    // number of notches so every device scrolls by the same amount.
    const float notches = float(delta) / 120.0f;
    const float dir = notches > 0.0f ? -1.0f : 1.0f;
    const float amount = tmax(0.2f, std::fabs(notches));
    // Scrolling is immediate: the visible offset moves with the wheel, there is
    // no easing in between.
    RECT dirty{};
    if (inRect(L.left, x, y)) {
        libScroll_ = libScrollTarget_ = clampf(libScroll_ + dir * float(S(104)) * amount, 0.0f,
                                               libScrollMax());
        dirty = RECT{L.libraryList.left, L.libraryList.top, L.left.right, L.libraryList.bottom};
    } else if (inRect(L.chain, x, y)) {
        chainScroll_ = chainScrollTarget_ = clampf(chainScroll_ + dir * float(S(128)) * amount,
                                                   0.0f, chainScrollMax());
        dirty = L.chain;
    } else if (inRect(L.right, x, y)) {
        paramScroll_ = paramScrollTarget_ = clampf(paramScroll_ + dir * float(S(104)) * amount,
                                                   0.0f, paramScrollMax());
        dirty = L.right;
    } else if (inRect(L.center,x,y)) {
        previewZoom_=clampf(previewZoom_*std::pow(1.2f,notches),1.0f,8.0f);
        if(previewZoom_<=1.0f) previewPanX_=previewPanY_=0;
        dirty=L.center;
    } else {
        return;
    }
    InvalidateRect(hwnd_, &dirty, FALSE);
}

void App::keyDown(int vk, bool ctrl, bool shift) {
    if(vk==VK_ESCAPE && pickParam_>=0) { pickParam_=-1; InvalidateRect(hwnd_,nullptr,FALSE); return; }
    // While a number field is open, keys belong to that field.
    if (editParam_ >= 0) {
        if (vk == VK_RETURN) {
            commitValueEdit();
            return;
        }
        if (vk == VK_ESCAPE) {
            cancelValueEdit();
            return;
        }
        if (vk == VK_UP || vk == VK_DOWN) {
            stepParamValue(editParam_, vk == VK_UP ? 1 : -1);
            const EffectDefinition* def = selectedDef();
            EffectInstance* inst = selectedInst();
            if (def && inst && editParam_ < int(def->params.size())) {
                const ParamDef& pd = def->params[size_t(editParam_)];
                editBuf_ = formatValue(pd, inst->params[pd.id]);
                editReplace_ = true;
            }
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        return;
    }
    if (ctrl) {
        if (vk == 'Z') {
            if (shift) redo(); else undo();
            return;
        }
        if (vk == 'Y') { redo(); return; }
        if (vk == 'O') { openImageDialog(); return; }
        if (vk == 'S') { saveImageDialog(); return; }
    }
    if (vk == VK_ESCAPE) {
        if (popupKind_ != 0) {
            popupKind_ = 0;
            popupItems_.clear();
        }
        searchFocus_ = false;
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (vk == VK_DELETE && !searchFocus_) {
        removeSelected();
        return;
    }
    if (vk == VK_SPACE && !searchFocus_) {
        spaceBypass_ = true;
        RECT cr = layout().center;
        InvalidateRect(hwnd_, &cr, FALSE);
        return;
    }
    if (vk == VK_RETURN && searchFocus_) {
        if (libSel_ >= 0 && libSel_ < int(registry_.all().size()))
            addEffect(registry_.all()[size_t(libSel_)].id);
        return;
    }
}

void App::keyUp(int vk) {
    if (vk == VK_SPACE) {
        spaceBypass_ = false;
        RECT cr = layout().center;
        InvalidateRect(hwnd_, &cr, FALSE);
    }
}

void App::charInput(wchar_t ch) {
    if (editParam_ >= 0) {
        if (ch == 8) {
            if (!editBuf_.empty()) editBuf_.pop_back();
            editReplace_ = false;
        } else if (ch == 13 || ch == 10) {
            commitValueEdit();
        } else if (ch == 27) {
            cancelValueEdit();
        } else if ((ch >= L'0' && ch <= L'9') || ch == L'.' || ch == L',' ||
                   ch == L'-' || ch == L'+') {
            if (editReplace_) {
                editBuf_.clear();
                editReplace_ = false;
            }
            if (editBuf_.size() < 16) editBuf_.push_back(ch);
        } else {
            return;
        }
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (!searchFocus_) return;
    if (ch == 8) {
        if (!search_.empty()) search_.pop_back();
    } else if (ch == 27) {
        searchFocus_ = false;
    } else if (ch >= 32 && ch < 127) {
        if (search_.size() < 48) search_.push_back(ch);
    } else {
        return;
    }
    libScroll_ = 0.0f;
    libScrollTarget_ = 0.0f;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void App::openChoicePopup(int paramIndex, RECT anchor, bool blend) {
    popupItems_.clear();
    popupScroll_ = 0;
    popupAnchor_ = anchor;
    if (blend) {
        popupKind_ = 2;
        popupParam_ = -1;
        for (const auto& n : blendModeNames()) popupItems_.push_back(widen(n));
    } else {
        const EffectDefinition* def = selectedDef();
        if (!def || paramIndex < 0 || paramIndex >= int(def->params.size())) return;
        const ParamDef& pd = def->params[size_t(paramIndex)];
        if (pd.type != ParamType::Choice) return;
        popupKind_ = 1;
        popupParam_ = paramIndex;
        for (const auto& c : pd.choices) popupItems_.push_back(widen(c));
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void App::openColorPicker(int paramIndex) {
    const EffectDefinition* def = selectedDef();
    EffectInstance* inst = selectedInst();
    if (!def || !inst || paramIndex < 0 || paramIndex >= int(def->params.size())) return;
    const ParamDef& pd = def->params[size_t(paramIndex)];
    ParamValue& pv = inst->params[pd.id];
    static COLORREF custom[16] = {0};
    CHOOSECOLORW cc{};
    cc.lStructSize = sizeof(cc);
    cc.hwndOwner = hwnd_;
    cc.lpCustColors = custom;
    cc.rgbResult = RGB(Image::toU8(pv.color.r), Image::toU8(pv.color.g),
                       Image::toU8(pv.color.b));
    cc.Flags = CC_FULLOPEN | CC_RGBINIT;
    if (!ChooseColorW(&cc)) return;
    pushUndo(L"Change color");
    pv.color = {GetRValue(cc.rgbResult) / 255.0f, GetGValue(cc.rgbResult) / 255.0f,
                GetBValue(cc.rgbResult) / 255.0f, pv.color.a};
    dirty_ = true;
    markDirty();
}

void App::openGradientColor(int paramIndex, int stopIndex) {
    const EffectDefinition* def = selectedDef();
    EffectInstance* inst = selectedInst();
    if (!def || !inst || paramIndex < 0 || paramIndex >= int(def->params.size())) return;
    const ParamDef& pd = def->params[size_t(paramIndex)];
    ParamValue& pv = inst->params[pd.id];
    if (stopIndex < 0 || stopIndex >= int(pv.gradient.size())) return;
    Vec4& c = pv.gradient[size_t(stopIndex)].color;
    static COLORREF custom[16] = {0};
    CHOOSECOLORW cc{};
    cc.lStructSize = sizeof(cc);
    cc.hwndOwner = hwnd_;
    cc.lpCustColors = custom;
    cc.rgbResult = RGB(Image::toU8(c.r), Image::toU8(c.g), Image::toU8(c.b));
    cc.Flags = CC_FULLOPEN | CC_RGBINIT;
    if (!ChooseColorW(&cc)) return;
    pushUndo(L"Change gradient color");
    c = {GetRValue(cc.rgbResult) / 255.0f, GetGValue(cc.rgbResult) / 255.0f,
         GetBValue(cc.rgbResult) / 255.0f, c.a};
    dragIndex_ = stopIndex;
    dirty_ = true;
    markDirty();
}

} // namespace cf
