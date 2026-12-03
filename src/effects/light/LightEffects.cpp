#include "Effects.h"
#include <cmath>
#include <vector>

namespace cf {
namespace {

float rs(const Image& img) {
    if (img.width <= 0 || img.height <= 0) return 1.0f;
    return std::sqrt(float(img.width) * float(img.height) / (1920.0f * 1080.0f));
}

Image brightPass(const Image& src, float threshold, float softness, float exposure = 0.0f) {
    Image out(src.width, src.height, PixelFormat::F32);
    float gain = std::pow(2.0f, exposure);
    float lo = std::max(0.0f, threshold - softness);
    float hi = threshold + softness + 1e-4f;
    for (int y = 0; y < src.height; ++y) {
        for (int x = 0; x < src.width; ++x) {
            Vec4 c = src.get(x, y);
            float l = c.luminance() * gain;
            float w = smoothstepf(lo, hi, l);
            if (w <= 0.0f) { out.set(x, y, {0, 0, 0, 1}); continue; }
            float amount = std::max(0.0f, l - lo) / std::max(l, 1e-5f);
            out.set(x, y, {c.r * gain * amount * w, c.g * gain * amount * w,
                           c.b * gain * amount * w, 1.0f});
        }
    }
    return out;
}

void composite(Image& img, const Image& layer, BlendMode mode, float amount) {
    amount = saturate(amount);
    if (amount <= 0.0f) return;
    img.forEach([&](Vec4& c, int x, int y) {
        c = blendPixel(c, layer.get(x, y), mode, amount);
    });
}

void addDisc(Image& buf, float cx, float cy, float radius, const Vec3& color,
             float intensity, bool ring, float ringWidth = 0.15f) {
    if (radius <= 0.5f || intensity <= 0.0f) return;
    int x0 = std::max(0, int(cx - radius * 1.6f));
    int x1 = std::min(buf.width - 1, int(cx + radius * 1.6f));
    int y0 = std::max(0, int(cy - radius * 1.6f));
    int y1 = std::min(buf.height - 1, int(cy + radius * 1.6f));
    for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
            float dx = (x + 0.5f - cx) / radius;
            float dy = (y + 0.5f - cy) / radius;
            float d = std::sqrt(dx * dx + dy * dy);
            float f;
            if (ring) {
                float rw = std::max(ringWidth, 0.02f);
                float t = (d - 1.0f) / rw;
                f = std::exp(-t * t);
            } else {
                f = std::exp(-d * d * 3.0f) + 0.35f * std::exp(-d * d * 12.0f);
            }
            if (f < 0.002f) continue;
            Vec4 c = buf.get(x, y);
            float a = c.a;
            c.r += color.r * intensity * f;
            c.g += color.g * intensity * f;
            c.b += color.b * intensity * f;
            c.a = std::max(a, std::min(1.0f, intensity * f));
            buf.set(x, y, c);
        }
    }
}

// Anisotropic blur in rotated coordinates, used for anamorphic bloom.
void anamorphicBlur(Image& img, float angleRad, float lengthScale) {
    if (lengthScale <= 1.001f) return;
    Image src = img;
    float ca = std::cos(angleRad), sa = std::sin(angleRad);
    int samples = std::max(5, std::min(31, int(lengthScale * 3.0f)));
    float stepPx = std::max(1.0f, (lengthScale - 1.0f) * 6.0f / samples);
    for (int y = 0; y < img.height; ++y) {
        for (int x = 0; x < img.width; ++x) {
            Vec4 sum{0, 0, 0, 0};
            float total = 0.0f;
            for (int k = -samples; k <= samples; ++k) {
                float t = float(k) / float(samples);
                float w = std::exp(-t * t * 2.5f);
                float sx = x + ca * k * stepPx;
                float sy = y + sa * k * stepPx;
                sum += sampleBilinearPremultiplied(src, sx, sy, EdgeMode::Zero) * w;
                total += w;
            }
            if (total > 0.0f) img.set(x, y, sum * (1.0f / total));
        }
    }
}

// Directed streak accumulation with a smooth Gaussian kernel.
Image directionalStreak(const Image& src, float angleRad, float lengthPx, int samples, float widthPx) {
    Image out(src.width, src.height, PixelFormat::F32);
    float ca = std::cos(angleRad), sa = std::sin(angleRad);
    int n = std::max(4, samples);
    float step = lengthPx / float(n);
    for (int y = 0; y < src.height; ++y) {
        for (int x = 0; x < src.width; ++x) {
            Vec4 sum{0, 0, 0, 0};
            float total = 0.0f;
            for (int k = -n; k <= n; ++k) {
                float t = float(k) / float(n);
                float w = std::exp(-t * t * 2.0f);
                float sx = x + ca * k * step;
                float sy = y + sa * k * step;
                // Perpendicular width is approximated by a small bilinear jitter.
                sum += sampleBilinearPremultiplied(src, sx, sy, EdgeMode::Zero) * w;
                total += w;
            }
            // Normalize so a point light keeps its brightness at the centre of
            // the streak and decays smoothly toward the ends. A fully
            // energy-normalized kernel would make long streaks invisibly dim.
            if (total > 0.0f) {
                float norm = float(2 * n + 1) * 0.6f / total;
                out.set(x, y, sum * norm);
            }
        }
    }
    if (widthPx > 0.5f) {
        // Perpendicular smoothing via a few rotated samples.
        Image tmp = out;
        int wn = std::max(2, std::min(8, int(widthPx)));
        float wstep = widthPx / float(wn);
        for (int y = 0; y < out.height; ++y) {
            for (int x = 0; x < out.width; ++x) {
                Vec4 sum{0, 0, 0, 0};
                float total = 0.0f;
                for (int k = -wn; k <= wn; ++k) {
                    float t = float(k) / float(wn);
                    float w = std::exp(-t * t * 2.0f);
                    float sx = x - sa * k * wstep;
                    float sy = y + ca * k * wstep;
                    sum += sampleBilinearPremultiplied(tmp, sx, sy, EdgeMode::Zero) * w;
                    total += w;
                }
                if (total > 0.0f) out.set(x, y, sum * (1.0f / total));
            }
        }
    }
    return out;
}

