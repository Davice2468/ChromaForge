// ChromaForge - standalone editor application
#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "../core/Image.h"
#include "../effects/Effects.h"
#include "../engine/Registry.h"
#include "../engine/RenderEngine.h"
#include "../engine/Serialization.h"

#include <atomic>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <string>
#include <set>
#include <thread>
#include <type_traits>
#include <vector>

namespace cf {

// Posted by the preview worker thread once a frame is ready.
constexpr UINT kPreviewReadyMessage = WM_APP + 41;

// Targets for the per-control reset buttons.
enum ResetTarget {
    ResetParam = 0,
    ResetMix,
    ResetBlend,
    ResetMaskLumaLow,
    ResetMaskLumaHigh,
    ResetMaskLumaFeather,
    ResetMaskLumaInvert,
    ResetMaskRadialCenter,
    ResetMaskRadialRadius,
    ResetMaskRadialFeather,
    ResetMaskRadialInvert,
    ResetMaskLinearStart,
    ResetMaskLinearEnd,
    ResetMaskLinearFeather,
    ResetMaskLinearInvert
};

// RECT members are LONG (32-bit) while most UI math uses int. These helpers
// accept mixed arithmetic types so call sites stay readable.
template <class A, class B>
inline auto tmax(A a, B b) -> std::common_type_t<A, B> {
    using T = std::common_type_t<A, B>;
    return T(a) > T(b) ? T(a) : T(b);
}

template <class A, class B>
inline auto tmin(A a, B b) -> std::common_type_t<A, B> {
    using T = std::common_type_t<A, B>;
    return T(a) < T(b) ? T(a) : T(b);
}

enum class HitKind {
    None,
    ButtonOpen,
    ButtonSave,
    ButtonApply,
    ButtonRevert,
    ButtonLoadPreset,
    ButtonSavePreset,
    ToggleBypass,
    ToggleCompare,
    CompareOrientation, CompareDivider, PreviewPan, PreviewPick, ParamPick, ParamGroup, LibraryFavorite, FavoritesFilter, ScopesToggle, LutPreset, LutLoad, LutSave, LutFolder, LutUserFolder,
    GlobalMix,
    LibraryItem,
    LibraryCategory,
    SearchBox,
    ChainCard,
    ChainEnable,
    ChainRemove,
    ChainMoveLeft,
    ChainMoveRight,
    Reset,
    ParamSlider,
    // Editable number field of a slider plus its step arrows.
    ParamValueEdit,
    ParamStepUp,
    ParamStepDown,
    ParamCheck,
    ParamChoice,
    ParamColor,
    ParamWheel,
    ParamCurve,
    ParamCurvePoint,
    ParamCurveChannel,
    ParamGradient,
    ParamGradientStop,
    ParamGradientAdd,
    ParamGradientRemove,
    ParamPoint,
    ParamSeedRandom,
    ParamReset,
    EffectEnable,
    EffectDuplicate,
    EffectDelete,
    MixSlider,
    BlendChoice,
    MaskEnable,
    MaskLumaLow,
    MaskLumaHigh,
    MaskLumaFeather,
    MaskLumaInvert,
    MaskRadialEnable,
    MaskRadialCenter,
    MaskRadialRadius,
    MaskRadialFeather,
    MaskRadialInvert,
    MaskLinearEnable,
    MaskLinearStart,
    MaskLinearEnd,
    MaskLinearFeather,
    MaskLinearInvert,
    PopupItem
};

struct Hit {
    RECT r{};
    HitKind kind = HitKind::None;
    int a = 0;   // param index / library index / choice index
    int b = 0;
};

struct Snapshot {
    Chain chain;
    Image image;
    bool hasImage = false;
};

class App {
public:
    App();
    ~App();

    bool init(HWND hwnd);
    void shutdown();

    void paint(HDC dc, int width, int height);
    void resize(int w, int h);
    void setDpi(int dpi);

    void mouseDown(int x, int y, bool doubleClick);
    void mouseMove(int x, int y, bool down);
    void mouseUp(int x, int y);
    void mouseLeave();
    void mouseWheel(int x, int y, int delta);
    void keyDown(int vk, bool ctrl, bool shift);
    void keyUp(int vk);
    void charInput(wchar_t ch);

    void timer();
    void openImageDialog();
    void chooseLutPreset(RECT anchor);
    void loadCubeDialog();
    void saveCubeDialog();
    void openLutFolder(bool shared);
    void setCubePath(const std::wstring& path);
    std::wstring sharedLutFolder() const;
    std::wstring userLutFolder() const;
    void saveImageDialog();
    void loadPresetDialog();
    void savePresetDialog();
    void openDroppedFile(const std::wstring& path);
    bool confirmClose();

