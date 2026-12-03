// ChromaForge - effect registration entry points and shared builders
#pragma once

#include "../engine/EffectUtils.h"
#include "../engine/Blend.h"
#include "../engine/Registry.h"

namespace cf {

void registerColorEffects(EffectRegistry& r);
void registerContrastEffects(EffectRegistry& r);
void registerLightEffects(EffectRegistry& r);
void registerLensEffects(EffectRegistry& r);
void registerFilmEffects(EffectRegistry& r);

namespace fx {

// LightFlex uses the wheel's HSL saturation as the saturation of emitted
// light, while retaining the selected color's peak brightness.
inline Vec3 lightFlexColor(const Vec3& color) {
    const Vec3 hsl = rgbToHsl(color);
    const float peak = std::max(color.r, std::max(color.g, color.b));
    return hsvToRgb({hsl.r, hsl.g, peak});
}

inline Vec3 applySaturation(const Vec3& c, float amount) {
    float l = c.luminance();
    return {l + (c.r - l) * amount, l + (c.g - l) * amount, l + (c.b - l) * amount};
}

inline Vec3 liftGammaGain(const Vec3& c, const Vec3& lift, const Vec3& gamma, const Vec3& gain) {
    Vec3 x = c;
    x.r = std::pow(std::max(x.r + lift.r, 0.0f), 1.0f / std::max(gamma.r, 0.01f));
    x.g = std::pow(std::max(x.g + lift.g, 0.0f), 1.0f / std::max(gamma.g, 0.01f));
    x.b = std::pow(std::max(x.b + lift.b, 0.0f), 1.0f / std::max(gamma.b, 0.01f));
    x.r *= gain.r; x.g *= gain.g; x.b *= gain.b;
    return x;
}

inline Vec3 contrastCurve(const Vec3& c, float contrast, float pivot) {
    if (std::fabs(contrast) < 1e-6f) return c;
    auto f = [&](float v) {
        if (v <= 0.0f) return v;
        const float safePivot = clampf(pivot, 0.01f, 0.99f);
        const float power = std::exp2(clampf(contrast, -1.0f, 1.0f));
        // Continuous, monotonic power curve around the pivot: positive
        // dark values remain positive and HDR values remain unbounded.
        if (v < safePivot) return safePivot * std::pow(v / safePivot, power);
        if (v < 1.0f) return 1.0f - (1.0f - safePivot) * std::pow((1.0f - v) / (1.0f - safePivot), power);
        return v;
    };
    return {f(c.r), f(c.g), f(c.b)};
}

inline Vec3 safeSaturate3(const Vec3& c) {
    return {nanGuard(c.r), nanGuard(c.g), nanGuard(c.b)};
}

} // namespace fx

} // namespace cf
