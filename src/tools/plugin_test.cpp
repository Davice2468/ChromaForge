// ChromaForge - After Effects plug-in ABI test
//
// Drives the real EffectMain() entry point with a simulated host: fake PICA
// suites, fake handles and fake worlds. This verifies parameter setup, the
// arbitrary-data persistence callbacks, and the 8/16/32 bpc render paths.

#include "../plugin/ChromaForgePlugin.cpp"
#include "../effects/Effects.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

namespace cf {
namespace host {
// Editor UI stub: the ABI test never opens a window.
bool runEditor(const EditorRequest&, const Chain&, Chain&, std::wstring&) { return false; }
} // namespace host
} // namespace cf

namespace {

int g_failures = 0;

void check(bool condition, const char* what) {
    std::printf("  %-62s %s\n", what, condition ? "PASS" : "FAIL");
    if (!condition) ++g_failures;
}

// --- fake host handles ------------------------------------------------------

struct FakeHandle {
    std::vector<uint8_t> bytes;
};

PF_Handle fakeNewHandle(A_u_longlong size) {
    auto* handle = new FakeHandle();
    handle->bytes.resize(size_t(size));
    return reinterpret_cast<PF_Handle>(handle);
}

void* fakeLockHandle(PF_Handle handle) {
    if (!handle) return nullptr;
    return reinterpret_cast<FakeHandle*>(handle)->bytes.data();
}

void fakeUnlockHandle(PF_Handle) {}

void fakeDisposeHandle(PF_Handle handle) { delete reinterpret_cast<FakeHandle*>(handle); }

A_u_longlong fakeGetHandleSize(PF_Handle handle) {
    if (!handle) return 0;
    return A_u_longlong(reinterpret_cast<FakeHandle*>(handle)->bytes.size());
}

A_char* fakeStrcpy(A_char* dst, const A_char* src) { return std::strcpy(dst, src); }

int fakeSprintf(A_char* dst, const A_char* format, ...) {
    if (dst && format) dst[0] = '\0';
    return 0;
}

// --- fake PICA / world suite ------------------------------------------------

PF_PixelFormat g_worldFormat = PF_PixelFormat_ARGB128;
PF_Err fakeNewWorld(PF_ProgPtr, A_long, A_long, PF_Boolean, PF_PixelFormat, PF_EffectWorld*) {
    return PF_Err_NONE;
}
PF_Err fakeDisposeWorld(PF_ProgPtr, PF_EffectWorld*) { return PF_Err_NONE; }
PF_Err fakeGetPixelFormat(const PF_EffectWorld*, PF_PixelFormat* format) {
    if (!format) return PF_Err_BAD_CALLBACK_PARAM;
    *format = g_worldFormat;
    return PF_Err_NONE;
}

PF_WorldSuite2 g_worldSuite{fakeNewWorld, fakeDisposeWorld, fakeGetPixelFormat};

PF_EffectWorld g_previewWorld{};
int g_disposedEffect=0, g_disposedOptions=0, g_checkedIn=0;
bool g_forceRenderFailure=false;
A_Err fakeRegister(AEGP_GlobalRefcon, const A_char*, AEGP_PluginID* id) { *id=42; return A_Err_NONE; }
A_Err fakeGetEffect(AEGP_PluginID id, PF_ProgPtr ref, AEGP_EffectRefH* result) {
    if(id!=42 || ref!=reinterpret_cast<PF_ProgPtr>(1)) return 1;
    *result=reinterpret_cast<AEGP_EffectRefH>(1); return A_Err_NONE;
}
A_Err fakeDisposeEffect(AEGP_EffectRefH) { ++g_disposedEffect; return A_Err_NONE; }
A_Err fakeNewUpstream(AEGP_PluginID, AEGP_EffectRefH, AEGP_LayerRenderOptionsH* result) {
    *result=reinterpret_cast<AEGP_LayerRenderOptionsH>(2); return A_Err_NONE;
}
A_Err fakeDisposeOptions(AEGP_LayerRenderOptionsH) { ++g_disposedOptions; return A_Err_NONE; }
A_Err fakeRenderFrame(AEGP_LayerRenderOptionsH, AEGP_RenderSuiteCheckForCancel, AEGP_CancelRefcon, AEGP_FrameReceiptH* result) {
    if(g_forceRenderFailure) return 1;
    *result=reinterpret_cast<AEGP_FrameReceiptH>(3); return A_Err_NONE;
}
A_Err fakeGetReceiptWorld(AEGP_FrameReceiptH, AEGP_WorldH* result) { *result=reinterpret_cast<AEGP_WorldH>(4); return A_Err_NONE; }
A_Err fakeCheckinFrame(AEGP_FrameReceiptH) { ++g_checkedIn; return A_Err_NONE; }
A_Err fakeWorldType(AEGP_WorldH, AEGP_WorldType* type) { *type=AEGP_WorldType_32; return A_Err_NONE; }
A_Err fakeFillWorld(AEGP_WorldH, PF_EffectWorld* world) { *world=g_previewWorld; return A_Err_NONE; }
AEGP_UtilitySuite6 g_utility{};
AEGP_PFInterfaceSuite1 g_pfInterface{};
AEGP_EffectSuite4 g_effects{};
AEGP_LayerRenderOptionsSuite2 g_layerOptions{};
AEGP_RenderSuite5 g_render{};
AEGP_WorldSuite3 g_aegpWorld{};
void initFakeAegp() {
    g_utility.AEGP_RegisterWithAEGP=fakeRegister;
    g_pfInterface.AEGP_GetNewEffectForEffect=fakeGetEffect;
    g_effects.AEGP_DisposeEffect=fakeDisposeEffect;
    g_layerOptions.AEGP_NewFromUpstreamOfEffect=fakeNewUpstream;
    g_layerOptions.AEGP_Dispose=fakeDisposeOptions;
    g_render.AEGP_RenderAndCheckoutLayerFrame=fakeRenderFrame;
    g_render.AEGP_GetReceiptWorld=fakeGetReceiptWorld;
    g_render.AEGP_CheckinFrame=fakeCheckinFrame;
    g_aegpWorld.AEGP_GetType=fakeWorldType;
    g_aegpWorld.AEGP_FillOutPFEffectWorld=fakeFillWorld;
}

SPErr fakeAcquireSuite(const char* name, int32_t, const void** suite) {
    if (name && std::strcmp(name, kPFWorldSuite) == 0) {
        *suite = &g_worldSuite;
        return kSPNoError;
    }
    if(name && !std::strcmp(name,kAEGPUtilitySuite)) *suite=&g_utility;
    else if(name && !std::strcmp(name,kAEGPPFInterfaceSuite)) *suite=&g_pfInterface;
    else if(name && !std::strcmp(name,kAEGPEffectSuite)) *suite=&g_effects;
    else if(name && !std::strcmp(name,kAEGPLayerRenderOptionsSuite)) *suite=&g_layerOptions;
    else if(name && !std::strcmp(name,kAEGPRenderSuite)) *suite=&g_render;
    else if(name && !std::strcmp(name,kAEGPWorldSuite)) *suite=&g_aegpWorld;
    else { *suite = nullptr; return kSPUnimplementedError; }
    return kSPNoError;
}
SPErr fakeReleaseSuite(const char*, int32_t) { return kSPNoError; }

// --- fake parameter registration -------------------------------------------

std::vector<PF_ParamDef> g_paramDefs;

PF_Err fakeAddParam(PF_ProgPtr, A_long, PF_ParamDef* def) {
    if (!def) return PF_Err_BAD_CALLBACK_PARAM;
    g_paramDefs.push_back(*def);
    return PF_Err_NONE;
}

// --- helpers ----------------------------------------------------------------

PF_EffectWorld makeWorld(int width, int height, PixelFormat format, std::vector<uint8_t>& storage) {
    PF_EffectWorld world{};
    world.width = width;
    world.height = height;
    world.rowbytes = width * 4 * bytesPerChannel(format);
    storage.assign(size_t(world.rowbytes) * size_t(height), 0);
    world.data = reinterpret_cast<PF_Pixel*>(storage.data());
    return world;
}

Image makeTestFrame(int width, int height, bool hdrHighlight = false) {
    Image image(width, height, PixelFormat::F32);
    const float spotX = width * 0.68f;
    const float spotY = height * 0.35f;
    image.forEach([&](Vec4& c, int x, int y) {
        const float u = float(x) / float(width);
        const float v = float(y) / float(height);
        const float dx = float(x) - spotX;
        const float dy = float(y) - spotY;
        const float d = std::sqrt(dx * dx + dy * dy);
        const float spot = std::max(0.0f, 1.0f - d / (width * 0.16f));
        const bool transparent = (x < width / 8 && y < height / 8);
        c.r = u * 0.45f + spot * (hdrHighlight ? 6.0f : 2.0f);
        c.g = v * 0.35f + spot * (hdrHighlight ? 5.0f : 1.7f);
        c.b = (1.0f - u) * 0.30f + spot * (hdrHighlight ? 4.0f : 1.2f);
        c.a = transparent ? 0.0f : 1.0f;
        c.r *= c.a;
        c.g *= c.a;
        c.b *= c.a;
    });
    return image;
}

double meanAbsDiff(const Image& a, const Image& b) {
    if (a.width != b.width || a.height != b.height) return 1e9;
    double sum = 0.0;
    for (int y = 0; y < a.height; ++y)
        for (int x = 0; x < a.width; ++x) {
            const Vec4 p = a.get(x, y);
            const Vec4 q = b.get(x, y);
            sum += std::fabs(p.r - q.r) + std::fabs(p.g - q.g) + std::fabs(p.b - q.b);
        }
    return sum / double(a.width * a.height * 3);
}

bool hasNonFinite(const Image& image) {
    bool bad = false;
    for (int y = 0; y < image.height && !bad; ++y)
        for (int x = 0; x < image.width; ++x) {
            const Vec4 c = image.get(x, y);
            if (!std::isfinite(c.r) || !std::isfinite(c.g) || !std::isfinite(c.b) ||
                !std::isfinite(c.a)) {
                bad = true;
                break;
            }
        }
    return bad;
}

struct Host {
    PF_InData in{};
    PF_OutData out{};
    PF_UtilCallbacks utils{};
    SPBasicSuite pica{};
    PF_ParamDef param0{};
    PF_ParamDef param1{};
    PF_ParamDef param2{};
    PF_ParamDef* params[3] = {&param0, &param1, &param2};