    void setStatus(const std::wstring& text);
    HWND hwnd() const { return hwnd_; }

    // --- embedded (After Effects) mode ---------------------------------
    enum class EditorResult { None, Applied, Cancelled };

    void setEmbedded(bool on) { embedded_ = on; }
    bool embedded() const { return embedded_; }
    void setEmbeddedSource(const Image& img, int bpc);
    void setEmbeddedChain(const Chain& chain);
    const Chain& chain() const { return chain_; }
    void setFrameProvider(std::function<Image()> provider) { frameProvider_ = std::move(provider); }
    void setDepthLabel(std::wstring label);
    EditorResult editorResult() const { return editorResult_; }
    void requestApply();
    void requestCancel();
    void reloadFrame();

    // --- preview worker -------------------------------------------------
    // Called from the window procedure when kPreviewReadyMessage arrives.
    void onPreviewReady();

    // --- automation hooks (used by the --shot self-test mode) ---
    Hit hitAt(int x, int y) const { return hitTest(x, y); }
    int curveChannelProbe() const { return curveChannel_; }
    void addEffectById(const std::string& defId) { addEffect(defId); }
    void selectEffectByIndex(int index) { selectEffect(index); }
    void buildDemoChain();
    void renderNow();
    bool snapshotUi(const std::wstring& path);
    void setStatusText(const std::wstring& text) { setStatus(text); }
    void exportImageFile(const std::wstring& path, bool png16) { saveResultTo(path, png16); }
    bool savePresetFile(const std::wstring& path);
    bool loadPresetFile(const std::wstring& path);

    // Double-click bookkeeping is performed by the window procedure.
    ULONGLONG lastClickTime() const { return lastClickTime_; }
    POINT lastClickPos() const { return lastClickPos_; }
    void noteClick(ULONGLONG t, POINT p) { lastClickTime_ = t; lastClickPos_ = p; }

private:
    // ---- layout helpers ----
    int S(int v) const { return MulDiv(v, dpi_, 96); }
    struct Layout {
        RECT top{}, toolbar{}, left{}, right{}, center{}, chain{}, status{};
        RECT libraryList{}, search{}, libCats{};
    };
    Layout layout() const;
    void updateImageRects();
    void renderPreview();
    void ensureSourceProxy(bool force = false);
    RenderContext previewContext(int w, int h) const;
    void markDirty(bool layoutChanged = false);
    RECT previewImageRect() const;

    // ---- chain cards ----
    void cardMetrics(int& cardW, int& cardH, int& gap, int& startY) const;
    int chainContentWidth() const;
    // Left edge of the first card: the row is centred while it fits and only
    // scrolls once it overflows.
    int chainStartX() const;
    RECT chainCardRect(int index) const;
    int chainCardInsertAt(int x) const;

    // ---- model helpers ----
    const EffectDefinition* selectedDef() const;
    EffectInstance* selectedInst();
    const EffectInstance* selectedInst() const;
    const EffectDefinition* defFor(const EffectInstance& inst) const;
    void selectEffect(int index);
    void addEffect(const std::string& defId);
    void duplicateSelected();
    void removeSelected();
    void applyReset(int target, int paramIndex);

    // ---- numeric entry (value fields of the parameter sliders) ----
    void beginValueEdit(int paramIndex);
    void commitValueEdit();
    void cancelValueEdit();
    void stepParamValue(int paramIndex, int direction);
    float valueStep(const ParamDef& pd) const;

    // ---- command handlers ----
    void applyToSource();
    void revertImage();
    void resetSelectedParams();
    void saveResultTo(const std::wstring& path, bool png16);
    bool renderFullResolution(Image& out, RenderStats* stats);
    void updateTitle();

    // ---- undo ----
    void pushUndo(const std::wstring& label, bool withImage = false);
    void undo();
    void redo();