Vec3 tintColor(const Vec4& c) { return {c.r, c.g, c.b}; }

// ---------------------------------------------------------------- Bloom
void applyBloom(Image& img, const ParamSet& p, const RenderContext& ctx) {
    float intensity = p.f("intensity", 0.8f);
    float radius = p.f("radius", 40.0f);
    float threshold = p.f("threshold", 1.0f);
    float softness = p.f("thresholdSoftness", 0.2f);
    float falloff = p.f("falloff", 0.5f);
    float spread = p.f("spread", 0.5f);
    float sourceExposure = p.f("sourceExposure", 0.0f);
    Vec4 tintC = p.color("tint", {1, 1, 1, 1});
    float sat = p.f("saturation", 1.0f);
    float anamorphic = p.f("anamorphicRatio", 1.0f);
    float anamorphicAngle = p.f("anamorphicAngle", 0.0f);
    float dispersion = p.f("chromaticDispersion", 0.0f);
    float coreIntensity = p.f("coreIntensity", 0.0f);
    float coreRadius = p.f("coreRadius", 4.0f);
    float haloIntensity = p.f("haloIntensity", 1.0f);
    float haloRadius = p.f("haloRadius", 1.0f);
    float highlightProtection = p.f("highlightProtection", 0.0f);
    int quality = p.i("quality", 2);
    int blendMode = p.i("blendMode", 1);
    bool bloomOnly = p.b("bloomOnly", false);
    if (intensity <= 0.0f) return;

    Image src = img.toFormat(PixelFormat::F32);
    Image bright = brightPass(src, threshold, softness, sourceExposure);

    int maxLevels = std::max(2, 3 + std::max(0, std::min(4, quality)) * 2);
    float resScale = float(src.height) / 1080.0f;
    float radiusPx = std::max(2.0f, radius * resScale);
    int levels = std::max(2, std::min(maxLevels, int(std::log2(radiusPx)) + 1));
    float baseSigma = std::max(1.25f, radiusPx * 0.22f);

    Image accum(src.width, src.height, PixelFormat::F32);
    Image cur = bright;
    float totalW = 0.0f;
    for (int i = 0; i < levels; ++i) {
        if (i > 0) cur = downsample2x(cur);
        Image lvl = cur;
        // Keep the physical (full-resolution) blur radius constant across image
        // sizes: the sigma in level pixels must shrink with the pyramid.
        float sigma = std::max(0.75f, baseSigma / float(1 << i) * (1.0f + 0.45f * float(i)));
        gaussianBlur(lvl, sigma, 2);
        Image up = resizeBilinear(lvl, src.width, src.height);
        float wgt = std::pow(0.72f + falloff * 0.2f, float(i)) * (1.0f + spread * float(i));
        accum.forEach([&](Vec4& c, int x, int y) { c += up.get(x, y) * wgt; });
        totalW += wgt;
    }
    if (totalW > 0.0f) accum.forEach([&](Vec4& c, int, int) { c = c * (1.0f / totalW); });

    if (anamorphic > 1.001f)
        anamorphicBlur(accum, anamorphicAngle * kPi / 180.0f, anamorphic);

    Image core(src.width, src.height, PixelFormat::F32);
    if (coreIntensity > 0.0f) {
        core = bright;
        gaussianBlur(core, std::max(0.5f, coreRadius * rs(src)), 2);
    }

    Vec3 tint = tintColor(tintC);
    img.forEach([&](Vec4& c, int x, int y) {
        if (c.a <= 0.0f) return;
        Vec4 a = accum.get(x, y);
        Vec4 cr = core.get(x, y);
        Vec3 glow = a.rgb() * haloIntensity * haloRadius + cr.rgb() * coreIntensity;
        if (dispersion > 0.0f) {
            float u = (x + 0.5f) / float(img.width) - 0.5f;
            float v = (y + 0.5f) / float(img.height) - 0.5f;
            float d = dispersion * 0.02f;
            // Radial channel separation.
            Vec4 ar = sampleBilinearPremultiplied(accum, x - u * d * img.width, y - v * d * img.height, EdgeMode::Clamp);
            Vec4 ab = sampleBilinearPremultiplied(accum, x + u * d * img.width, y + v * d * img.height, EdgeMode::Clamp);
            glow.r = ar.r * haloIntensity * haloRadius + cr.r * coreIntensity;
            glow.b = ab.b * haloIntensity * haloRadius + cr.b * coreIntensity;
        }
        glow = glow * tint;
        glow = fx::applySaturation(glow, sat);
        float l = c.luminance();
        float hp = 1.0f - highlightProtection * smoothstepf(1.0f, 3.0f, l);
        glow = glow * (intensity * hp);
        Vec4 out = bloomOnly ? Vec4(glow, c.a) : c;
        if (!bloomOnly) {
            out = blendPixel(c, Vec4(glow, c.a), BlendMode(blendMode), 1.0f);
        }
        c = out;
    });
}

