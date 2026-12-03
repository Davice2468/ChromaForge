#include "EffectUtils.h"
#include <cstring>

namespace cf {

Image makeFloatCopy(const Image& src) {
    return src.toFormat(PixelFormat::F32);
}

static inline int clampIndex(int v, int lo, int hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

Vec4 sampleBilinear(const Image& img, float x, float y, EdgeMode mode) {
    if (img.empty()) return {0, 0, 0, 0};
    // Pixel centers at integer coordinates.
    float fx = x, fy = y;
    int x0 = (int)std::floor(fx);
    int y0 = (int)std::floor(fy);
    float tx = fx - x0;
    float ty = fy - y0;

    auto fetch = [&](int px, int py) -> Vec4 {
        switch (mode) {
            case EdgeMode::Zero:
                if (px < 0 || py < 0 || px >= img.width || py >= img.height) return {0, 0, 0, 0};
                break;
            case EdgeMode::Mirror: {
                int w = img.width, h = img.height;
                if (w <= 1) px = 0;
                else {
                    int period = 2 * w;
                    px = ((px % period) + period) % period;
                    if (px >= w) px = period - 1 - px;
                }
                if (h <= 1) py = 0;
                else {
                    int period = 2 * h;
                    py = ((py % period) + period) % period;
                    if (py >= h) py = period - 1 - py;
                }
                break;
            }
            case EdgeMode::Wrap:
                if (img.width > 0) px = ((px % img.width) + img.width) % img.width;
                if (img.height > 0) py = ((py % img.height) + img.height) % img.height;
                break;
            case EdgeMode::Clamp:
            default:
                px = clampIndex(px, 0, img.width - 1);
                py = clampIndex(py, 0, img.height - 1);
                break;
        }
        return img.get(px, py);
    };

    Vec4 c00 = fetch(x0, y0), c10 = fetch(x0 + 1, y0);
    Vec4 c01 = fetch(x0, y0 + 1), c11 = fetch(x0 + 1, y0 + 1);
    Vec4 a = mix(c00, c10, tx);
    Vec4 b = mix(c01, c11, tx);
    return mix(a, b, ty);
}

Vec4 sampleBilinearPremultiplied(const Image& img, float x, float y, EdgeMode mode) {
    if (img.empty()) return {0, 0, 0, 0};
    float fx = x, fy = y;
    int x0 = (int)std::floor(fx);
    int y0 = (int)std::floor(fy);
    float tx = fx - x0;
    float ty = fy - y0;

    auto fetch = [&](int px, int py) -> Vec4 {
        switch (mode) {
            case EdgeMode::Zero:
                if (px < 0 || py < 0 || px >= img.width || py >= img.height) return {0, 0, 0, 0};
                break;
            case EdgeMode::Mirror: {
                int w = img.width, h = img.height;
                if (w <= 1) px = 0;
                else {
                    int period = 2 * w;
                    px = ((px % period) + period) % period;
                    if (px >= w) px = period - 1 - px;
                }
                if (h <= 1) py = 0;
                else {
                    int period = 2 * h;
                    py = ((py % period) + period) % period;
                    if (py >= h) py = period - 1 - py;
                }
                break;
            }
            case EdgeMode::Wrap:
                if (img.width > 0) px = ((px % img.width) + img.width) % img.width;
                if (img.height > 0) py = ((py % img.height) + img.height) % img.height;
                break;
            case EdgeMode::Clamp:
            default:
                px = clampIndex(px, 0, img.width - 1);
                py = clampIndex(py, 0, img.height - 1);
                break;
        }
        Vec4 c = img.get(px, py);
        c.r *= c.a; c.g *= c.a; c.b *= c.a;
        return c;
    };

    Vec4 c00 = fetch(x0, y0), c10 = fetch(x0 + 1, y0);
    Vec4 c01 = fetch(x0, y0 + 1), c11 = fetch(x0 + 1, y0 + 1);
    Vec4 a = mix(c00, c10, tx);
    Vec4 b = mix(c01, c11, tx);
    Vec4 r = mix(a, b, ty);
    if (r.a > 1e-6f) { r.r /= r.a; r.g /= r.a; r.b /= r.a; }
    return r;
}

// The blur passes run on every glow/halation/diffusion frame, so they read and
// write the float buffer directly instead of going through Image::get/Image::set
// (which performs a format switch and bounds check per channel access).
void boxBlurH(Image& img, int radius) {
    if (radius < 1 || img.empty()) return;
    if (img.format != PixelFormat::F32) img = img.toFormat(PixelFormat::F32);
    const int w = img.width, h = img.height;
    const int r = std::min(radius, 2048);
    const float norm = 1.0f / float(2 * r + 1);
    float* base = reinterpret_cast<float*>(img.data.data());
    std::vector<float> tmp(size_t(w) * 4);
    for (int y = 0; y < h; ++y) {
        float* row = base + size_t(y) * size_t(w) * 4;
        std::memcpy(tmp.data(), row, sizeof(float) * size_t(w) * 4);
        const float* line = tmp.data();
        float sr = 0, sg = 0, sb = 0, sa = 0;
        for (int k = -r; k <= r; ++k) {
            const float* p = line + size_t(clampIndex(k, 0, w - 1)) * 4;
            sr += p[0]; sg += p[1]; sb += p[2]; sa += p[3];
        }
        for (int x = 0; x < w; ++x) {
            float* o = row + size_t(x) * 4;
            o[0] = sr * norm; o[1] = sg * norm; o[2] = sb * norm; o[3] = sa * norm;
            const float* add = line + size_t(clampIndex(x + r + 1, 0, w - 1)) * 4;
            const float* sub = line + size_t(clampIndex(x - r, 0, w - 1)) * 4;
            sr += add[0] - sub[0];
            sg += add[1] - sub[1];
            sb += add[2] - sub[2];
            sa += add[3] - sub[3];
        }
    }
}

void boxBlurV(Image& img, int radius) {
    if (radius < 1 || img.empty()) return;
    if (img.format != PixelFormat::F32) img = img.toFormat(PixelFormat::F32);
    const int w = img.width, h = img.height;
    const int r = std::min(radius, 2048);
    const float norm = 1.0f / float(2 * r + 1);
    float* base = reinterpret_cast<float*>(img.data.data());
    const size_t stride = size_t(w) * 4;
    std::vector<float> tmp(size_t(h) * 4);
    for (int x = 0; x < w; ++x) {
        float* col = base + size_t(x) * 4;
        for (int y = 0; y < h; ++y)
            std::memcpy(tmp.data() + size_t(y) * 4, col + size_t(y) * stride, sizeof(float) * 4);
        const float* line = tmp.data();
        float sr = 0, sg = 0, sb = 0, sa = 0;
        for (int k = -r; k <= r; ++k) {
            const float* p = line + size_t(clampIndex(k, 0, h - 1)) * 4;
            sr += p[0]; sg += p[1]; sb += p[2]; sa += p[3];
        }
        for (int y = 0; y < h; ++y) {
            float* o = col + size_t(y) * stride;
            o[0] = sr * norm; o[1] = sg * norm; o[2] = sb * norm; o[3] = sa * norm;
            const float* add = line + size_t(clampIndex(y + r + 1, 0, h - 1)) * 4;
            const float* sub = line + size_t(clampIndex(y - r, 0, h - 1)) * 4;
            sr += add[0] - sub[0];
            sg += add[1] - sub[1];
            sb += add[2] - sub[2];
            sa += add[3] - sub[3];
        }
    }
}

void gaussianBlur(Image& img, float radius, int passes) {
    if (radius <= 0.0f || img.empty()) return;
    if (img.format != PixelFormat::F32) img = img.toFormat(PixelFormat::F32);
    // Work premultiplied.
    img.premultiply();
    int r = std::max(1, int(std::round(radius * 0.55f)));
    passes = std::max(1, std::min(passes, 4));
    for (int p = 0; p < passes; ++p) {
        boxBlurH(img, r);
        boxBlurV(img, r);
    }
    img.unpremultiply();
}

Image blurredCopy(const Image& src, float radius, int passes) {
    Image out = src.toFormat(PixelFormat::F32);
    gaussianBlur(out, radius, passes);
    return out;
}

Image downsample2x(const Image& src) {
    Image out(std::max(1, src.width / 2), std::max(1, src.height / 2), PixelFormat::F32);
    for (int y = 0; y < out.height; ++y) {
        for (int x = 0; x < out.width; ++x) {
            Vec4 sum{0, 0, 0, 0};
            float count = 0.0f;
            for (int oy = 0; oy < 2; ++oy) {
                for (int ox = 0; ox < 2; ++ox) {
                    int sx = std::min(src.width - 1, x * 2 + ox);
                    int sy = std::min(src.height - 1, y * 2 + oy);
                    Vec4 c = src.get(sx, sy);
                    c.r *= c.a; c.g *= c.a; c.b *= c.a;
                    sum += c;
                    count += 1.0f;
                }
            }
            sum = sum * (1.0f / count);
            if (sum.a > 1e-6f) { sum.r /= sum.a; sum.g /= sum.a; sum.b /= sum.a; }
            out.set(x, y, sum);
        }
    }
    return out;
}

Image resizeBilinear(const Image& src, int w, int h) {
    Image out(std::max(1, w), std::max(1, h), PixelFormat::F32);
    if (src.empty()) return out;
    float sx = float(src.width) / float(out.width);
    float sy = float(src.height) / float(out.height);
    for (int y = 0; y < out.height; ++y) {
        for (int x = 0; x < out.width; ++x) {
            float ix = (x + 0.5f) * sx - 0.5f;
            float iy = (y + 0.5f) * sy - 0.5f;
            out.set(x, y, sampleBilinearPremultiplied(src, ix, iy, EdgeMode::Clamp));
        }
    }
    return out;
}

float evaluateCurve(const std::vector<CurvePoint>& points, float x) {
    if (points.empty()) return x;
    if (points.size() == 1) return points.front().y;
    x = saturate(x);
    if (x <= points.front().x) return points.front().y;
    if (x >= points.back().x) return points.back().y;

    size_t i = 0;
    while (i + 1 < points.size() && points[i + 1].x < x) ++i;
    if (i + 1 >= points.size()) return points.back().y;
    const auto& p0 = points[i];
    const auto& p1 = points[i + 1];
    float dx = std::max(p1.x - p0.x, 1e-6f);
    float t = (x - p0.x) / dx;

    // Catmull-Rom style tangents, clamped for monotonicity in x. Endpoints use
    // the adjacent chord, so a two-point curve stays a straight line instead of
    // easing into an S-shape (that used to bend the neutral curve).
    auto slope = [&](size_t idx) -> float {
        const size_t n = points.size();
        if (idx == 0) {
            float dx0 = points[1].x - points[0].x;
            return dx0 < 1e-6f ? 0.0f : (points[1].y - points[0].y) / dx0;
        }
        if (idx >= n - 1) {
            float dx0 = points[n - 1].x - points[n - 2].x;
            return dx0 < 1e-6f ? 0.0f : (points[n - 1].y - points[n - 2].y) / dx0;
        }
        float x0 = points[idx - 1].x, x1 = points[idx + 1].x;
        if (x1 - x0 < 1e-6f) return 0.0f;
        return (points[idx + 1].y - points[idx - 1].y) / (x1 - x0);
    };
    float m0 = slope(i) * dx;
    float m1 = slope(i + 1) * dx;
    float t2 = t * t, t3 = t2 * t;
    float h00 = 2 * t3 - 3 * t2 + 1;
    float h10 = t3 - 2 * t2 + t;
    float h01 = -2 * t3 + 3 * t2;
    float h11 = t3 - t2;
    return h00 * p0.y + h10 * m0 + h01 * p1.y + h11 * m1;
}

std::array<float, 1024> buildCurveLut(const std::vector<CurvePoint>& points) {
    std::array<float, 1024> lut{};
    for (int i = 0; i < 1024; ++i) lut[i] = evaluateCurve(points, i / 1023.0f);
    return lut;
}

} // namespace cf