    // ---- drawing helpers (AppPaint.cpp) ----
    void paintTop(HDC dc, const Layout& L);
    void paintToolbar(HDC dc, const Layout& L);
    void paintLibrary(HDC dc, const Layout& L);
    void paintPreview(HDC dc, const Layout& L);
    void paintParams(HDC dc, const Layout& L);
    void paintChain(HDC dc, const Layout& L);
    void paintStatus(HDC dc, const Layout& L);
    void paintPopup(HDC dc, int width, int height);
    void drawText(HDC dc, const std::wstring& text, RECT r, COLORREF color, HFONT font,
                  UINT flags = DT_LEFT | DT_SINGLELINE | DT_VCENTER, bool translate = true) const;
    void fillRound(HDC dc, RECT r, int radius, COLORREF fill, COLORREF border) const;
    void drawCheck(HDC dc, RECT r, bool on, bool hover);
    void drawButton(HDC dc, RECT r, const std::wstring& label, bool primary, bool hover,
                    bool active = false, bool enabled = true);
    void drawSlider(HDC dc, RECT r, float t, COLORREF fill, bool hover, bool disabled = false);
    void drawParamWidget(HDC dc, const EffectDefinition& def, const ParamDef& pd,
                         EffectInstance* inst, ParamValue& pv, int x, int y, int w,
                         int paramIndex, int& outHeight);
    void drawResetGlyph(HDC dc, RECT r, bool hover) const;
    void resetButton(HDC dc, RECT r, int target, int paramIndex = 0);
    void drawEffectIcon(HDC dc, RECT r, const std::string& defId, COLORREF tint) const;
    // Whole effect tile: header band, icon screen with a soft glow and a footer
    // band carrying the effect name (library and effect chain use the same tile).
    void drawEffectTile(HDC dc, RECT tile, const EffectInstance* inst, const std::string& defId,
                        const std::wstring& name, bool selected, bool hover) const;

    // Height of the two dark bands (top: chain buttons, bottom: effect name).
    int tileBandH() const { return S(32); }
    int tileNameBandH() const { return S(27); }
    // Procedurally drawn tile picture for the effect at its current parameters,
    // kept as a DIB and cached per parameter state, so a slider move only
    // rebuilds the one tile being edited.
    HBITMAP effectThumb(const EffectInstance* inst, const std::string& defId, int w, int h) const;
    // Selects a rounded clip in device coordinates (the paint buffer is shifted
    // by the viewport origin, plain SelectClipRgn would ignore that).
    void clipRoundRect(HDC dc, RECT r, int radius) const;
    // Tile size shared by the library grid and the effect chain cards.
    void tileMetrics(int& tileW, int& tileH) const;
    // Small power symbol for the chain card's enable switch.
    void drawPowerGlyph(HDC dc, RECT r, bool on) const;
    void paintLibraryCategories(HDC dc, const Layout& L);
    // Slider track inset so the knob never leaves the visible area.
    int sliderInset() const { return S(12); }

    std::wstring formatValue(const ParamDef& pd, const ParamValue& pv) const;

    // ---- preview buffers ----
    void rebuildSourceProxy();
    void buildDisplayBuffer(const Image& img, std::vector<uint32_t>& out) const;
    void drawImageAlpha(HDC dc, const std::vector<uint32_t>& bgra, int w, int h, RECT dst,
                        bool sourceLayer);
    struct BmpCache {
        HBITMAP bmp = nullptr;
        HDC dc = nullptr;
        void* bits = nullptr;
        int w = 0;
        int h = 0;
        uint32_t version = 0;
    };
    void ensureBmp(BmpCache& cache, HDC ref, int w, int h);

    // ---- preview worker ----
    void startPreviewWorker();
    void stopPreviewWorker();
    void previewWorkerLoop();
    void submitPreview();

    // ---- hit handling (AppInput.cpp) ----
    Hit hitTest(int x, int y) const;
    void beginParamDrag(HitKind kind, int paramIndex, int pointIndex);
    void dragParamTo(int x, int y);
    void endDrag();
    void openChoicePopup(int paramIndex, RECT anchor, bool blend);
    void openColorPicker(int paramIndex);
    void openGradientColor(int paramIndex, int stopIndex);

    // ---- state ----
    HWND hwnd_ = nullptr;
    int width_ = 0, height_ = 0, dpi_ = 96;
    int hotX_ = -1, hotY_ = -1;
    bool mouseDown_ = false;

    EffectRegistry registry_;
    RenderEngine engine_{registry_};
    Chain chain_;
    Image source_;        // full-resolution, straight alpha, float
    Image original_;      // for Revert
    std::wstring imagePath_;
    bool hasImage_ = false;
    bool source16_ = false;

    Image result_;                    // proxy result, straight alpha
    std::vector<uint32_t> resultBGRA_;
    Image sourceProxy_;
    std::vector<uint32_t> sourceBGRA_;
    int proxyW_ = 0, proxyH_ = 0;
    bool previewDirty_ = true;
    bool previewRendered_ = false;
    ULONGLONG lastChange_ = 0;
    RenderStats lastStats_;
    bool renderFailed_ = false;
    uint32_t resultVersion_ = 1;
    uint32_t sourceVersion_ = 1;
    BmpCache resultBmp_;
    BmpCache sourceBmp_;

    // embedded editor state
    bool embedded_ = false;
    int bpc_ = 8;
    EditorResult editorResult_ = EditorResult::None;
    std::function<Image()> frameProvider_;
    std::wstring depthLabel_;