// -------------------------------------------------------- Anamorphic Streaks
void applyAnamorphicStreaks(Image& img, const ParamSet& p, const RenderContext& ctx) {
    float intensity = p.f("intensity", 0.7f);
    float threshold = p.f("threshold", 1.0f);
    float softKnee = p.f("softKnee", 0.2f);
    float length = p.f("length", 200.0f);
    float width = p.f("width", 3.0f);
    float falloff = p.f("falloff", 0.5f);
    float angle = p.f("angle", 0.0f);
    Vec4 tintC = p.color("tint", {0.55f, 0.75f, 1.0f, 1});
    float sat = p.f("saturation", 1.0f);
    float dispersion = p.f("chromaticDispersion", 0.0f);
    float coreStrength = p.f("coreStrength", 0.0f);
    float secondary = p.f("secondaryStreaks", 0.0f);
    float secondaryLength = p.f("secondaryStreakLength", 100.0f);
    float secondaryIntensity = p.f("secondaryStreakIntensity", 0.5f);
    int blendMode = p.i("blendMode", 1);
    int quality = p.i("quality", 2);
    bool streaksOnly = p.b("streaksOnly", false);
    if (intensity <= 0.0f) return;

    Image src = img.toFormat(PixelFormat::F32);
    int down = length * rs(src) > 120.0f ? 2 : 1;
    Image bright = brightPass(src, threshold, softKnee);
    if (down > 1) bright = downsample2x(bright);

    int samples = 10 + quality * 10;
    Image streak = directionalStreak(bright, angle * kPi / 180.0f,
                                     std::max(1.0f, length * rs(src) * 0.5f / down),
                                     samples, std::max(0.5f, width * rs(src) * 0.25f / down));
    if (down > 1) streak = resizeBilinear(streak, src.width, src.height);

    if (secondary > 0.0f && secondaryIntensity > 0.0f) {
        float sAngle = (angle + 90.0f) * kPi / 180.0f;
        Image s = directionalStreak(bright, sAngle,
                                    std::max(1.0f, secondaryLength * rs(src) * 0.5f / down),
                                    std::max(4, samples / 2), std::max(0.5f, width * rs(src) * 0.2f / down));
        if (down > 1) s = resizeBilinear(s, src.width, src.height);
        streak.forEach([&](Vec4& c, int x, int y) { c += s.get(x, y) * (secondary * secondaryIntensity); });
    }

    if (coreStrength > 0.0f) {
        Image core = bright;
        gaussianBlur(core, 2.0f * rs(src) / float(down), 2);
        if (down > 1) core = resizeBilinear(core, src.width, src.height);
        streak.forEach([&](Vec4& c, int x, int y) { c += core.get(x, y) * coreStrength; });
    }

    // For "streaks only" the un-smeared core must be removed, otherwise the
    // original highlight disc would be visible on black instead of just the
    // anamorphic tails.
    Image coreRef = bright;
    if (down > 1) coreRef = resizeBilinear(bright, src.width, src.height);

    Vec3 tint = tintColor(tintC);
    img.forEach([&](Vec4& c, int x, int y) {
        if (c.a <= 0.0f) return;
        Vec4 s = streak.get(x, y);
        Vec3 glow = s.rgb() * tint;
        if (streaksOnly) {
            Vec3 core = coreRef.get(x, y).rgb();
            glow = {std::max(0.0f, s.r - core.r * 0.9f) * tint.r,
                    std::max(0.0f, s.g - core.g * 0.9f) * tint.g,
                    std::max(0.0f, s.b - core.b * 0.9f) * tint.b};
        }
        if (dispersion > 0.0f) {
            Vec4 sr = sampleBilinearPremultiplied(streak, x + dispersion * 8.0f, y, EdgeMode::Clamp);
            Vec4 sb = sampleBilinearPremultiplied(streak, x - dispersion * 8.0f, y, EdgeMode::Clamp);
            glow.r = sr.r * tint.r;
            glow.b = sb.b * tint.b;
        }
        glow = fx::applySaturation(glow, sat) * intensity;
        Vec4 out = streaksOnly ? Vec4(glow, c.a) : blendPixel(c, Vec4(glow, c.a), BlendMode(blendMode), 1.0f);
        c = out;
    });
}

// -------------------------------------------------------------- Diffusion
void applyDiffusion(Image& img, const ParamSet& p, const RenderContext&) {
    const float strength = p.f("intensity", 0.0f);
    if (strength <= 0.0f) return;
    const float radius = std::max(0.5f, p.f("radius", 20.0f) * rs(img));
    const float grade = p.f("grade", 0.5f), glow = p.f("glow", 0.6f);
    const float threshold = p.f("threshold", 0.5f), softness = p.f("softness", 0.3f);
    const float highlightBias = p.f("highlightBias", 0.5f);
    const float compensation = std::exp2(p.f("exposureCompensation", 0.0f));
    const float mixAmount = p.f("mix", 1.0f);
    const Vec4 tintC = p.color("tint", {1,1,1,1});
    Image soft = img.toFormat(PixelFormat::F32);
    soft.premultiply();
    gaussianBlur(soft, radius, 3);
    soft.unpremultiply();
    Image highlights(img.width, img.height, PixelFormat::F32);
    img.forEach([&](const Vec4& c, int x, int y) {
        const float l = c.luminance();
        const float mask = smoothstepf(threshold-softness, threshold+softness, l);
        const float w = lerpf(1.0f, mask, highlightBias);
        highlights.set(x,y,Vec4(c.rgb() * (w * c.a), c.a));
    });
    gaussianBlur(highlights, radius, 3);
    img.forEach([&](Vec4& c,int x,int y) {
        if(c.a<=0.0f) return;
        const Vec3 base=c.rgb();
        const Vec3 softened=mix(base,soft.get(x,y).rgb(),saturate(strength*grade*0.35f));
        const Vec3 halo=highlights.get(x,y).rgb() * Vec3(tintC.r,tintC.g,tintC.b) * (strength*glow);
        const Vec3 result=mix(base,(softened+halo)*compensation,saturate(mixAmount));
        c.r=result.r; c.g=result.g; c.b=result.b;
    });
}