    Host(int width, int height) {
        utils.host_new_handle = fakeNewHandle;
        utils.host_lock_handle = fakeLockHandle;
        utils.host_unlock_handle = fakeUnlockHandle;
        utils.host_dispose_handle = fakeDisposeHandle;
        utils.host_get_handle_size = fakeGetHandleSize;
        utils.ansi.strcpy = fakeStrcpy;
        utils.ansi.sprintf = fakeSprintf;

        pica.AcquireSuite = fakeAcquireSuite;
        pica.ReleaseSuite = fakeReleaseSuite;

        in.utils = &utils;
        in.pica_basicP = &pica;
        in.inter.add_param = fakeAddParam;
        in.effect_ref = reinterpret_cast<PF_ProgPtr>(0x1);
        in.width = width;
        in.height = height;
        in.time_scale = 24;
        in.time_step = 1;
        in.current_time = 0;
        in.quality = PF_Quality_HI;
        in.pixel_aspect_ratio.num = 1;
        in.pixel_aspect_ratio.den = 1;
        in.appl_id = 'FXTC';

        param2.param_type = PF_Param_ARBITRARY_DATA;
    }

    void setBlob(PF_Handle blob) { param2.u.arb_d.value = blob; }

    PF_Err send(PF_Cmd cmd, void* extra = nullptr) {
        return EffectMain(cmd, &in, &out, params, nullptr, extra);
    }