    std::wstring tr(const std::wstring& text) const;
    bool compare_ = false;
    bool compareHorizontal_ = false;
    float comparePosition_ = 0.5f;
    float previewZoom_ = 1.0f;
    int previewPanX_ = 0, previewPanY_ = 0;
    int pickParam_ = -1;
    bool showScopes_ = false;
    bool favoritesOnly_ = false;
    std::set<std::string> favorites_;
    bool remapOpen_[4] = {true, false, false, false};
    int remapActive_ = 0;
    bool spaceBypass_ = false;

    int sel_ = -1;
    int libSel_ = 0;
    int libCat_ = 0;   // index into the category list (ALL group was removed)
    std::wstring search_;
    bool searchFocus_ = false;
    float libScroll_ = 0.0f, paramScroll_ = 0.0f, chainScroll_ = 0.0f;
    // Animated scroll targets - the wheel moves these, the timer eases towards
    // them, which gives every panel smooth (inertial) scrolling.
    float libScrollTarget_ = 0.0f, paramScrollTarget_ = 0.0f, chainScrollTarget_ = 0.0f;
    ULONGLONG lastScrollTick_ = 0;   // frame-time based easing of the scroll offsets
    void tickScrollAnimation();
    float libScrollMax() const;
    float paramScrollMax() const;
    float chainScrollMax() const;
    // 0 = master, 1 = red, 2 = green, 3 = blue (single curve preview).
    int curveChannel_ = 0;
    float libContentH_ = 0.0f, paramContentH_ = 0.0f, chainContentW_ = 0.0f;
    RECT paramView_{};

    std::wstring status_;
    ULONGLONG statusTime_ = 0;
    bool dirty_ = false;

    // fonts
    HFONT fTitle_ = nullptr;
    HFONT fHeading_ = nullptr;
    HFONT fBody_ = nullptr;
    HFONT fSmall_ = nullptr;
    HFONT fTiny_ = nullptr;
    HFONT fBold_ = nullptr;
    HFONT fTile_ = nullptr;
    mutable std::map<std::string, HBITMAP> thumbCache_;
    HBITMAP wheelBmp_ = nullptr;
    void* wheelBits_ = nullptr;       // the DIB's pixels, kept for ring refreshes
    int wheelBmpSize_ = 0;
    float wheelBmpHue_ = -1.0f;       // hue the saturation ring was drawn with

    // hits
    std::vector<Hit> hits_;
    std::vector<Hit> popupHits_;

    // interaction
    enum class Drag { None, Param, CurvePoint, GradientStop, GradientPos, PointPad, Wheel,
                      MaskPoint, ChainCard, Compare, Pan };
    Drag drag_ = Drag::None;
    int dragParam_ = -1;
    int dragIndex_ = -1;
    int dragMask_ = 0;
    POINT dragStart_{};
    RECT dragRect_{};
    // Which part of the colour wheel a drag started on: 0 wheel, 1 brightness
    // ring (bottom half), 2 saturation ring (top half).
    int wheelRing_ = 0;
    bool dragChanged_ = false;
    int dragChainFrom_ = -1;
    int dragChainTo_ = -1;
    bool chainDragMoved_ = false;
    int chainGrabX_ = 0, chainGrabY_ = 0;
    std::vector<float> chainShift_;

    // numeric entry
    int editParam_ = -1;        // parameter index being typed into, -1 = none
    std::wstring editBuf_;      // text shown while typing
    bool editReplace_ = true;   // first keystroke replaces the old value

    // popup
    int popupScroll_ = 0;
    std::vector<std::wstring> lutPresetPaths_;
    int popupKind_ = 0; // 0 none, 1 choice param, 2 blend
    int popupParam_ = -1;
    std::vector<std::wstring> popupItems_;
    RECT popupAnchor_{};
    int popupHot_ = -1;

    // undo
    std::vector<Snapshot> undo_;
    std::vector<Snapshot> redo_;
    const wchar_t* pendingUndo_ = nullptr;

    // double click detection
    ULONGLONG lastClickTime_ = 0;
    POINT lastClickPos_{};

    // preview worker state
    struct PreviewJob {
        Chain chain;
        Image source;
        RenderContext ctx;
        uint64_t serial = 0;
    };
    std::thread previewThread_;
    std::mutex previewMutex_;
    std::condition_variable previewCv_;
    bool previewQuit_ = false;
    bool previewHasJob_ = false;
    PreviewJob previewJob_;
    Image previewOut_;
    RenderStats previewStats_;
    bool previewOk_ = true;
    bool previewHasResult_ = false;
    uint64_t previewSerial_ = 0;
    uint64_t previewDoneSerial_ = 0;
    std::atomic<bool> previewInFlight_{false};
};

} // namespace cf