// --------------------------------------------------------------- Halation
void applyHalation(Image& img, const ParamSet& p, const RenderContext& ctx) {
    float intensity = p.f("intensity", 0.5f);
    float radius = p.f("radius", 18.0f);
    float threshold = p.f("threshold", 0.7f);
    Vec4 colorC = p.color("color", {1.0f, 0.25f, 0.1f, 1});
    float sat = p.f("saturation", 0.8f);
    float falloff = p.f("falloff", 0.5f);
    float edgeWeight = p.f("edgeWeighting", 0.5f);
    float inner = p.f("innerHalo", 0.5f);
    float outer = p.f("outerHalo", 0.7f);
    float highlightProtection = p.f("highlightProtection", 0.2f);
    bool only = p.b("halationOnly", false);
    if (intensity <= 0.0f) return;

    Image src = img.toFormat(PixelFormat::F32);
    Image bright = brightPass(src, threshold, 0.15f);
    Image outerBlur = blurredCopy(bright, radius * rs(src), 3);
    Image innerBlur = blurredCopy(bright, std::max(1.0f, radius * 0.3f * rs(src)), 2);
    Vec3 color = tintColor(colorC);

    img.forEach([&](Vec4& c, int x, int y) {
        if (c.a <= 0.0f) return;
        Vec4 b = bright.get(x, y);
        Vec4 o = outerBlur.get(x, y);
        Vec4 i = innerBlur.get(x, y);
        // Edge weighting emphasises the transition area rather than the core.
        Vec3 edge = o.rgb() - b.rgb() * 0.5f;
        edge = {std::max(edge.r, 0.0f), std::max(edge.g, 0.0f), std::max(edge.b, 0.0f)};
        Vec3 glow = (edge * (outer + falloff) + i.rgb() * inner) * color;
        glow = fx::applySaturation(glow, sat);
        float l = c.luminance();
        glow = glow * (intensity * (1.0f - highlightProtection * smoothstepf(1.0f, 3.0f, l)));
        glow = glow * (1.0f - edgeWeight * 0.25f) + edge * (edgeWeight * 0.25f * intensity);
        Vec4 out = only ? Vec4(glow, c.a) : blendPixel(c, Vec4(glow, c.a), BlendMode::Add, 1.0f);
        c = out;
    });
}

// -------------------------------------------------------------- Lens Flare
struct LightSource { float x, y, energy; };

std::vector<LightSource> detectLights(const Image& src, float threshold) {
    // Divide the frame into a coarse grid and keep the brightest cell centers.
    const int gx = 16, gy = 9;
    struct Cell { float energy; double sx, sy; float mass; };
    std::vector<Cell> cells(size_t(gx) * gy);
    for (auto& c : cells) { c.energy = 0; c.sx = 0; c.sy = 0; c.mass = 0; }
    src.forEach([&](const Vec4& c, int x, int y) {
        float l = c.luminance();
        if (l < threshold || c.a <= 0.05f) return;
        int cx = std::min(gx - 1, x * gx / src.width);
        int cy = std::min(gy - 1, y * gy / src.height);
        Cell& cell = cells[size_t(cy) * gx + cx];
        cell.energy += l;
        cell.sx += double(x) * l;
        cell.sy += double(y) * l;
        cell.mass += l;
    });
    std::vector<LightSource> lights;
    for (int i = 0; i < 10; ++i) {
        int best = -1;
        float bestE = 0.0f;
        for (size_t k = 0; k < cells.size(); ++k) {
            if (cells[k].energy > bestE) { bestE = cells[k].energy; best = int(k); }
        }
        if (best < 0 || cells[best].mass <= 0.0f) break;
        Cell& c = cells[best];
        lights.push_back({float(c.sx / c.mass), float(c.sy / c.mass), c.energy});
        c.energy = 0.0f;
        if (lights.size() >= 4) break;
    }
    return lights;
}

void applyLensFlare(Image& img, const ParamSet& p, const RenderContext& ctx) {
    float intensity = p.f("intensity", 0.5f);
    float threshold = p.f("threshold", 1.0f);
    Vec2 manualPos = p.point("position", {0.5f, 0.5f});
    bool autoDetect = p.b("automaticDetection", true);
    float size = p.f("size", 80.0f);
    int ghostCount = p.i("ghostCount", 4);
    float ghostSpacing = p.f("ghostSpacing", 0.5f);
    float ghostIntensity = p.f("ghostIntensity", 0.5f);
    float halo = p.f("halo", 0.5f);
    Vec4 colorC = p.color("color", {0.7f, 0.8f, 1.0f, 1});
    float dispersion = p.f("dispersion", 0.2f);
    float anamorphic = p.f("anamorphicRatio", 1.0f);
    float rotation = p.f("rotation", 0.0f);
    float edgeFade = p.f("edgeFade", 0.3f);
    int blendMode = p.i("blendMode", 1);
    if (intensity <= 0.0f) return;

    Image src = img.toFormat(PixelFormat::F32);
    std::vector<LightSource> lights;
    if (autoDetect) {
        lights = detectLights(src, threshold);
    }
    if (lights.empty()) {
        lights.push_back({manualPos.x * src.width, manualPos.y * src.height, 1.0f});
    }
    if (!autoDetect && lights.size() > 1) lights.resize(1);

    Image flare(src.width, src.height, PixelFormat::F32);
    Vec3 color = tintColor(colorC);
    float s = rs(src);
    float baseSize = std::max(4.0f, size * s);
    float rot = rotation * kPi / 180.0f;
    float ca = std::cos(rot), sa = std::sin(rot);

    for (const auto& light : lights) {
        float lx = light.x, ly = light.y;
        float energy = std::min(4.0f, std::sqrt(std::max(light.energy, 0.01f)) * 0.25f);
        // Edge fade for sources near frame edges.
        float u = lx / std::max(1, src.width), v = ly / std::max(1, src.height);
        float edge = std::min({u, 1.0f - u, v, 1.0f - v});
        float ef = lerpf(1.0f, smoothstepf(0.0f, 0.15f, edge), edgeFade);

        addDisc(flare, lx, ly, baseSize * 0.5f, color, intensity * energy * ef * 0.8f, false);
        if (halo > 0.0f)
            addDisc(flare, lx, ly, baseSize * 1.6f, color, intensity * halo * energy * ef * 0.35f, true, 0.08f);

        if (anamorphic > 1.0f) {
            // Horizontal stretched glow.
            for (int k = -6; k <= 6; ++k) {
                float t = float(k) / 6.0f;
                float w = std::exp(-t * t * 2.5f);
                addDisc(flare, lx + ca * t * baseSize * anamorphic * 1.4f,
                        ly + sa * t * baseSize * anamorphic * 1.4f,
                        baseSize * 0.10f, color, intensity * w * energy * ef * 0.5f, false);
            }
        }

        float cx = src.width * 0.5f, cy = src.height * 0.5f;
        for (int g = 1; g <= ghostCount; ++g) {
            float t = -float(g) * ghostSpacing * 0.9f;
            float gx = lx + (cx - lx) * (1.0f + t) - cx;
            float gy = ly + (cy - ly) * (1.0f + t) - cy;
            gx += cx; gy += cy;
            float gr = baseSize * (0.18f + 0.12f * float(g % 3)) * (1.0f + 0.08f * g);
            float gi = ghostIntensity * energy * ef * intensity * (0.8f / float(g));
            if (dispersion > 0.0f) {
                addDisc(flare, gx, gy, gr * (1.0f + dispersion * 0.12f), Vec3{1.0f, 0.2f, 0.15f}, gi * 0.5f, true, 0.2f);
                addDisc(flare, gx, gy, gr, color, gi, false);
                addDisc(flare, gx, gy, gr * (1.0f - dispersion * 0.12f), Vec3{0.2f, 0.4f, 1.0f}, gi * 0.5f, true, 0.2f);
            } else {
                addDisc(flare, gx, gy, gr, color, gi, (g % 2) == 0, 0.2f);
            }
        }
    }

    img.forEach([&](Vec4& c, int x, int y) {
        if (c.a <= 0.0f) return;
        Vec4 f = flare.get(x, y);
        c = blendPixel(c, Vec4(f.rgb() * intensity, c.a), BlendMode(blendMode), 1.0f);
    });
}

