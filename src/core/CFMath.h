// ChromaForge - core math
// Copyright (c) 2026 ChromaForge. MIT licensed (see LICENSES/).
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

namespace cf {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kTwoPi = 6.28318530717958647692f;
constexpr float kHalfPi = 1.57079632679489661923f;
constexpr float kEpsilon = 1.0e-8f;

inline float clampf(float v, float lo, float hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}
inline float saturate(float v) { return clampf(v, 0.0f, 1.0f); }
inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }
inline float invLerpf(float a, float b, float v) {
    return (b - a) > kEpsilon ? (v - a) / (b - a) : 0.0f;
}
inline float smoothstepf(float e0, float e1, float x) {
    if (e1 <= e0) return x >= e1 ? 1.0f : 0.0f;
    float t = saturate((x - e0) / (e1 - e0));
    return t * t * (3.0f - 2.0f * t);
}
inline float smootherstepf(float e0, float e1, float x) {
    if (e1 <= e0) return x >= e1 ? 1.0f : 0.0f;
    float t = saturate((x - e0) / (e1 - e0));
    return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f);
}
inline float luma(float r, float g, float b) {
    return 0.2126f * r + 0.7152f * g + 0.0722f * b;
}
inline float safePow(float x, float p) {
    return std::pow(std::max(x, 0.0f), p);
}
inline float nanGuard(float v) {
    if (!std::isfinite(v)) return 0.0f;
    return v;
}
inline float sq(float v) { return v * v; }

struct Vec2 {
    float x = 0.0f, y = 0.0f;
    Vec2() = default;
    Vec2(float x_, float y_) : x(x_), y(y_) {}
    Vec2 operator+(const Vec2& o) const { return {x + o.x, y + o.y}; }
    Vec2 operator-(const Vec2& o) const { return {x - o.x, y - o.y}; }
    Vec2 operator*(float s) const { return {x * s, y * s}; }
    Vec2 operator/(float s) const { return {x / s, y / s}; }
    Vec2& operator+=(const Vec2& o) { x += o.x; y += o.y; return *this; }
    float length() const { return std::sqrt(x * x + y * y); }
};

struct Vec3 {
    float r = 0.0f, g = 0.0f, b = 0.0f;
    Vec3() = default;
    Vec3(float v) : r(v), g(v), b(v) {}
    Vec3(float r_, float g_, float b_) : r(r_), g(g_), b(b_) {}
    Vec3 operator+(const Vec3& o) const { return {r + o.r, g + o.g, b + o.b}; }
    Vec3 operator-(const Vec3& o) const { return {r - o.r, g - o.g, b - o.b}; }
    Vec3 operator*(const Vec3& o) const { return {r * o.r, g * o.g, b * o.b}; }
    Vec3 operator*(float s) const { return {r * s, g * s, b * s}; }
    Vec3& operator+=(const Vec3& o) { r += o.r; g += o.g; b += o.b; return *this; }
    Vec3& operator*=(float s) { r *= s; g *= s; b *= s; return *this; }
    float luminance() const { return luma(r, g, b); }
};

struct Vec4 {
    float r = 0.0f, g = 0.0f, b = 0.0f, a = 1.0f;
    Vec4() = default;
    Vec4(float r_, float g_, float b_, float a_ = 1.0f) : r(r_), g(g_), b(b_), a(a_) {}
    Vec4(const Vec3& c, float a_ = 1.0f) : r(c.r), g(c.g), b(c.b), a(a_) {}
    Vec3 rgb() const { return {r, g, b}; }
    Vec4 operator+(const Vec4& o) const { return {r + o.r, g + o.g, b + o.b, a + o.a}; }
    Vec4 operator-(const Vec4& o) const { return {r - o.r, g - o.g, b - o.b, a - o.a}; }
    Vec4 operator*(float s) const { return {r * s, g * s, b * s, a * s}; }
    Vec4 operator*(const Vec4& o) const { return {r * o.r, g * o.g, b * o.b, a * o.a}; }
    Vec4& operator+=(const Vec4& o) { r += o.r; g += o.g; b += o.b; a += o.a; return *this; }
    float luminance() const { return luma(r, g, b); }
    bool finite() const { return std::isfinite(r) && std::isfinite(g) && std::isfinite(b) && std::isfinite(a); }
};

inline Vec3 mix(const Vec3& a, const Vec3& b, float t) {
    return {lerpf(a.r, b.r, t), lerpf(a.g, b.g, t), lerpf(a.b, b.b, t)};
}
inline Vec4 mix(const Vec4& a, const Vec4& b, float t) {
    return {lerpf(a.r, b.r, t), lerpf(a.g, b.g, t), lerpf(a.b, b.b, t), lerpf(a.a, b.a, t)};
}
inline float hueDistance(float a, float b) {
    float d = std::fabs(a - b);
    return std::min(d, 1.0f - d);
}