    PF_Err render(const Image& input, PixelFormat format, Image& result) {
        g_worldFormat = format == PixelFormat::U8
                            ? PF_PixelFormat_ARGB32
                            : (format == PixelFormat::U16 ? PF_PixelFormat_ARGB64
                                                          : PF_PixelFormat_ARGB128);
        std::vector<uint8_t> inStore;
        std::vector<uint8_t> outStore;
        PF_EffectWorld inWorld = makeWorld(input.width, input.height, format, inStore);
        PF_EffectWorld outWorld = makeWorld(input.width, input.height, format, outStore);
        if (!ae::imageToWorld(input, inWorld, format)) return PF_Err_INTERNAL_STRUCT_DAMAGED;
        param0.u.ld = inWorld;

        PF_LayerDef layer = outWorld;
        PF_Err err = EffectMain(PF_Cmd_RENDER, &in, &out, params, &layer, nullptr);
        if (err != PF_Err_NONE) return err;
        if (!ae::worldToImage(layer, format, result)) return PF_Err_INTERNAL_STRUCT_DAMAGED;
        return PF_Err_NONE;
    }
};

PF_Handle makeBlob(Host& host) {
    PF_Handle blob = nullptr;
    PF_ArbParamsExtra extra{};
    extra.which_function = PF_Arbitrary_NEW_FUNC;
    extra.u.new_func_params.arbPH = &blob;
    host.send(PF_Cmd_ARBITRARY_CALLBACK, &extra);
    return blob;
}

bool flattenBlob(Host& host, PF_Handle blob, std::vector<uint8_t>& out) {
    PF_ArbParamsExtra sizeExtra{};
    sizeExtra.which_function = PF_Arbitrary_FLAT_SIZE_FUNC;
    sizeExtra.u.flat_size_func_params.arbH = blob;
    A_u_long size = 0;
    sizeExtra.u.flat_size_func_params.flat_data_sizePLu = &size;
    if (host.send(PF_Cmd_ARBITRARY_CALLBACK, &sizeExtra) != PF_Err_NONE || size == 0) return false;

    out.assign(size, 0);
    PF_ArbParamsExtra flatExtra{};
    flatExtra.which_function = PF_Arbitrary_FLATTEN_FUNC;
    flatExtra.u.flatten_func_params.arbH = blob;
    flatExtra.u.flatten_func_params.buf_sizeLu = size;
    flatExtra.u.flatten_func_params.flat_dataPV = out.data();
    return host.send(PF_Cmd_ARBITRARY_CALLBACK, &flatExtra) == PF_Err_NONE;
}

PF_Handle unflattenBlob(Host& host, const std::vector<uint8_t>& bytes) {
    PF_Handle blob = nullptr;
    PF_ArbParamsExtra extra{};
    extra.which_function = PF_Arbitrary_UNFLATTEN_FUNC;
    extra.u.unflatten_func_params.buf_sizeLu = A_u_long(bytes.size());
    extra.u.unflatten_func_params.flat_dataPV = bytes.data();
    extra.u.unflatten_func_params.arbPH = &blob;
    host.send(PF_Cmd_ARBITRARY_CALLBACK, &extra);
    return blob;
}

void disposeBlob(Host& host, PF_Handle blob) {
    if (!blob) return;
    PF_ArbParamsExtra extra{};
    extra.which_function = PF_Arbitrary_DISPOSE_FUNC;
    extra.u.dispose_func_params.arbH = blob;
    host.send(PF_Cmd_ARBITRARY_CALLBACK, &extra);
}

} // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    std::printf("ChromaForge plug-in ABI test\n");
    std::printf("============================\n");

    initFakeAegp();
    Host host(96, 54);
    host.send(PF_Cmd_GLOBAL_SETUP);
    std::printf("global setup out flags: 0x%08x out flags2: 0x%08x\n",
                unsigned(host.out.out_flags), unsigned(host.out.out_flags2));

    std::printf("\n-- upstream frame request --\n");
    check(g_aegpRegistered && g_aegpId == 42, "AE host ID registers the render interface");
    std::vector<uint8_t> frameStorage;
    g_previewWorld = makeWorld(96, 54, PixelFormat::F32, frameStorage);
    Image frame = makeTestFrame(96, 54);
    ae::imageToWorld(frame, g_previewWorld, PixelFormat::F32);
    int previewDepth = 0;
    Image preview = fetchEditorFrame(&host.in, previewDepth);
    check(previewDepth == 32 && !preview.empty() && meanAbsDiff(frame, preview) < 1e-5,
          "upstream host frame returned with matching pixels");
    check(g_checkedIn==1 && g_disposedOptions==1 && g_disposedEffect==1,
          "frame receipt, options and effect reference released");
    g_forceRenderFailure=true;
    check(fetchEditorFrame(&host.in, previewDepth).empty(), "failed frame request does not return stale frame");
    check(g_checkedIn==1 && g_disposedOptions==2 && g_disposedEffect==2,
          "resources released on failed render");
    g_forceRenderFailure=false;

    std::printf("\n-- registration --\n");
    check(registry().all().size() == 25, "25 effects registered in the plug-in registry");
    check(registry().categories().size() == 4, "4 effect categories registered");

    std::printf("\n-- color pipeline and effects --\n");
    RenderEngine colorEngine(registry());
    RenderContext colorCtx;
    Chain exposurePair;
    exposurePair.effects.push_back(registry().makeInstance("cf.exposure"));
    exposurePair.effects.back().params["exposure"].f=2.0f;
    exposurePair.effects.push_back(registry().makeInstance("cf.exposure"));
    exposurePair.effects.back().params["exposure"].f=-2.0f;
    Image test8(1,1,PixelFormat::U8); test8.set(0,0,{0.6f,0.3f,0.1f,1.0f});
    const Vec4 before8=test8.get(0,0);
    check(colorEngine.render(test8,exposurePair,colorCtx) && std::fabs(test8.get(0,0).r-before8.r)<0.01f,
          "8-bit chain retains highlight information between effects");
    Vec3 dark=fx::contrastCurve({0.01f,0.02f,0.03f},0.8f,0.5f);
    check(dark.r>0 && dark.g>dark.r && dark.b>dark.g, "contrast preserves distinct dark values");
    Image punchImage(1,1,PixelFormat::F32); punchImage.set(0,0,{0.2f,0.2f,0.2f,1});
    Chain look; look.effects.push_back(registry().makeInstance("cf.cinematic_balance"));
    look.effects[0].params["punch"].f=0.8f; colorEngine.render(punchImage,look,colorCtx);
    check(punchImage.get(0,0).r<0.19f, "Punch works independently of look strength");
    Image coolShadow(1,1,PixelFormat::F32); coolShadow.set(0,0,{0.15f,0.15f,0.15f,0.6f});
    look.effects[0].params["punch"].f=0.0f; look.effects[0].params["strength"].f=1.0f;
    colorEngine.render(coolShadow,look,colorCtx);
    check(coolShadow.get(0,0).b > coolShadow.get(0,0).r + 0.05f &&
          std::fabs(coolShadow.get(0,0).a-0.6f)<0.001f,
          "Cinematic Balance visibly cools shadows and preserves alpha");
    Image warmHighlight(1,1,PixelFormat::F32); warmHighlight.set(0,0,{0.8f,0.8f,0.8f,1.0f});
    colorEngine.render(warmHighlight,look,colorCtx);
    check(warmHighlight.get(0,0).r > warmHighlight.get(0,0).b + 0.10f,
          "Cinematic Balance visibly warms highlights");
    look.effects[0].params["strength"].f=0.0f;
    Image fadeImage(1,1,PixelFormat::F32); fadeImage.set(0,0,{0.03f,0.03f,0.03f,1});
    look.effects[0].params["punch"].f=0; look.effects[0].params["fade"].f=0.8f;
    colorEngine.render(fadeImage,look,colorCtx);
    check(fadeImage.get(0,0).r>0.04f, "Fade lifts dark tones independently");
    Image bleached(1,1,PixelFormat::F32); bleached.set(0,0,{0.7f,0.3f,0.1f,1.0f});
    look.effects[0].params["fade"].f=0; look.effects[0].params["bleach"].f=0.8f;
    colorEngine.render(bleached,look,colorCtx);
    check(rgbToHsv(bleached.get(0,0).rgb()).g < rgbToHsv(Vec3{0.7f,0.3f,0.1f}).g,
          "Bleach reduces saturation independently");
    Image lit(1,1,PixelFormat::F32); lit.set(0,0,{0.05f,0.05f,0.05f,0.5f});
    Chain light; light.effects.push_back(registry().makeInstance("cf.lightflex"));
    light.effects[0].params["intensity"].f=0.5f; colorEngine.render(lit,light,colorCtx);
    check(lit.get(0,0).r>0.05f && std::fabs(lit.get(0,0).a-0.5f)<0.001f, "LightFlex adds light while preserving alpha");
    Image dimTint(1,1,PixelFormat::F32), strongTint(1,1,PixelFormat::F32);
    dimTint.set(0,0,{0.0f,0.0f,0.0f,1.0f}); strongTint.set(0,0,{0.0f,0.0f,0.0f,1.0f});
    Vec3 pale = hslToRgb({0.0f,0.1f,0.92f});
    light.effects[0].params["color"].color=Vec4(pale,1.0f);
    colorEngine.render(dimTint,light,colorCtx);
    Vec3 vivid = hslToRgb({0.0f,1.0f,0.92f});
    light.effects[0].params["color"].color=Vec4(vivid,1.0f);
    colorEngine.render(strongTint,light,colorCtx);
    check(dimTint.get(0,0).g > dimTint.get(0,0).r * 0.85f &&
          strongTint.get(0,0).g < strongTint.get(0,0).r * 0.05f &&
          strongTint.get(0,0).r > 0.1f,
          "LightFlex honors wheel saturation even at high brightness");
    Image uncolored(1,1,PixelFormat::F32); uncolored.set(0,0,{0.05f,0.05f,0.05f,1.0f});
    light.effects[0].params["color"].color={1,1,1,1};
    colorEngine.render(uncolored,light,colorCtx);
    check(std::fabs(uncolored.get(0,0).r-uncolored.get(0,0).g)<1e-6f &&
          std::fabs(uncolored.get(0,0).g-uncolored.get(0,0).b)<1e-6f,
          "LightFlex white remains neutral");
    Image diff(33,33,PixelFormat::F32); diff.clear(0.0f,0.0f,0.0f,1.0f); diff.set(16,16,{1,1,1,1});
    Chain diffusion; diffusion.effects.push_back(registry().makeInstance("cf.diffusion"));
    diffusion.effects[0].params["intensity"].f=1.0f;
    diffusion.effects[0].params["radius"].f=100.0f;
    colorEngine.render(diff,diffusion,colorCtx);
    check(diff.get(15,16).r>0.0f && diff.get(16,16).r>0.5f, "diffusion adds light around a bright core");
    Image strip(1,1,PixelFormat::F32); strip.set(0,0,{0.7f,0.3f,0.1f,1.0f});
    Chain film; film.effects.push_back(registry().makeInstance("cf.three_strip"));
    film.effects[0].params["amount"].f=-10.0f; colorEngine.render(strip,film,colorCtx);
    check(std::fabs(strip.get(0,0).r-0.7f)>0.01f, "3-Strip visibly changes saturated color");
    Image stripMuted(1,1,PixelFormat::F32); stripMuted.set(0,0,{0.6f,0.5f,0.4f,1.0f});
    colorEngine.render(stripMuted,film,colorCtx);
    check(rgbToHsv(stripMuted.get(0,0).rgb()).g > rgbToHsv(Vec3{0.6f,0.5f,0.4f}).g,
          "3-Strip increases color separation without forced saturation");
    Image stripNeutral(1,1,PixelFormat::F32); stripNeutral.set(0,0,{0.3f,0.3f,0.3f,1.0f});
    colorEngine.render(stripNeutral,film,colorCtx);
    Vec4 sn=stripNeutral.get(0,0);
    check(std::fabs(sn.r-sn.g)<1e-5f && std::fabs(sn.g-sn.b)<1e-5f,
          "3-Strip keeps neutral grays neutral");
    Image toneRamp(2,1,PixelFormat::F32); toneRamp.set(0,0,{0.08f,0.08f,0.08f,1.0f});
    toneRamp.set(1,0,{0.45f,0.45f,0.45f,1.0f});
    colorEngine.render(toneRamp,film,colorCtx);
    check(toneRamp.get(0,0).r < 0.08f && toneRamp.get(0,0).r > 0.0f &&
          toneRamp.get(1,0).r > 0.45f, "3-Strip changes neutral contrast while preserving shadows");
    Image highlights(101,1,PixelFormat::F32);
    for (int i=0; i<=100; ++i) { float x=float(i)/100.0f; highlights.set(i,0,{x,x,x,1.0f}); }
    colorEngine.render(highlights,film,colorCtx);
    bool ordered=true;
    for (int i=1; i<=100; ++i) ordered = ordered && highlights.get(i,0).r > highlights.get(i-1,0).r;
    check(ordered && highlights.get(90,0).r < 1.0f && highlights.get(95,0).r < 1.0f,
          "3-Strip keeps highlights ordered and below white");
    Image referenceRamp(4,1,PixelFormat::F32);
    const float inputs[]={30.0f/255.0f, 50.0f/255.0f, 100.0f/255.0f, 150.0f/255.0f};
    const float expected[]={11.0f/255.0f, 32.0f/255.0f, 97.0f/255.0f, 168.0f/255.0f};
    for(int i=0;i<4;++i) referenceRamp.set(i,0,{inputs[i],inputs[i],inputs[i],1.0f});
    film.effects[0].params["amount"].f=-5.0f; colorEngine.render(referenceRamp,film,colorCtx);
    bool matchesReference=true;
    for(int i=0;i<4;++i) matchesReference = matchesReference && std::fabs(referenceRamp.get(i,0).r-expected[i])<0.035f;
    check(matchesReference, "3-Strip matches reference shadow and highlight response at -5");
    film.effects[0].params["amount"].f=-10.0f;
    Image stripBypass(1,1,PixelFormat::F32); stripBypass.set(0,0,{0.08f,0.2f,0.45f,1.0f});
    film.effects[0].params["strength"].f=0.0f; colorEngine.render(stripBypass,film,colorCtx);
    check(std::fabs(stripBypass.get(0,0).r-0.08f)<1e-6f &&
          std::fabs(stripBypass.get(0,0).b-0.45f)<1e-6f, "3-Strip strength zero bypasses processing");
    film.effects[0].params["strength"].f=1.0f;
    Image stripDark(1,1,PixelFormat::F32); stripDark.set(0,0,{0.005f,0.01f,0.02f,1.0f});
    colorEngine.render(stripDark,film,colorCtx);
    check(stripDark.get(0,0).r>0.0f && stripDark.get(0,0).g>0.0f,
          "3-Strip retains dark color detail");
    Image softer(1,1,PixelFormat::F32); softer.set(0,0,{0.6f,0.5f,0.4f,1.0f});
    film.effects[0].params["amount"].f=10.0f; colorEngine.render(softer,film,colorCtx);
    check(rgbToHsv(softer.get(0,0).rgb()).g < rgbToHsv(Vec3{0.6f,0.5f,0.4f}).g,
          "positive 3-Strip strength softens color separation");
    const std::string oldStrip="{\"format\":\"ChromaForge\",\"version\":1,\"effects\":[{\"def\":\"cf.three_strip\",\"defVersion\":1,\"instance\":\"old\",\"params\":{\"strength\":0.7}}]}";
    Chain migrated; std::string migrationError;
    check(deserializeChain(oldStrip,registry(),migrated,migrationError) && migrated.effects.size()==1 &&
          std::fabs(migrated.effects[0].params.f("amount")+7.0f)<1e-4f && migrated.effects[0].defVersion==3,
          "previous 3-Strip strength migrates to the new scale");
    Image negativePop(9,9,PixelFormat::F32); negativePop.clear(0.2f,0.2f,0.2f,1.0f);
    negativePop.set(4,4,{0.8f,0.8f,0.8f,1.0f});
    Chain pop; pop.effects.push_back(registry().makeInstance("cf.pop"));
    pop.effects[0].params["strength"].f=-1.0f;
    colorEngine.render(negativePop,pop,colorCtx);
    check(negativePop.get(4,4).r<0.8f, "negative Pop softens local detail");
    Image curve(1,1,PixelFormat::F32); curve.set(0,0,{0.01f,0.02f,2.0f,1.0f});
    Chain curves; curves.effects.push_back(registry().makeInstance("cf.curves"));
    curves.effects[0].params["contrast"].f=0.8f; colorEngine.render(curve,curves,colorCtx);
    check(curve.get(0,0).r>0 && curve.get(0,0).g>curve.get(0,0).r && curve.get(0,0).b>1.0f,
          "curves retain dark separation and HDR values");
    const std::string missing="{\"format\":\"ChromaForge\",\"version\":1,\"effects\":[{\"def\":\"cf.dither\",\"instance\":\"old\",\"params\":{\"amount\":0.7}}]}";
    Chain oldChain; std::string oldError;
    check(deserializeChain(missing,registry(),oldChain,oldError) && oldChain.effects.size()==1 &&
          !oldChain.effects[0].unavailableJson.empty() && serializeChain(oldChain,registry()).find("cf.dither")!=std::string::npos,
          "removed effect data survives project round trip");

    std::printf("\n-- parameter setup --\n");
    host.send(PF_Cmd_PARAMS_SETUP);
    check(g_paramDefs.size() == 2, "exactly two host parameters are created");
    check(host.out.num_params == A_long(g_paramDefs.size()) + 1,
          "num_params counts the implicit input layer (AE count check)");
    check(g_paramDefs.size() == 2 && g_paramDefs[0].param_type == PF_Param_BUTTON,
          "parameter 1 is the ChromaForge button");
    check(g_paramDefs.size() == 2 && g_paramDefs[0].u.button_d.u.namesptr &&
          std::strcmp(g_paramDefs[0].u.button_d.u.namesptr, "ChromaForge \xF6" "ffnen") == 0,
          "button label uses the Windows encoding for o-umlaut");
    check(g_paramDefs.size() == 2 && (g_paramDefs[0].flags & PF_ParamFlag_SUPERVISE) != 0,
          "the button is supervised (USER_CHANGED_PARAM is delivered)");
    check(g_paramDefs.size() == 2 && g_paramDefs[1].param_type == PF_Param_ARBITRARY_DATA,
          "parameter 2 holds the effect chain data");
    check(g_paramDefs.size() == 2 && (g_paramDefs[1].ui_flags & PF_PUI_INVISIBLE) != 0,
          "the effect chain parameter is hidden in the Effect Controls");

    std::printf("\n-- arbitrary data --\n");
    PF_Handle blob = makeBlob(host);
    check(blob != nullptr, "arbitrary-data handle creation");
    host.setBlob(blob);

    Chain chain;
    chain.effects.push_back(registry().makeInstance("cf.exposure"));
    chain.effects.back().params["exposure"].f = 1.0f;
    chain.effects.push_back(registry().makeInstance("cf.bloom"));
    chain.effects.back().params["intensity"].f = 1.4f;
    chain.effects.push_back(registry().makeInstance("cf.diffusion"));
    check(writeChain(&host.in, blob, chain, &host.out), "effect chain is written to the parameter");

    std::vector<uint8_t> flat;
    check(flattenBlob(host, blob, flat), "flatten (project / preset save) succeeds");
    PF_Handle restored = unflattenBlob(host, flat);
    std::vector<uint8_t> flat2;
    check(restored != nullptr && flattenBlob(host, restored, flat2),
          "unflatten (project / preset load) succeeds");
    check(flat == flat2, "flatten -> unflatten round trip preserves the chain byte for byte");
    disposeBlob(host, restored);

    std::printf("\n-- render paths --\n");
    const Image source = makeTestFrame(96, 54);
    Image out;

    Image reference;
    host.render(source, PixelFormat::F32, reference);
    check(meanAbsDiff(source, reference) > 0.002, "chain render changes the image (32 bpc)");
    check(!hasNonFinite(reference), "32 bpc output contains no NaN/Inf");

    Image reference8;
    check(host.render(source, PixelFormat::U8, reference8) == PF_Err_NONE,
          "8 bpc render path completes");
    check(meanAbsDiff(source, reference8) > 0.002, "8 bpc output is processed");

    Image reference16;
    check(host.render(source, PixelFormat::U16, reference16) == PF_Err_NONE,
          "16 bpc render path completes");
    check(meanAbsDiff(source, reference16) > 0.002, "16 bpc output is processed");

    double alphaError = 0.0;
    for (int y = 0; y < reference.height; ++y)
        for (int x = 0; x < reference.width; ++x)
            alphaError = std::max(alphaError, double(std::fabs(reference.get(x, y).a - source.get(x, y).a)));
    check(alphaError < 0.02, "alpha channel is preserved by the chain");

    std::printf("\n-- empty chain --\n");
    PF_Handle emptyBlob = makeBlob(host);
    host.setBlob(emptyBlob);
    Image passthrough;
    host.render(source, PixelFormat::F32, passthrough);
    check(meanAbsDiff(source, passthrough) < 1e-5, "empty chain is a pixel-exact pass-through");
    disposeBlob(host, emptyBlob);
    host.setBlob(blob);

    std::printf("\n-- HDR --\n");
    host.setBlob(makeBlob(host));
    PF_Handle hdrBlob = host.param2.u.arb_d.value;
    Chain hdrChain;
    hdrChain.effects.push_back(registry().makeInstance("cf.exposure"));
    hdrChain.effects.back().params["exposure"].f = 1.0f;
    writeChain(&host.in, hdrBlob, hdrChain, &host.out);
    const Image hdrSource = makeTestFrame(96, 54, true);
    Image hdrOut;
    host.render(hdrSource, PixelFormat::F32, hdrOut);
    float peak = 0.0f;
    hdrOut.forEach([&](Vec4& c, int, int) { peak = std::max(peak, c.g); });
    check(peak > 1.0f, "32 bpc HDR values above 1.0 survive the render");
    disposeBlob(host, hdrBlob);
    host.setBlob(blob);

    std::printf("\n-- corrupt data --\n");
    {
        CFChainBlob* raw = reinterpret_cast<CFChainBlob*>(fakeLockHandle(blob));
        const uint32_t savedLength = raw->length;
        std::memset(raw->json, 'x', 64);
        raw->length = 64;
        Image corrupt;
        const PF_Err err = host.render(source, PixelFormat::F32, corrupt);
        check(err == PF_Err_NONE, "corrupt chain data does not fail the render");
        check(meanAbsDiff(source, corrupt) < 1e-5, "corrupt chain data falls back to pass-through");
        raw->length = savedLength;
    }

    disposeBlob(host, blob);

    std::printf("\n==============================================\n");
    if (g_failures == 0) std::printf("RESULT: PASS\n");
    else std::printf("RESULT: FAIL (%d checks)\n", g_failures);
    return g_failures == 0 ? 0 : 1;
}
