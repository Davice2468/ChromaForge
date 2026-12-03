// ChromaForge - Adobe After Effects effect plug-in
//
// The plug-in exposes a single "ChromaForge" effect. The Effect Controls panel
// only shows one button; every look is authored in the ChromaForge editor.
// The complete effect chain is stored in an invisible arbitrary-data parameter
// so After Effects saves it in projects, presets, copies and duplicates.

#include "AEHeaders.h"
#include "AE_GeneralPlug.h"
#include "Param_Utils.h"

#include "AEBridge.h"
#include "ChromaForgeVersion.h"
#include "EditorHost.h"

#include "../engine/Registry.h"
#include "../engine/RenderEngine.h"
#include "../engine/Serialization.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include <string>

#define CF_MAJOR_VERSION CF_VERSION_MAJOR
#define CF_MINOR_VERSION CF_VERSION_MINOR
#define CF_BUG_VERSION CF_VERSION_BUG
#define CF_STAGE_VERSION PF_Stage_DEVELOP
#define CF_BUILD_VERSION CF_VERSION_BUILD

// Keeps the PiPL literal (which PiPLtool must be able to parse) and the
// runtime version in sync.
static_assert(CF_PF_VERSION ==
                  int(PF_VERSION(CF_VERSION_MAJOR, CF_VERSION_MINOR, CF_VERSION_BUG,
                                 CF_VERSION_STAGE, CF_VERSION_BUILD)),
              "CF_PF_VERSION in ChromaForgeVersion.h does not match PF_VERSION");

using namespace cf;