// Hash / random -------------------------------------------------------------
inline uint32_t hash32(uint32_t x) {
    x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16;
    return x;
}
inline uint32_t hashCombine(uint32_t a, uint32_t b) {
    return hash32(a ^ (b + 0x9e3779b9u + (a << 6) + (a >> 2)));
}
inline float hashToFloat(uint32_t h) {
    return (h & 0x00ffffffu) * (1.0f / 16777216.0f);
}
inline float rand01(uint32_t seed, int x, int y, int z = 0) {
    uint32_t h = hashCombine((uint32_t)x, (uint32_t)y);
    h = hashCombine(h, (uint32_t)z);
    h = hashCombine(h, seed);
    return hashToFloat(h);
}

// RGB <-> HSV ---------------------------------------------------------------
inline Vec3 rgbToHsv(const Vec3& c) {
    float mx = std::max(c.r, std::max(c.g, c.b));
    float mn = std::min(c.r, std::min(c.g, c.b));
    float d = mx - mn;
    float h = 0.0f;
    if (d > kEpsilon) {
        if (mx == c.r) h = std::fmod((c.g - c.b) / d, 6.0f);
        else if (mx == c.g) h = (c.b - c.r) / d + 2.0f;
        else h = (c.r - c.g) / d + 4.0f;
        h /= 6.0f;
        if (h < 0.0f) h += 1.0f;
    }
    float s = mx > kEpsilon ? d / mx : 0.0f;
    return {h, s, mx};
}

inline Vec3 hsvToRgb(const Vec3& hsv) {
    float h = hsv.r - std::floor(hsv.r);
    float s = saturate(hsv.g);
    float v = hsv.b;
    float hh = h * 6.0f;
    int i = (int)std::floor(hh);
    float f = hh - i;
    float p = v * (1.0f - s);
    float q = v * (1.0f - s * f);
    float t = v * (1.0f - s * (1.0f - f));
    switch (i % 6) {
        case 0: return {v, t, p};
        case 1: return {q, v, p};
        case 2: return {p, v, t};
        case 3: return {p, q, v};
        case 4: return {t, p, v};
        default: return {v, p, q};
    }
}

// RGB <-> HSL ---------------------------------------------------------------
// The colour wheel works in HSL: the disc is L = 0.5, the brightness ring sets
// L and the saturation ring sets S. Raising the brightness therefore keeps hue
// and saturation (the tint gets lighter) instead of washing the tint out.
inline Vec3 rgbToHsl(const Vec3& c) {
    const float mx = std::max(c.r, std::max(c.g, c.b));
    const float mn = std::min(c.r, std::min(c.g, c.b));
    const float l = (mx + mn) * 0.5f;
    const float d = mx - mn;
    float h = 0.0f;
    float s = 0.0f;
    if (d > kEpsilon) {
        s = l > 0.5f ? d / std::max(kEpsilon, 2.0f - mx - mn) : d / std::max(kEpsilon, mx + mn);
        if (mx == c.r) h = std::fmod((c.g - c.b) / d, 6.0f);
        else if (mx == c.g) h = (c.b - c.r) / d + 2.0f;
        else h = (c.r - c.g) / d + 4.0f;
        h /= 6.0f;
        if (h < 0.0f) h += 1.0f;
    }
    return {h, saturate(s), saturate(l)};
}

inline Vec3 hslToRgb(const Vec3& hsl) {
    const float h = hsl.r - std::floor(hsl.r);
    const float s = saturate(hsl.g);
    const float l = saturate(hsl.b);
    const float c = (1.0f - std::fabs(2.0f * l - 1.0f)) * s;
    const float hh = h * 6.0f;
    const float x = c * (1.0f - std::fabs(std::fmod(hh, 2.0f) - 1.0f));
    float r = 0.0f, g = 0.0f, b = 0.0f;
    if (hh < 1.0f) { r = c; g = x; }
    else if (hh < 2.0f) { r = x; g = c; }
    else if (hh < 3.0f) { g = c; b = x; }
    else if (hh < 4.0f) { g = x; b = c; }
    else if (hh < 5.0f) { r = x; b = c; }
    else { r = c; b = x; }
    const float m = l - c * 0.5f;
    return {saturate(r + m), saturate(g + m), saturate(b + m)};
}

inline float wrapHue(float h) {
    h = std::fmod(h, 1.0f);
    return h < 0.0f ? h + 1.0f : h;
}

// Color wheel: x/y in [-1,1] mapped to RGB hue offset around neutral --------
inline Vec3 colorWheelOffset(float x, float y) {
    // x: red/cyan, y: green/magenta; blue reconstructed for balance.
    Vec3 c{x, y, -(x + y) * 0.5f};
    return c;
}

inline Vec4 clampColor(const Vec4& c, float lo = 0.0f, float hi = 1.0f) {
    return {clampf(c.r, lo, hi), clampf(c.g, lo, hi), clampf(c.b, lo, hi), clampf(c.a, 0.0f, 1.0f)};
}

// Safe pow for negative numbers: preserves sign.
inline float signedPow(float v, float p) {
    if (v >= 0.0f) return std::pow(v, p);
    return -std::pow(-v, p);
}

} // namespace cf
