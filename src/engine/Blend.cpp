#include "Blend.h"

namespace cf {

static inline float softLightChannel(float b, float l) {
    if (l <= 0.5f) return b - (1.0f - 2.0f * l) * b * (1.0f - b);
    float d = (b <= 0.25f) ? ((16.0f * b - 12.0f) * b + 4.0f) * b : std::sqrt(std::max(b, 0.0f));
    return b + (2.0f * l - 1.0f) * (d - b);
}

static inline float blendOne(float b, float l, BlendMode mode) {
    switch (mode) {
        case BlendMode::Normal: return l;
        case BlendMode::Add: return b + l;
        case BlendMode::Screen: return 1.0f - (1.0f - b) * (1.0f - l);
        case BlendMode::Multiply: return b * l;
        case BlendMode::Overlay:
            return b <= 0.5f ? 2.0f * b * l : 1.0f - 2.0f * (1.0f - b) * (1.0f - l);
        case BlendMode::SoftLight: return softLightChannel(b, l);
        case BlendMode::HardLight:
            return l <= 0.5f ? 2.0f * b * l : 1.0f - 2.0f * (1.0f - b) * (1.0f - l);
        case BlendMode::Lighten: return std::max(b, l);
        case BlendMode::Darken: return std::min(b, l);
        case BlendMode::Difference: return std::fabs(b - l);
        default: return l;
    }
}

Vec3 blendChannel(const Vec3& base, const Vec3& layer, BlendMode mode) {
    return {blendOne(base.r, layer.r, mode),
            blendOne(base.g, layer.g, mode),
            blendOne(base.b, layer.b, mode)};
}

Vec4 blendPixel(const Vec4& base, const Vec4& layer, BlendMode mode, float coverage) {
    coverage = saturate(coverage);
    if (coverage <= 0.0f) return base;
    Vec3 blended = blendChannel(base.rgb(), layer.rgb(), mode);
    Vec3 result = mix(base.rgb(), blended, coverage);
    float alpha = lerpf(base.a, std::max(base.a, layer.a), coverage);
    return {result.r, result.g, result.b, alpha};
}

float evaluateMask(const MaskSettings& m, float u, float v, float luminance,
                   float imageAspect, float pixelAspect) {
    if (m.identity()) return 1.0f;
    float coverage = 1.0f;

    if (m.enabled) {
        float lo = m.lumaLow;
        float hi = m.lumaHigh;
        float f = std::max(m.lumaFeather, 0.001f);
        float mask = smoothstepf(lo - f, lo + f, luminance) * (1.0f - smoothstepf(hi - f, hi + f, luminance));
        if (m.invert) mask = 1.0f - mask;
        coverage *= mask;
    }

    if (m.radialEnabled) {
        float aspect = (imageAspect > 0.0f) ? imageAspect : 1.0f;
        // Measure the radius in pixel space so 16:9 and 21:9 frames both get a
        // true geometric circle rather than an ellipse.
        float dx = (u - m.radialCenter.x) * aspect;
        float dy = (v - m.radialCenter.y);
        float d = std::sqrt(dx * dx + dy * dy);
        float r = std::max(m.radialRadius, 0.001f);
        float feather = std::max(m.radialFeather, 0.001f);
        float mask = 1.0f - smoothstepf(r - feather, r + feather, d);
        if (m.radialInvert) mask = 1.0f - mask;
        coverage *= mask;
    }

    if (m.linearEnabled) {
        Vec2 dir = m.linearEnd - m.linearStart;
        float len2 = dir.x * dir.x + dir.y * dir.y;
        float t = len2 > 1e-8f ? ((u - m.linearStart.x) * dir.x + (v - m.linearStart.y) * dir.y) / len2 : 0.0f;
        float f = std::max(m.linearFeather, 0.001f);
        float mask = smoothstepf(0.0f - f, 0.0f + f, t) * (1.0f - smoothstepf(1.0f - f, 1.0f + f, t));
        if (m.linearInvert) mask = 1.0f - mask;
        coverage *= mask;
    }

    (void)pixelAspect;
    return saturate(coverage);
}

} // namespace cf
