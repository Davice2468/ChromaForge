// ChromaForge - effect definition/instance/chain model
#pragma once

#include "../core/Image.h"
#include "../core/Params.h"
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace cf {

namespace category {
inline const char* Color = "Color Correction & Grading";
inline const char* Contrast = "Contrast & Detail";
inline const char* Light = "Light & Glow";
inline const char* Lens = "Lens & Camera";
inline const char* Film = "Film & Finishing";
}

enum class BlendMode {
    Normal = 0,
    Add,
    Screen,
    Multiply,
    Overlay,
    SoftLight,
    HardLight,
    Lighten,
    Darken,
    Difference
};

inline const std::vector<std::string>& blendModeNames() {
    static const std::vector<std::string> names = {
        "Normal", "Add", "Screen", "Multiply", "Overlay",
        "Soft Light", "Hard Light", "Lighten", "Darken", "Difference"};
    return names;
}

struct RenderContext {
    double time = 0.0;           // seconds
    int frame = 0;
    float renderScale = 1.0f;    // 1.0, 0.5, 0.25 (preview)
    PixelFormat targetFormat = PixelFormat::F32;
    int fullWidth = 0;
    int fullHeight = 0;
    float pixelAspect = 1.0f;
    bool preview = true;
    int quality = 2;             // 0 draft, 1 normal, 2 high
    uint32_t seed = 1;
    bool gpuAvailable = false;
};

using EffectApplyFn = std::function<void(Image&, const ParamSet&, const RenderContext&)>;

struct EffectDefinition {
    std::string id;
    std::string name;
    std::string category;
    std::string description;
    std::vector<ParamDef> params;
    EffectApplyFn apply;
    int version = 1;
    bool gpuCapable = false;
};

struct MaskSettings {
    bool enabled = false;
    float lumaLow = 0.0f;
    float lumaHigh = 1.0f;
    float lumaFeather = 0.15f;
    bool invert = false;

    bool radialEnabled = false;
    Vec2 radialCenter{0.5f, 0.5f};
    float radialRadius = 0.45f;
    float radialFeather = 0.25f;
    bool radialInvert = false;

    bool linearEnabled = false;
    Vec2 linearStart{0.5f, 0.0f};
    Vec2 linearEnd{0.5f, 1.0f};
    float linearFeather = 0.25f;
    bool linearInvert = false;

    bool identity() const {
        return !enabled && !radialEnabled && !linearEnabled;
    }
};

struct EffectInstance {
    std::string instanceId;
    std::string defId;
    bool enabled = true;
    float mix = 1.0f;
    BlendMode blend = BlendMode::Normal;
    MaskSettings mask;
    ParamSet params;
    int defVersion = 1;
    // Preserve unavailable effects losslessly in older projects until the user removes them.
    std::string unavailableJson;
};

struct Chain {
    float globalMix = 1.0f;
    bool bypass = false;
    std::vector<EffectInstance> effects;

    bool empty() const { return effects.empty(); }
};

struct RenderStats {
    double elapsedMs = 0.0;
    int effectsRendered = 0;
    int width = 0;
    int height = 0;
    PixelFormat format = PixelFormat::F32;
    bool usedGpu = false;
    bool fellBackToCpu = false;
};

} // namespace cf