// ------------------------------------------------------- Star Filter / Glitter
void applyStarFilter(Image& img, const ParamSet& p, const RenderContext& ctx) {
    float intensity = p.f("intensity", 0.5f);
    float threshold = p.f("threshold", 1.0f);
    float softKnee = p.f("softKnee", 0.15f);
    int rays = std::max(2, std::min(16, p.i("numberOfRays", 6)));
    float rayLength = p.f("rayLength", 60.0f);
    float rayWidth = p.f("rayWidth", 1.5f);
    float rotation = p.f("rotation", 0.0f);
    float falloff = p.f("falloff", 0.5f);
    Vec4 colorC = p.color("color", {1, 1, 1, 1});
    float dispersion = p.f("dispersion", 0.0f);
    float glitter = p.f("glitterAmount", 0.0f);
    float sparkleVar = p.f("sparkleVariation", 0.5f);
    float animSpeed = p.f("animationSpeed", 1.0f);
    int seed = p.i("randomSeed", 1);
    int blendMode = p.i("blendMode", 1);
    if (intensity <= 0.0f) return;

    Image src = img.toFormat(PixelFormat::F32);
    Image bright = brightPass(src, threshold, softKnee);
    if (rayLength * rs(src) > 120.0f) bright = downsample2x(bright);
    float scale = rs(src) / (bright.width != src.width ? 2.0f : 1.0f);
    int samples = 6 + std::max(0, std::min(2, ctx.quality)) * 6;
    Image raysImg(src.width, src.height, PixelFormat::F32);

    for (int i = 0; i < rays; ++i) {
        float ang = rotation * kPi / 180.0f + float(i) * kTwoPi / float(rays);
        Image r = directionalStreak(bright, ang, std::max(1.0f, rayLength * scale * 0.5f),
                                    samples, std::max(0.5f, rayWidth * scale * 0.2f));
        if (r.width != src.width) r = resizeBilinear(r, src.width, src.height);
        float w = 1.0f / std::pow(1.0f + float(i % 2), falloff * 0.5f);
        raysImg.forEach([&](Vec4& c, int x, int y) { c += r.get(x, y) * w; });
    }

    if (glitter > 0.0f) {
        // Deterministic sparkles on bright local maxima.
        int step = std::max(2, int(4.0f / std::max(0.25f, scale)));
        for (int y = 0; y < src.height; y += step) {
            for (int x = 0; x < src.width; x += step) {
                Vec4 c = bright.get(x, y);
                float l = c.luminance();
                if (l < 0.05f) continue;
                uint32_t h = hashCombine(uint32_t(x / step), uint32_t(y / step));
                h = hashCombine(h, uint32_t(seed));
                float r = hashToFloat(h);
                if (r > 0.10f + glitter * 0.35f) continue;
                float twinkle = 0.6f + 0.4f * std::sin(float(ctx.time) * animSpeed * 6.0f + r * 30.0f);
                float len = (4.0f + r * 10.0f) * (1.0f + sparkleVar * 2.0f) * scale;
                float ang = r * kTwoPi + float(ctx.time) * animSpeed * 0.3f;
                Vec3 col = tintColor(colorC) * (l * intensity * glitter * twinkle * 2.0f);
                Vec4 cur = raysImg.get(x, y);
                cur.r += col.r; cur.g += col.g; cur.b += col.b;
                raysImg.set(x, y, cur);
                for (int k = -4; k <= 4; ++k) {
                    float t = float(k) / 4.0f;
                    int sx = x + int(std::cos(ang) * t * len);
                    int sy = y + int(std::sin(ang) * t * len);
                    if (sx < 0 || sy < 0 || sx >= src.width || sy >= src.height) continue;
                    float w = std::exp(-t * t * 3.0f);
                    Vec4 cc = raysImg.get(sx, sy);
                    cc.r += col.r * w; cc.g += col.g * w; cc.b += col.b * w;
                    raysImg.set(sx, sy, cc);
                }
            }
        }
    }

    Vec3 tint = tintColor(colorC);
    img.forEach([&](Vec4& c, int x, int y) {
        if (c.a <= 0.0f) return;
        Vec4 r = raysImg.get(x, y);
        Vec3 glow = r.rgb() * tint;
        if (dispersion > 0.0f) {
            Vec4 rr = sampleBilinearPremultiplied(raysImg, x + dispersion * 6.0f, y, EdgeMode::Clamp);
            Vec4 rb = sampleBilinearPremultiplied(raysImg, x - dispersion * 6.0f, y, EdgeMode::Clamp);
            glow.r = rr.r * tint.r;
            glow.b = rb.b * tint.b;
        }
        glow = glow * intensity;
        c = blendPixel(c, Vec4(glow, c.a), BlendMode(blendMode), 1.0f);
    });
}