namespace {

enum {
    // Param 0 is the implicit input layer that AE adds for every effect, so the
    // first add_param call lands on index 1. num_params must include that
    // implicit layer, otherwise AE reports "parameter count mismatch" and
    // refuses to initialise the effect.
    CF_BTN_PARAM = 1,
    CF_DATA_PARAM = 2,
    CF_NUM_PARAMS = CF_DATA_PARAM + 1
};

constexpr uint32_t kBlobMagic = 0x464C4343; // 'CCFL' - ChromaForge chain blob
constexpr uint32_t kBlobVersion = 1;
constexpr size_t kMaxChainJson = 64 * 1024;

struct CFChainBlob {
    uint32_t magic;
    uint32_t version;
    uint32_t length;
    uint32_t reserved;
    char json[kMaxChainJson];
};

// --- process wide caches ----------------------------------------------------
// The effect chain itself always lives in the arbitrary-data parameter; these
// cache only avoids reparsing JSON. It is guarded because After Effects may
// render on worker threads.

std::mutex g_cacheMutex;

AEGP_PluginID g_aegpId = 0;
bool g_aegpRegistered = false;

struct ChainCacheEntry {
    std::string json;
    Chain chain;
};
std::map<uint64_t, ChainCacheEntry> g_chainCache;

EffectRegistry& registry() {
    static EffectRegistry instance = createDefaultRegistry();
    return instance;
}

uint64_t hashText(const std::string& text) {
    uint64_t h = 1469598103934665603ull;
    for (unsigned char c : text) {
        h ^= uint64_t(c);
        h *= 1099511628211ull;
    }
    return h;
}

// --- arbitrary data helpers -------------------------------------------------

PF_Handle createDefaultBlob(PF_InData* in_data) {
    PF_Handle handle = PF_NEW_HANDLE(sizeof(CFChainBlob));
    if (!handle) return nullptr;
    CFChainBlob* blob = reinterpret_cast<CFChainBlob*>(PF_LOCK_HANDLE(handle));
    if (!blob) {
        PF_DISPOSE_HANDLE(handle);
        return nullptr;
    }
    blob->magic = kBlobMagic;
    blob->version = kBlobVersion;
    blob->length = 0;
    blob->reserved = 0;
    blob->json[0] = '\0';
    PF_UNLOCK_HANDLE(handle);
    return handle;
}

void copyBlobContents(PF_InData* in_data, PF_Handle dst, PF_Handle src) {
    if (!dst || !src) return;
    const CFChainBlob* from = reinterpret_cast<const CFChainBlob*>(PF_LOCK_HANDLE(src));
    CFChainBlob* to = reinterpret_cast<CFChainBlob*>(PF_LOCK_HANDLE(dst));
    if (from && to) {
        to->magic = kBlobMagic;
        to->version = kBlobVersion;
        to->reserved = 0;
        uint32_t length = 0;
        if (from->magic == kBlobMagic && from->length < kMaxChainJson) {
            length = from->length;
            std::memcpy(to->json, from->json, length);
        }
        to->length = length;
        to->json[length] = '\0';
    }
    if (from) PF_UNLOCK_HANDLE(src);
    if (to) PF_UNLOCK_HANDLE(dst);
    (void)in_data;
}

Chain parseChainJson(const std::string& json) {
    Chain chain;
    if (json.empty()) return chain;
    const uint64_t key = hashText(json);
    {
        std::lock_guard<std::mutex> lock(g_cacheMutex);
        auto it = g_chainCache.find(key);
        if (it != g_chainCache.end() && it->second.json == json) return it->second.chain;
    }
    Chain parsed;
    std::string error;
    if (deserializeChain(json, registry(), parsed, error)) chain = std::move(parsed);
    {
        std::lock_guard<std::mutex> lock(g_cacheMutex);
        if (g_chainCache.size() > 24) g_chainCache.clear();
        g_chainCache[key] = ChainCacheEntry{json, chain};
    }
    return chain;
}

Chain readChain(PF_InData* in_data, PF_ParamDef* params[]) {
    Chain chain;
    if (!params || !params[CF_DATA_PARAM]) return chain;
    PF_Handle handle = params[CF_DATA_PARAM]->u.arb_d.value;
    if (!handle) return chain;

    const CFChainBlob* blob = reinterpret_cast<const CFChainBlob*>(PF_LOCK_HANDLE(handle));
    std::string json;
    if (blob && blob->magic == kBlobMagic && blob->length > 0 && blob->length < kMaxChainJson)
        json.assign(blob->json, blob->length);
    PF_UNLOCK_HANDLE(handle);
    if (json.empty()) return chain;
    return parseChainJson(json);
}

// Writes the chain JSON into the existing arbitrary-data handle. The caller is
// responsible for flagging the parameter as changed (PF_ChangeFlag_CHANGED_VALUE)
// - without that flag After Effects drops the edit, which is why nothing used
// to be applied or saved.
bool writeChain(PF_InData* in_data, PF_Handle handle, const Chain& chain, PF_OutData* out_data) {
    if (!handle) return false;
    std::string json = serializeChain(chain, registry());
    if (json.size() + 1 >= kMaxChainJson) {
        if (out_data) {
            out_data->out_flags |= PF_OutFlag_DISPLAY_ERROR_MESSAGE;
            std::snprintf(out_data->return_msg, PF_MAX_EFFECT_MSG_LEN,
                          "ChromaForge: the effect chain is too large to save (limit %u KB).",
                          unsigned(kMaxChainJson / 1024));
        }
        return false;
    }

    CFChainBlob* blob = reinterpret_cast<CFChainBlob*>(PF_LOCK_HANDLE(handle));
    if (!blob || blob->magic != kBlobMagic) {
        if (blob) PF_UNLOCK_HANDLE(handle);
        return false;
    }
    blob->version = kBlobVersion;
    blob->length = uint32_t(json.size());
    std::memcpy(blob->json, json.data(), json.size());
    blob->json[json.size()] = '\0';
    PF_UNLOCK_HANDLE(handle);

    {
        std::lock_guard<std::mutex> lock(g_cacheMutex);
        g_chainCache.clear();
        g_chainCache[hashText(json)] = ChainCacheEntry{json, chain};
    }
    (void)in_data;
    return true;
}

// --- parameter setup --------------------------------------------------------

PF_Err ParamsSetup(PF_InData* in_data, PF_OutData* out_data, PF_ParamDef* params[],
                   PF_LayerDef* output) {
    PF_ParamDef def;

    AEFX_CLR_STRUCT(def);
    PF_ADD_BUTTON("ChromaForge", "ChromaForge \xC3\xB6" "ffnen", PF_PUI_NONE,
                  PF_ParamFlag_SUPERVISE, CF_BTN_PARAM);

    AEFX_CLR_STRUCT(def);
    PF_Handle dephault = createDefaultBlob(in_data);
    if (!dephault) return PF_Err_OUT_OF_MEMORY;
    // ui_width/ui_height must stay 0: AE rejects sized params without custom UI.
    PF_ADD_ARBITRARY2("ChromaForge Settings", 0, 0, 0,
                      PF_PUI_INVISIBLE | PF_PUI_NO_ECW_UI, dephault, CF_DATA_PARAM, 0);

    out_data->num_params = CF_NUM_PARAMS;
    (void)params;
    (void)output;
    return PF_Err_NONE;
}

// --- arbitrary data callbacks ----------------------------------------------

PF_Err HandleArbitrary(PF_InData* in_data, PF_OutData* out_data, PF_ParamDef* params[],
                       PF_ArbParamsExtra* extra) {
    (void)out_data;
    (void)params;
    if (!extra) return PF_Err_BAD_CALLBACK_PARAM;

    switch (extra->which_function) {
        case PF_Arbitrary_NEW_FUNC: {
            PF_Handle handle = createDefaultBlob(in_data);
            if (!handle) return PF_Err_OUT_OF_MEMORY;
            *(extra->u.new_func_params.arbPH) = handle;
            return PF_Err_NONE;
        }
        case PF_Arbitrary_DISPOSE_FUNC: {
            PF_Handle handle = extra->u.dispose_func_params.arbH;
            if (handle) PF_DISPOSE_HANDLE(handle);
            return PF_Err_NONE;
        }
        case PF_Arbitrary_COPY_FUNC: {
            PF_Handle dst = createDefaultBlob(in_data);
            if (!dst) return PF_Err_OUT_OF_MEMORY;
            copyBlobContents(in_data, dst, extra->u.copy_func_params.src_arbH);
            *(extra->u.copy_func_params.dst_arbPH) = dst;
            return PF_Err_NONE;
        }
        case PF_Arbitrary_FLAT_SIZE_FUNC: {
            *(extra->u.flat_size_func_params.flat_data_sizePLu) = A_u_long(sizeof(CFChainBlob));
            return PF_Err_NONE;
        }
        case PF_Arbitrary_FLATTEN_FUNC: {
            PF_Handle handle = extra->u.flatten_func_params.arbH;
            void* buffer = extra->u.flatten_func_params.flat_dataPV;
            const A_u_long size = extra->u.flatten_func_params.buf_sizeLu;
            if (handle && buffer && size >= sizeof(CFChainBlob)) {
                const CFChainBlob* blob =
                    reinterpret_cast<const CFChainBlob*>(PF_LOCK_HANDLE(handle));
                if (blob) {
                    std::memcpy(buffer, blob, sizeof(CFChainBlob));
                    PF_UNLOCK_HANDLE(handle);
                    return PF_Err_NONE;
                }
            }
            return PF_Err_BAD_CALLBACK_PARAM;
        }
        case PF_Arbitrary_UNFLATTEN_FUNC: {
            PF_Handle handle = createDefaultBlob(in_data);
            if (!handle) return PF_Err_OUT_OF_MEMORY;
            if (extra->u.unflatten_func_params.buf_sizeLu == sizeof(CFChainBlob) &&
                extra->u.unflatten_func_params.flat_dataPV) {
                CFChainBlob* blob = reinterpret_cast<CFChainBlob*>(PF_LOCK_HANDLE(handle));
                if (blob) {
                    std::memcpy(blob, extra->u.unflatten_func_params.flat_dataPV,
                                sizeof(CFChainBlob));
                    PF_UNLOCK_HANDLE(handle);
                }
            }
            *(extra->u.unflatten_func_params.arbPH) = handle;
            return PF_Err_NONE;
        }
        case PF_Arbitrary_INTERP_FUNC: {
            // Effect chains are discrete: interpolation keeps the left value.
            PF_Handle handle = createDefaultBlob(in_data);
            if (!handle) return PF_Err_OUT_OF_MEMORY;
            copyBlobContents(in_data, handle, extra->u.interp_func_params.left_arbH);
            *(extra->u.interp_func_params.interpPH) = handle;
            return PF_Err_NONE;
        }
        case PF_Arbitrary_COMPARE_FUNC: {
            const CFChainBlob* a =
                reinterpret_cast<const CFChainBlob*>(PF_LOCK_HANDLE(extra->u.compare_func_params.a_arbH));
            const CFChainBlob* b =
                reinterpret_cast<const CFChainBlob*>(PF_LOCK_HANDLE(extra->u.compare_func_params.b_arbH));
            A_long result = 1;
            if (a && b && a->length == b->length) result = 0;
            if (a && b && a->length == b->length && a->length <= kMaxChainJson) {
                for (uint32_t i = 0; i < a->length; ++i) {
                    if (a->json[i] != b->json[i]) {
                        result = 1;
                        break;
                    }
                }
            }
            if (a) PF_UNLOCK_HANDLE(extra->u.compare_func_params.a_arbH);
            if (b) PF_UNLOCK_HANDLE(extra->u.compare_func_params.b_arbH);
            *(extra->u.compare_func_params.compareP) = result;
            return PF_Err_NONE;
        }
        case PF_Arbitrary_PRINT_SIZE_FUNC: {
            *(extra->u.print_size_func_params.print_sizePLu) = A_u_long(64);
            return PF_Err_NONE;
        }
        case PF_Arbitrary_PRINT_FUNC: {
            if (extra->u.print_func_params.print_bufferPC &&
                extra->u.print_func_params.print_sizeLu > 0) {
                std::snprintf(extra->u.print_func_params.print_bufferPC,
                              size_t(extra->u.print_func_params.print_sizeLu),
                              "ChromaForge effect chain");
            }
            return PF_Err_NONE;
        }
        case PF_Arbitrary_SCAN_FUNC: {
            PF_Handle handle = createDefaultBlob(in_data);
            if (!handle) return PF_Err_OUT_OF_MEMORY;
            *(extra->u.scan_func_params.arbPH) = handle;
            return PF_Err_NONE;
        }
        default:
            return PF_Err_BAD_CALLBACK_PARAM;
    }
}

// --- rendering --------------------------------------------------------------

PF_Err Render(PF_InData* in_data, PF_OutData* out_data, PF_ParamDef* params[],
              PF_LayerDef* output) {
    PF_EffectWorld& outWorld = *output;
    const PF_EffectWorld& inWorld = params[0]->u.ld;
    if (!inWorld.data || !outWorld.data) return PF_Err_NONE;

    PF_PixelFormat pixelFormat = ae::worldFormat(in_data, out_data, inWorld);
    PixelFormat format;
    if (!ae::engineFormatFor(pixelFormat, format)) {
        ae::copyWorld(inWorld, outWorld);
        return PF_Err_NONE;
    }

    Chain chain = readChain(in_data, params);
    if (chain.effects.empty() && !chain.bypass) {
        ae::copyWorld(inWorld, outWorld);
        return PF_Err_NONE;
    }

    try {
        Image image;
        if (!ae::worldToImage(inWorld, format, image)) {
            ae::copyWorld(inWorld, outWorld);
            return PF_Err_NONE;
        }

        RenderContext context;
        const double scale = in_data->time_scale > 0 ? double(in_data->time_scale) : 1.0;
        context.time = double(in_data->current_time) / scale;
        context.frame = in_data->time_step > 0 ? int(in_data->current_time / in_data->time_step) : 0;
        context.renderScale = in_data->width > 0 ? float(inWorld.width) / float(in_data->width) : 1.0f;
        context.fullWidth = in_data->width;
        context.fullHeight = in_data->height;
        context.targetFormat = format;
        context.quality = (in_data->quality == PF_Quality_HI) ? 2 : 0;
        context.preview = false;
        context.pixelAspect = 1.0f;
        if (in_data->pixel_aspect_ratio.den > 0)
            context.pixelAspect = float(in_data->pixel_aspect_ratio.num) /
                                  float(in_data->pixel_aspect_ratio.den);

        RenderEngine engine(registry());
        if (!engine.render(image, chain, context)) {
            ae::copyWorld(inWorld, outWorld);
            return PF_Err_NONE;
        }
        if (!ae::imageToWorld(image, outWorld, format)) ae::copyWorld(inWorld, outWorld);
    } catch (...) {
        ae::copyWorld(inWorld, outWorld);
        return PF_Err_NONE;
    }
    return PF_Err_NONE;
}

// --- editor -----------------------------------------------------------------

// Called only after the user explicitly opens the editor or requests Reload Frame.
// AEGP renders the input immediately upstream of this effect, including earlier effects.
Image fetchEditorFrame(PF_InData* in_data, int& bpc) {
    bpc = 8;
    Image image;
    if (!in_data || !in_data->pica_basicP || !g_aegpRegistered) return image;
    AEFX_SuiteScoper<AEGP_PFInterfaceSuite1, true> pf(in_data, kAEGPPFInterfaceSuite, kAEGPPFInterfaceSuiteVersion1);
    AEFX_SuiteScoper<AEGP_EffectSuite4, true> effects(in_data, kAEGPEffectSuite, kAEGPEffectSuiteVersion4);
    AEFX_SuiteScoper<AEGP_LayerRenderOptionsSuite2, true> options(in_data, kAEGPLayerRenderOptionsSuite, kAEGPLayerRenderOptionsSuiteVersion2);
    AEFX_SuiteScoper<AEGP_RenderSuite5, true> render(in_data, kAEGPRenderSuite, kAEGPRenderSuiteVersion5);
    AEFX_SuiteScoper<AEGP_WorldSuite3, true> worlds(in_data, kAEGPWorldSuite, kAEGPWorldSuiteVersion3);
    if (!pf.get() || !effects.get() || !options.get() || !render.get() || !worlds.get()) return image;
    AEGP_EffectRefH effect = nullptr;
    AEGP_LayerRenderOptionsH opts = nullptr;
    AEGP_FrameReceiptH receipt = nullptr;
    try {
        A_Err err = pf->AEGP_GetNewEffectForEffect(g_aegpId, in_data->effect_ref, &effect);
        if (!err && effect) err = options->AEGP_NewFromUpstreamOfEffect(g_aegpId, effect, &opts);
        // NewFromUpstreamOfEffect initializes the time from the layer's current UI time.
        if (!err && opts) err = render->AEGP_RenderAndCheckoutLayerFrame(opts, nullptr, nullptr, &receipt);
        AEGP_WorldH world = nullptr;
        if (!err && receipt) err = render->AEGP_GetReceiptWorld(receipt, &world);
        AEGP_WorldType type = AEGP_WorldType_NONE;
        PF_EffectWorld pixels{};
        if (!err && world) err = worlds->AEGP_GetType(world, &type);
        if (!err && world) err = worlds->AEGP_FillOutPFEffectWorld(world, &pixels);
        if (!err && pixels.data) {
            PixelFormat format = type == AEGP_WorldType_32 ? PixelFormat::F32 :
                                 (type == AEGP_WorldType_16 ? PixelFormat::U16 : PixelFormat::U8);
            if (type == AEGP_WorldType_8 || type == AEGP_WorldType_16 || type == AEGP_WorldType_32) {
                if (ae::worldToPreview(pixels, format, 960, image))
                    bpc = type == AEGP_WorldType_32 ? 32 : (type == AEGP_WorldType_16 ? 16 : 8);
            }
        }
    } catch (...) { image = Image(); }
    if (receipt) render->AEGP_CheckinFrame(receipt);
    if (opts) options->AEGP_Dispose(opts);
    if (effect) effects->AEGP_DisposeEffect(effect);
    return image;
}

void OpenEditor(PF_InData* in_data, PF_OutData* out_data, PF_ParamDef* params[]) {
    host::EditorRequest request;
    request.owner = GetActiveWindow();
    if (!request.owner) request.owner = GetForegroundWindow();
    request.title = L"ChromaForge - Professional Color & Optical Effects Builder";

    int bpc = 8;
    request.frame = fetchEditorFrame(in_data, bpc);
    request.bpc = bpc;
    request.refetch = [in_data]() {
        int unused = 8;
        return fetchEditorFrame(in_data, unused);
    };

    Chain initial = readChain(in_data, params);
    Chain applied;
    std::wstring error;
    const bool ok = host::runEditor(request, initial, applied, error);
    if (!ok) {
        if (!error.empty())
            MessageBoxW(request.owner, error.c_str(), L"ChromaForge", MB_ICONERROR | MB_OK);
        return;
    }
    if (params[CF_DATA_PARAM] &&
        writeChain(in_data, params[CF_DATA_PARAM]->u.arb_d.value, applied, out_data)) {
        // Tell After Effects that the arbitrary-data parameter changed; without
        // this the value is never committed to the project and no re-render is
        // triggered.
        params[CF_DATA_PARAM]->uu.change_flags |= PF_ChangeFlag_CHANGED_VALUE;
        out_data->out_flags |= PF_OutFlag_FORCE_RERENDER;
    } else
        MessageBoxW(request.owner,
                    L"The effect chain could not be stored. Reduce the number of effects and try again.",
                    L"ChromaForge", MB_ICONWARNING | MB_OK);
}

PF_Err About(PF_InData* in_data, PF_OutData* out_data) {
    std::snprintf(out_data->return_msg, PF_MAX_EFFECT_MSG_LEN,
                  "ChromaForge v%d.%d.%d\rProfessional Color & Optical Effects Builder\r"
                  "%d effects in 4 categories",
                  CF_MAJOR_VERSION, CF_MINOR_VERSION, CF_BUG_VERSION,
                  int(registry().all().size()));
    (void)in_data;
    return PF_Err_NONE;
}

} // namespace

