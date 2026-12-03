// ChromaForge - shared effect utilities (blur, sampling, curves)
#pragma once

#include "../core/Image.h"
#include "Effect.h"
#include <array>

namespace cf {

enum class EdgeMode { Clamp, Zero, Mirror, Wrap };

Vec4 sampleBilinear(const Image& img, float x, float y, EdgeMode mode = EdgeMode::Clamp);
Vec4 sampleBilinearPremultiplied(const Image& img, float x, float y, EdgeMode mode = EdgeMode::Clamp);

void boxBlurH(Image& img, int radius);
void boxBlurV(Image& img, int radius);
// Approximates a true Gaussian with three box passes. Operates on straight
// alpha but weights colors by alpha internally to avoid edge bleeding.
void gaussianBlur(Image& img, float radius, int passes = 3);
Image blurredCopy(const Image& src, float radius, int passes = 3);

Image downsample2x(const Image& src);
Image resizeBilinear(const Image& src, int w, int h);

// Monotone cubic interpolation through sorted points, evaluated at x (0..1).
float evaluateCurve(const std::vector<CurvePoint>& points, float x);
// Builds a 1024-entry LUT in 0..1 from a curve.
std::array<float, 1024> buildCurveLut(const std::vector<CurvePoint>& points);

// Smooth luminance range weight with feather.
inline float lumaRange(float l, float lo, float hi, float feather) {
    float f = std::max(feather, 0.0001f);
    return smoothstepf(lo - f, lo + f, l) * (1.0f - smoothstepf(hi - f, hi + f, l));
}

// Hue sector weight around center hue (0..1) with width (0..0.5).
inline float hueRange(float h, float center, float width) {
    float d = hueDistance(h, center);
    float f = std::max(width, 0.0001f);
    return 1.0f - smoothstepf(f * 0.5f, f * 1.5f, d);
}

// Soft detail protection based on local luminance.
inline float protectHighlights(float l, float amount) {
    return 1.0f - amount * smoothstepf(0.65f, 1.0f, l);
}
inline float protectShadows(float l, float amount) {
    return 1.0f - amount * (1.0f - smoothstepf(0.0f, 0.35f, l));
}

// Safe per-pixel operations.
inline Vec4 safeColor(const Vec4& c) {
    return {nanGuard(c.r), nanGuard(c.g), nanGuard(c.b), clampf(nanGuard(c.a), 0.0f, 1.0f)};
}

Image makeFloatCopy(const Image& src);

} // namespace cf