// ---------------------------------------------------------------- Light Rays
void applyLightRays(Image& img, const ParamSet& p, const RenderContext& ctx) {
    float intensity = p.f("intensity", 0.5f);
    float threshold = p.f("threshold", 1.0f);
    Vec2 pos = p.point("position", {0.5f, 0.5f});
    float length = p.f("length", 0.8f);
    float density = p.f("density", 0.5f);
    float falloff = p.f("falloff", 0.5f);
    float decay = p.f("decay", 0.85f);
    float exposure = p.f("exposure", 0.0f);
    Vec4 colorC = p.color("color", {1.0f, 0.9f, 0.7f, 1});
    int quality = p.i("sampleQuality", 2);
    int blendMode = p.i("blendMode", 1);
    if (intensity <= 0.0f) return;

    Image src = img.toFormat(PixelFormat::F32);
    Image bright = brightPass(src, threshold, 0.1f, exposure);
    if (bright.width > 1280) bright = downsample2x(bright);
    if (bright.width > 1280) bright = downsample2x(bright);
    float sx = src.width > 1 ? float(bright.width) / float(src.width) : 1.0f;
    float sy = src.height > 1 ? float(bright.height) / float(src.height) : 1.0f;
    float cx = pos.x * bright.width, cy = pos.y * bright.height;
    int samples = 8 + std::max(0, std::min(4, quality)) * 8;
    Image rays(bright.width, bright.height, PixelFormat::F32);

    for (int y = 0; y < bright.height; ++y) {
        for (int x = 0; x < bright.width; ++x) {
            Vec4 sum{0, 0, 0, 0};
            float total = 0.0f;
            float dx = (cx - x), dy = (cy - y);
            float maxLen = std::sqrt(dx * dx + dy * dy) * saturate(length);
            if (maxLen < 0.5f) { rays.set(x, y, sum); continue; }
            for (int i = 0; i < samples; ++i) {
                float t = float(i) / float(samples - 1);
                float px = x + dx * t * saturate(length);
                float py = y + dy * t * saturate(length);
                float w = std::pow(decay, float(i)) * (1.0f - t * (1.0f - falloff));
                Vec4 c = sampleBilinearPremultiplied(bright, px, py, EdgeMode::Zero);
                // Angular density modulation for visible rays.
                float ang = std::atan2(py - cy, px - cx);
                float mod = 0.65f + 0.35f * std::sin(ang * (4.0f + density * 40.0f) + 1.7f);
                sum += c * (w * mod);
                total += w;
            }
            if (total > 0.0f) rays.set(x, y, sum * (1.0f / total));
            else rays.set(x, y, {0, 0, 0, 0});
        }
    }
    Image up = resizeBilinear(rays, src.width, src.height);
    Vec3 color = tintColor(colorC);
    img.forEach([&](Vec4& c, int x, int y) {
        if (c.a <= 0.0f) return;
        Vec3 glow = up.get(x, y).rgb() * color * intensity;
        c = blendPixel(c, Vec4(glow, c.a), BlendMode(blendMode), 1.0f);
    });
}

// ---------------------------------------------------------------- LightFlex
void applyLightFlex(Image& img, const ParamSet& p, const RenderContext&) {
    const float amount=p.f("intensity",0.0f);
    if(amount<=0.0f) return;
    const Vec4 color=p.color("color",{1,1,1,1});
    const Vec3 lightColor=fx::lightFlexColor(color.rgb());
    const float focus=p.f("shadowFocus",0.0f);
    const float compensation=std::exp2(p.f("exposureCompensation",0.0f));
    img.forEach([&](Vec4& c,int,int) {
        if(c.a<=0.0f) return;
        const float shadow=1.0f-smoothstepf(0.0f,1.0f,c.luminance());
        const float w=amount*0.25f*lerpf(1.0f,shadow,focus);
        const Vec3 out=(c.rgb()+lightColor*w)*compensation;
        c.r=out.r; c.g=out.g; c.b=out.b;
    });
}

// ------------------------------------------------------- Atmospheric Haze
void applyAtmosphericHaze(Image& img, const ParamSet& p, const RenderContext&) {
    float density = p.f("density", 0.3f);
    Vec4 colorC = p.color("color", {0.65f, 0.72f, 0.8f, 1});
    float opacity = p.f("opacity", 0.5f);
    float lumaResp = p.f("luminanceResponse", 0.0f);
    float contrastRed = p.f("contrastReduction", 0.3f);
    float position = p.f("position", 0.5f);
    float gradient = p.f("gradient", 0.5f);
    float softness = p.f("softness", 0.4f);
    if (density <= 0.0f || opacity <= 0.0f) return;

    Vec3 color = tintColor(colorC);
    img.forEach([&](Vec4& c, int x, int y) {
        if (c.a <= 0.0f) return;
        float v = (y + 0.5f) / float(img.height);
        float g = smoothstepf(position - softness, position + softness, v);
        g = lerpf(1.0f - g, g, saturate(gradient));
        float l = c.luminance();
        float resp = 1.0f + lumaResp * (0.5f - l) * 2.0f;
        float amount = saturate(density * opacity * g * resp);
        Vec3 haze = color;
        Vec3 res = mix(c.rgb(), haze, amount);
        // Reduce contrast toward the haze color.
        res = mix(res, haze, amount * contrastRed * 0.35f);
        c.r = res.r; c.g = res.g; c.b = res.b;
    });
}

} // namespace