extern "C" __declspec(dllexport) PF_Err EffectMain(PF_Cmd cmd, PF_InData* in_data,
                                                   PF_OutData* out_data, PF_ParamDef* params[],
                                                   PF_LayerDef* output, void* extra) {
    PF_Err err = PF_Err_NONE;
    try {
        switch (cmd) {
            case PF_Cmd_ABOUT:
                err = About(in_data, out_data);
                break;

            case PF_Cmd_GLOBAL_SETUP:
                // Build the registry once, on the main thread, and keep it read-only.
                registry();
                if (in_data->pica_basicP && in_data->appl_id == 'FXTC') {
                    AEFX_SuiteScoper<AEGP_UtilitySuite6, true> utility(in_data, kAEGPUtilitySuite, kAEGPUtilitySuiteVersion6);
                    if (utility.get() && utility->AEGP_RegisterWithAEGP)
                        g_aegpRegistered = utility->AEGP_RegisterWithAEGP(nullptr, "ChromaForge", &g_aegpId) == A_Err_NONE;
                }
                // Must match AE_Effect_Version in the PiPL or AE rejects the effect.
                out_data->my_version = CF_PF_VERSION;
                out_data->out_flags = PF_OutFlag_DEEP_COLOR_AWARE;
                // Float color aware requires smart render, which this version does not
                // implement; deep color only keeps 8/16/32 bpc working through the
                // classic render callback.
                out_data->out_flags2 = PF_OutFlag2_SUPPORTS_THREADED_RENDERING;
                break;

            case PF_Cmd_PARAMS_SETUP:
                err = ParamsSetup(in_data, out_data, params, output);
                break;

            case PF_Cmd_RENDER:
                err = Render(in_data, out_data, params, output);
                break;

            case PF_Cmd_USER_CHANGED_PARAM: {
                PF_UserChangedParamExtra* changed = reinterpret_cast<PF_UserChangedParamExtra*>(extra);
                if (changed && changed->param_index == CF_BTN_PARAM)
                    OpenEditor(in_data, out_data, params);
                break;
            }

            case PF_Cmd_ARBITRARY_CALLBACK:
                err = HandleArbitrary(in_data, out_data, params,
                                      reinterpret_cast<PF_ArbParamsExtra*>(extra));
                break;

            case PF_Cmd_SEQUENCE_SETUP:
            case PF_Cmd_SEQUENCE_RESETUP:
            case PF_Cmd_SEQUENCE_SETDOWN:
            case PF_Cmd_SEQUENCE_FLATTEN:
            case PF_Cmd_UPDATE_PARAMS_UI:
                break;

            default:
                break;
        }
    } catch (...) {
        // Never let an exception cross the plug-in boundary.
        err = PF_Err_NONE;
        if (cmd == PF_Cmd_RENDER && output && params && params[0]) {
            ae::copyWorld(params[0]->u.ld, *output);
        }
    }
    return err;
}