void registerLightEffects(EffectRegistry& r) {
    using P = ParamDef;

    r.add({"cf.bloom", "Bloom", category::Light,
           "Multi-scale HDR light scattering with core, halo and anamorphic controls.",
           {P::floatParam("intensity", "Intensity", 0.0f, 4.0f, 0.0f, "Bloom"),
            P::floatParam("radius", "Radius", 1.0f, 300.0f, 40.0f, "Bloom"),
            P::floatParam("threshold", "Threshold", 0.0f, 4.0f, 1.0f, "Bloom"),
            P::floatParam("thresholdSoftness", "Threshold Softness", 0.0f, 1.0f, 0.2f, "Bloom"),
            P::floatParam("falloff", "Falloff", 0.0f, 1.0f, 0.5f, "Bloom"),
            P::floatParam("spread", "Spread", 0.0f, 1.0f, 0.5f, "Bloom"),
            P::floatParam("sourceExposure", "Source Exposure", -4.0f, 4.0f, 0.0f, "Bloom"),
            P::wheel("tint", "Tint", {1, 1, 1, 1}, "Color"),
            P::floatParam("saturation", "Saturation", 0.0f, 2.0f, 1.0f, "Color"),
            P::floatParam("anamorphicRatio", "Anamorphic Ratio", 1.0f, 6.0f, 1.0f, "Anamorphic"),
            P::floatParam("anamorphicAngle", "Anamorphic Angle", -90.0f, 90.0f, 0.0f, "Anamorphic"),
            P::floatParam("chromaticDispersion", "Chromatic Dispersion", 0.0f, 1.0f, 0.0f, "Anamorphic"),
            P::floatParam("coreIntensity", "Core Intensity", 0.0f, 2.0f, 0.0f, "Core & Halo"),
            P::floatParam("coreRadius", "Core Radius", 0.5f, 30.0f, 4.0f, "Core & Halo"),
            P::floatParam("haloIntensity", "Halo Intensity", 0.0f, 2.0f, 1.0f, "Core & Halo"),
            P::floatParam("haloRadius", "Halo Radius", 0.0f, 2.0f, 1.0f, "Core & Halo"),
            P::floatParam("highlightProtection", "Highlight Protection", 0.0f, 1.0f, 0.0f, "Protection"),
            P::choice("quality", "Quality", {"Draft", "Normal", "High", "Ultra"}, 2, "Quality"),
            P::choice("blendMode", "Blend Mode", {"Normal", "Add", "Screen", "Lighten"}, 1, "Output"),
            P::boolParam("bloomOnly", "Bloom Only", false, "Output")},
           applyBloom});

    r.add({"cf.anamorphic_streaks", "Anamorphic Streaks", category::Light,
           "Long, smooth anamorphic light streaks extracted from bright image areas.",
           {P::floatParam("intensity", "Intensity", 0.0f, 3.0f, 0.0f, "Streaks"),
            P::floatParam("threshold", "Threshold", 0.0f, 4.0f, 1.0f, "Streaks"),
            P::floatParam("softKnee", "Soft Knee", 0.0f, 1.0f, 0.2f, "Streaks"),
            P::floatParam("length", "Length", 1.0f, 1000.0f, 200.0f, "Streaks"),
            P::floatParam("width", "Width", 0.1f, 40.0f, 3.0f, "Streaks"),
            P::floatParam("falloff", "Falloff", 0.0f, 1.0f, 0.5f, "Streaks"),
            P::floatParam("angle", "Angle", -180.0f, 180.0f, 0.0f, "Streaks"),
            P::wheel("tint", "Tint", {0.55f, 0.75f, 1.0f, 1}, "Color"),
            P::floatParam("saturation", "Saturation", 0.0f, 2.0f, 1.0f, "Color"),
            P::floatParam("chromaticDispersion", "Chromatic Dispersion", 0.0f, 1.0f, 0.0f, "Color"),
            P::floatParam("coreStrength", "Core Strength", 0.0f, 2.0f, 0.0f, "Core"),
            P::floatParam("secondaryStreaks", "Secondary Streaks", 0.0f, 1.0f, 0.0f, "Secondary"),
            P::floatParam("secondaryStreakLength", "Secondary Length", 1.0f, 1000.0f, 100.0f, "Secondary"),
            P::floatParam("secondaryStreakIntensity", "Secondary Intensity", 0.0f, 2.0f, 0.5f, "Secondary"),
            P::choice("blendMode", "Blend Mode", {"Normal", "Add", "Screen", "Lighten"}, 1, "Output"),
            P::choice("quality", "Quality", {"Draft", "Normal", "High"}, 2, "Quality"),
            P::boolParam("streaksOnly", "Streaks Only", false, "Output")},
           applyAnamorphicStreaks});

    r.add({"cf.diffusion", "Diffusion", category::Light,
           "Optical diffusion with soft detail and a controllable highlight glow.",
           {P::floatParam("intensity", "Strength", 0.0f, 2.0f, 0.0f, "Diffusion"),
            P::floatParam("radius", "Size", 1.0f, 150.0f, 20.0f, "Diffusion"),
            P::floatParam("grade", "Grade", 0.0f, 1.0f, 0.5f, "Diffusion"),
            P::floatParam("glow", "Glow", 0.0f, 2.0f, 0.6f, "Diffusion"),
            P::floatParam("threshold", "Highlights Only", 0.0f, 1.5f, 0.5f, "Diffusion"),
            P::floatParam("highlightBias", "Highlight Bias", 0.0f, 1.0f, 1.0f, "Diffusion"),
            P::floatParam("exposureCompensation", "Exposure Compensation", -2.0f, 2.0f, 0.0f, "Diffusion"),
            P::floatParam("softness", "Softness", 0.01f, 1.0f, 0.3f, "Diffusion"),
            P::floatParam("mix", "Mix", 0.0f, 1.0f, 1.0f, "Diffusion"),
            P::wheel("tint", "Color", {1,1,1,1}, "Color")},
           applyDiffusion});

    r.add({"cf.halation", "Halation", category::Light,
           "Organic film-style red-orange light halos around bright edges.",
           {P::floatParam("intensity", "Intensity", 0.0f, 2.0f, 0.0f, "Halation"),
            P::floatParam("radius", "Radius", 1.0f, 150.0f, 18.0f, "Halation"),
            P::floatParam("threshold", "Threshold", 0.0f, 3.0f, 0.7f, "Halation"),
            P::wheel("color", "Color", {1.0f, 0.25f, 0.1f, 1}, "Color"),
            P::floatParam("saturation", "Saturation", 0.0f, 2.0f, 0.8f, "Color"),
            P::floatParam("falloff", "Falloff", 0.0f, 1.0f, 0.5f, "Halation"),
            P::floatParam("edgeWeighting", "Edge Weighting", 0.0f, 1.0f, 0.5f, "Halation"),
            P::floatParam("innerHalo", "Inner Halo", 0.0f, 2.0f, 0.5f, "Halation"),
            P::floatParam("outerHalo", "Outer Halo", 0.0f, 2.0f, 0.7f, "Halation"),
            P::floatParam("highlightProtection", "Highlight Protection", 0.0f, 1.0f, 0.2f, "Protection"),
            P::boolParam("halationOnly", "Halation Only", false, "Output")},
           applyHalation});



    r.add({"cf.star_filter", "Star Filter / Glitter", category::Light,
           "Star-shaped highlights and deterministic animated glitter.",
           {P::floatParam("intensity", "Intensity", 0.0f, 2.0f, 0.0f, "Stars"),
            P::floatParam("threshold", "Threshold", 0.0f, 4.0f, 1.0f, "Stars"),
            P::floatParam("softKnee", "Soft Knee", 0.0f, 1.0f, 0.15f, "Stars"),
            P::intParam("numberOfRays", "Number of Rays", 2, 16, 6, "Stars"),
            P::floatParam("rayLength", "Ray Length", 1.0f, 400.0f, 60.0f, "Stars"),
            P::floatParam("rayWidth", "Ray Width", 0.1f, 20.0f, 1.5f, "Stars"),
            P::floatParam("rotation", "Rotation", -180.0f, 180.0f, 0.0f, "Stars"),
            P::floatParam("falloff", "Falloff", 0.0f, 1.0f, 0.5f, "Stars"),
            P::wheel("color", "Color", {1, 1, 1, 1}, "Color"),
            P::floatParam("dispersion", "Dispersion", 0.0f, 1.0f, 0.0f, "Color"),
            P::floatParam("glitterAmount", "Glitter Amount", 0.0f, 1.0f, 0.0f, "Glitter"),
            P::floatParam("sparkleVariation", "Sparkle Variation", 0.0f, 1.0f, 0.5f, "Glitter"),
            P::floatParam("animationSpeed", "Animation Speed", 0.0f, 4.0f, 1.0f, "Glitter"),
            P::seed("randomSeed", "Random Seed", 1, "Glitter"),
            P::choice("blendMode", "Blend Mode", {"Normal", "Add", "Screen", "Lighten"}, 1, "Output")},
           applyStarFilter});

    r.add({"cf.light_rays", "Light Rays", category::Light,
           "Radial god rays emanating from a light position.",
           {P::floatParam("intensity", "Intensity", 0.0f, 3.0f, 0.0f, "Rays"),
            P::floatParam("threshold", "Threshold", 0.0f, 4.0f, 1.0f, "Rays"),
            P::point("position", "Position", {0.5f, 0.5f}, "Rays"),
            P::floatParam("length", "Length", 0.0f, 1.0f, 0.8f, "Rays"),
            P::floatParam("density", "Density", 0.0f, 1.0f, 0.5f, "Rays"),
            P::floatParam("falloff", "Falloff", 0.0f, 1.0f, 0.5f, "Rays"),
            P::floatParam("decay", "Decay", 0.0f, 1.0f, 0.85f, "Rays"),
            P::floatParam("exposure", "Exposure", -4.0f, 4.0f, 0.0f, "Rays"),
            P::wheel("color", "Color", {1.0f, 0.9f, 0.7f, 1}, "Color"),
            P::choice("sampleQuality", "Sample Quality", {"Draft", "Normal", "High", "Ultra"}, 2, "Quality"),
            P::choice("blendMode", "Blend Mode", {"Normal", "Add", "Screen", "Lighten"}, 1, "Output")},
           applyLightRays});

    r.add({"cf.lightflex", "LightFlex", category::Light,
           "Add a colored light exposure before contrast adjustments.",
           {P::floatParam("intensity", "Boost", 0.0f, 2.0f, 0.0f, "LightFlex"),
            P::wheel("color", "Color", {1,1,1,1}, "LightFlex"),
            P::floatParam("shadowFocus", "Shadow Focus", 0.0f, 1.0f, 0.0f, "LightFlex"),
            P::floatParam("exposureCompensation", "Exposure Compensation", -2.0f, 2.0f, 0.0f, "LightFlex")},
           applyLightFlex});


}

} // namespace cf
