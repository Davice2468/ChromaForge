#include "Effects.h"
#include "../../engine/CubeLut.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace cf {
namespace {

// ---------------------------------------------------------------- film noise
static inline float filmNoise(float x, float y, uint32_t seed) {
    int ix = int(std::floor(x));
    int iy = int(std::floor(y));
    float fx = x - ix;
    float fy = y - iy;
    fx = fx * fx * (3.0f - 2.0f * fx);
    fy = fy * fy * (3.0f - 2.0f * fy);
    float a = rand01(seed, ix, iy);
    float b = rand01(seed, ix + 1, iy);
    float c = rand01(seed, ix, iy + 1);
    float d = rand01(seed, ix + 1, iy + 1);
    return lerpf(lerpf(a, b, fx), lerpf(c, d, fx), fy);
}

static inline float filmFbm(float x, float y, uint32_t seed, int octaves) {
    float v = 0.0f, amp = 0.5f, freq = 1.0f, norm = 0.0f;
    for (int i = 0; i < octaves; ++i) {
        v += filmNoise(x * freq, y * freq, seed + uint32_t(i) * 131u) * amp;
        norm += amp;
        amp *= 0.5f;
        freq *= 2.03f;
    }
    return norm > 0.0f ? v / norm : 0.5f;
}

static inline float resFactor(const Image& img) {
    if (img.width <= 0 || img.height <= 0) return 1.0f;
    return std::sqrt(float(img.width) * float(img.height) / (1920.0f * 1080.0f));
}

// ------------------------------------------------------------ 3-Strip Process
void applyThreeStrip(Image& img, const ParamSet& p, const RenderContext&) {
    const float amount = clampf(p.f("amount", 0.0f) / 10.0f, -1.0f, 1.0f);
    const float strength = clampf(p.f("strength", 1.0f), 0.0f, 1.0f);
    const float exposure = std::exp2(p.f("exposureCompensation", 0.0f));
    if (strength <= 0.0f || (std::fabs(amount) < 1e-6f && exposure == 1.0f)) return;
    img.forEach([&](Vec4& c, int, int) {
        if (c.a <= 0.0f) return;
        const Vec3 base = c.rgb();
        // A smooth, bounded film-density curve fitted to a same-frame
        // reference comparison. Process the separations identically to avoid
        // the exaggerated color shifts caused by extra channel separation.
        const float slope = std::exp(-amount * 0.926f);
        const float offset = -amount * 0.4533f;
        auto density = [&](float x) {
            if (x <= 0.0f || x >= 1.0f) return x;
            const float odds = std::pow(x / (1.0f - x), slope) * std::exp(offset);
            return odds / (1.0f + odds);
        };
        Vec3 dye{density(base.r), density(base.g), density(base.b)};
        Vec3 out = mix(base, dye * exposure, strength);
        c.r = out.r; c.g = out.g; c.b = out.b;
    });
}

// ------------------------------------------------------------- Color Reversal
void applyColorReversal(Image& img, const ParamSet& p, const RenderContext&) {
    float strength = p.f("strength", 0.7f);
    float contrast = p.f("contrast", 0.35f);
    float saturation = p.f("saturation", 1.2f);
    float bias = p.f("colorBias", 0.0f);          // -1 cool .. +1 warm
    float highlightCompression = p.f("highlightCompression", 0.35f);
    float shadowResponse = p.f("shadowResponse", 0.2f);
    if (strength <= 0.0f) return;

    auto slideCurve = [&](float v) {
        // Slide film: crisp toe, linear midrange, compressed shoulder.
        float x = saturate(v);
        float s = x * x * (3.0f - 2.0f * x);
        x = lerpf(x, s, saturate(contrast) * 0.55f);
        if (x > 0.6f && highlightCompression > 0.0f) {
            float t = smoothstepf(0.6f, 1.0f, x);
            float comp = 0.6f + (x - 0.6f) * (1.0f - highlightCompression * 0.55f);
            x = lerpf(x, comp, t);
        }
        // Deepen the toe while keeping detail.
        if (shadowResponse > 0.0f) {
            x = lerpf(x, std::pow(x, 1.0f + shadowResponse * 0.6f), 1.0f - smoothstepf(0.0f, 0.35f, x));
        }
        return x;
    };

    Vec3 warm{1.0f + bias * 0.06f, 1.0f + bias * 0.015f, 1.0f - bias * 0.06f};
    img.forEach([&](Vec4& c, int, int) {
        if (c.a <= 0.0f) return;
        Vec3 base = c.rgb();
        Vec3 v{slideCurve(base.r) * warm.r, slideCurve(base.g) * warm.g, slideCurve(base.b) * warm.b};
        v = fx::applySaturation(v, saturation);
        // Reversal film separates cyan shadows from warm highlights.
        float l = v.luminance();
        float sw = 1.0f - smoothstepf(0.0f, 0.4f, l);
        v.b += sw * 0.02f;
        v.r -= sw * 0.012f;
        Vec3 res = mix(base, v, saturate(strength));
        c.r = res.r; c.g = res.g; c.b = res.b;
    });
}

// -------------------------------------------------------------- Bleach Bypass
void applyBleachBypass(Image& img, const ParamSet& p, const RenderContext&) {
    float strength = p.f("strength", 0.7f);
    float saturation = p.f("saturation", 0.35f);
    float contrast = p.f("contrast", 0.35f);
    float silver = p.f("silverRetention", 0.6f);
    float blackLevel = p.f("blackLevel", 0.0f);
    float highlightResp = p.f("highlightResponse", 0.4f);
    if (strength <= 0.0f) return;

    img.forEach([&](Vec4& c, int, int) {
        if (c.a <= 0.0f) return;
        Vec3 base = c.rgb();
        float l = base.luminance();
        // Desaturated silver image.
        Vec3 mono{l, l, l};
        Vec3 desat = fx::applySaturation(base, saturation);
        desat = mix(desat, mono, saturate(silver) * 0.55f);

        // Silver retention re-injects luminance structure on top.
        Vec3 silverLayer = fx::contrastCurve(mono, contrast * 1.2f, 0.5f);
        float detail = silverLayer.r - l;
        desat = desat + Vec3(detail * saturate(silver) * 0.8f);

        desat = fx::contrastCurve(desat, contrast, 0.45f);
        if (blackLevel > 0.0f) {
            desat = Vec3{std::max(desat.r, blackLevel), std::max(desat.g, blackLevel), std::max(desat.b, blackLevel)};
        }
        // Slightly cool shadows and neutral, hot highlights.
        float hl = smoothstepf(0.7f, 1.1f, l);
        desat.b += hl * highlightResp * 0.015f;
        desat.r -= hl * highlightResp * 0.01f;
        Vec3 res = mix(base, desat, saturate(strength));
        c.r = res.r; c.g = res.g; c.b = res.b;
    });
}

// ---------------------------------------------------------------- Film Grain
void applyFilmGrain(Image& img, const ParamSet& p, const RenderContext& ctx) {
    float amount = p.f("amount", 0.35f);
    float grainSize = p.f("grainSize", 2.0f);
    float softness = p.f("grainSoftness", 0.5f);
    float shadowGrain = p.f("shadowGrain", 0.7f);
    float midGrain = p.f("midtoneGrain", 1.0f);
    float highlightGrain = p.f("highlightGrain", 0.4f);
    float colorGrain = p.f("colorGrain", 0.25f);
    bool monochrome = p.b("monochrome", false);
    float animSpeed = p.f("animationSpeed", 1.0f);
    int seed = p.i("randomSeed", 1);
    int character = p.i("filmCharacter", 1);
    if (amount <= 0.0f) return;

    float rscale = resFactor(img);
    float cell = std::max(1.0f, grainSize * rscale);
    // Deterministic per-frame seed. Static when animation speed is zero.
    float frameTime = std::max(0.0f, animSpeed) * float(ctx.time) * 24.0f;
    uint32_t frameSeed = uint32_t(int(std::floor(frameTime)));
    uint32_t baseSeed = hashCombine(uint32_t(seed) + 0x51ed270bu, frameSeed);

    // Character shapes the grain distribution.
    float octaveWeights[3] = {0.55f, 0.30f, 0.15f};
    float clump = 0.0f;
    switch (character) {
        case 0: // Fine
            octaveWeights[0] = 0.72f; octaveWeights[1] = 0.22f; octaveWeights[2] = 0.06f;
            break;
        case 2: // Coarse
            octaveWeights[0] = 0.42f; octaveWeights[1] = 0.36f; octaveWeights[2] = 0.22f;
            clump = 0.25f;
            break;
        case 3: // Vintage
            octaveWeights[0] = 0.46f; octaveWeights[1] = 0.34f; octaveWeights[2] = 0.20f;
            clump = 0.45f;
            break;
        default: // Classic
            break;
    }

    float invCell = 1.0f / cell;

    img.forEach([&](Vec4& c, int x, int y) {
        if (c.a <= 0.0f) return;
        float u = (x + 0.5f) * invCell;
        float v = (y + 0.5f) * invCell;

        float n0 = filmNoise(u, v, baseSeed);
        float n1 = filmNoise(u * 1.0f / 2.7f, v * 1.0f / 2.7f, baseSeed + 7u);
        float n2 = filmNoise(u * 1.0f / 6.1f, v * 1.0f / 6.1f, baseSeed + 19u);
        float n = n0 * octaveWeights[0] + n1 * octaveWeights[1] + n2 * octaveWeights[2];
        n = (n - 0.5f) * 2.0f;

        // Softness blends smooth value noise with sharper, finer noise.
        float fine = rand01(baseSeed, x, y) * 2.0f - 1.0f;
        n = lerpf(fine, n, saturate(softness));

        // Clumping in vintage/coarse film.
        if (clump > 0.0f) {
            float c1 = filmNoise(u * 0.35f, v * 0.35f, baseSeed + 31u);
            n = lerpf(n, n * (0.6f + c1 * 0.8f), clump);
        }

        float l = c.luminance();
        float sw = 1.0f - smoothstepf(0.0f, 0.30f, l);
        float hw = smoothstepf(0.65f, 1.0f, l);
        float mw = std::max(0.0f, 1.0f - sw - hw);
        float wsum = sw * shadowGrain + mw * midGrain + hw * highlightGrain;
        float wnorm = std::max(0.0001f, sw + mw + hw);
        float weight = wsum / wnorm;
        float k = amount * 0.20f * weight;

        if (monochrome) {
            float g = n * k;
            c.r += g; c.g += g; c.b += g;
        } else {
            // Per-channel decorrelated grain weighted toward the green channel,
            // like real silver halide layers.
            float gr = rand01(baseSeed + 101u, x, y) * 2.0f - 1.0f;
            float gg = rand01(baseSeed + 211u, x, y) * 2.0f - 1.0f;
            float gb = rand01(baseSeed + 307u, x, y) * 2.0f - 1.0f;
            float mono = n;
            float cg = saturate(colorGrain);
            c.r += lerpf(mono, gr, cg) * k;
            c.g += lerpf(mono, gg, cg) * k * 1.12f;
            c.b += lerpf(mono, gb, cg) * k;
        }
    });
}

// ------------------------------------------------------------------ Gradient
void applyGradient(Image& img, const ParamSet& p, const RenderContext&) {
    int type = p.i("gradientType", 0);
    Vec4 startC = p.color("startColor", {0, 0, 0, 1});
    Vec4 endC = p.color("endColor", {1, 1, 1, 1});
    float startPos = p.f("startPosition", 0.0f);
    float endPos = p.f("endPosition", 1.0f);
    float angle = p.f("angle", 0.0f) * kPi / 180.0f;
    float opacity = p.f("opacity", 1.0f);
    float feather = p.f("feather", 0.0f);
    int blendMode = p.i("blendMode", 0);
    bool multiStop = p.b("multiStop", false);

    if (opacity <= 0.0f) return;
    float a0 = std::min(startPos, endPos);
    float a1 = std::max(startPos, endPos);
    if (a1 - a0 < 1e-5f) a1 = a0 + 1e-5f;

    std::vector<GradientStop> stops;
    if (multiStop) {
        stops = p.gradient("stops");
        std::sort(stops.begin(), stops.end(), [](const GradientStop& a, const GradientStop& b) {
            return a.position < b.position;
        });
    }
    if (stops.size() < 2) {
        GradientStop s0{a0, startC}, s1{a1, endC};
        stops = {s0, s1};
    }

    auto sample = [&](float t) -> Vec4 {
        t = saturate(t);
        if (t <= stops.front().position) return stops.front().color;
        if (t >= stops.back().position) return stops.back().color;
        size_t i = 0;
        while (i + 1 < stops.size() && stops[i + 1].position < t) ++i;
        const auto& s0 = stops[i];
        const auto& s1 = stops[i + 1];
        float d = std::max(s1.position - s0.position, 1e-6f);
        return mix(s0.color, s1.color, saturate((t - s0.position) / d));
    };

    float ca = std::cos(angle), sa = std::sin(angle);
    float aspect = img.height > 0 ? float(img.width) / float(img.height) : 1.0f;
    float f = std::max(feather, 0.0001f);
    BlendMode bm = BlendMode(std::max(0, std::min(int(blendModeNames().size()) - 1, blendMode)));

    img.forEach([&](Vec4& c, int x, int y) {
        float u = (x + 0.5f) / float(img.width) - 0.5f;
        float v = (y + 0.5f) / float(img.height) - 0.5f;
        float t = 0.0f;
        switch (type) {
            case 1: { // Radial
                float d = std::sqrt((u * aspect) * (u * aspect) + v * v);
                t = clampf(d / 0.7071f, 0.0f, 1.0f);
                break;
            }
            case 2: { // Angle / conic
                t = (std::atan2(v, u * aspect) + kPi) / kTwoPi;
                break;
            }
            case 3: { // Diamond
                float d = std::fabs(u * aspect) + std::fabs(v);
                t = clampf(d / 0.8f, 0.0f, 1.0f);
                break;
            }
            default: { // Linear
                t = (u * ca + v * sa) + 0.5f;
                break;
            }
        }
        t = saturate((t - a0) / std::max(a1 - a0, 1e-5f));
        // Feather eases the normalized transition for a gentler falloff.
        if (feather > 0.0f) {
            float eased = t * t * (3.0f - 2.0f * t);
            t = saturate(lerpf(t, eased, saturate(feather * 3.0f)));
        }
        Vec4 g = sample(t);
        Vec4 layer{g.r, g.g, g.b, g.a * opacity};
        if (blendMode == 0) {
            c.r = lerpf(c.r, layer.r, opacity * g.a);
            c.g = lerpf(c.g, layer.g, opacity * g.a);
            c.b = lerpf(c.b, layer.b, opacity * g.a);
            c.a = lerpf(c.a, std::max(c.a, layer.a), opacity);
        } else {
            c = blendPixel(c, layer, bm, opacity * g.a);
        }
    });
}

// -------------------------------------------------------------------- Dither
void applyDither(Image& img, const ParamSet& p, const RenderContext& ctx) {
    float amount = p.f("amount", 1.0f);
    int pattern = p.i("pattern", 1);
    float scale = p.f("scale", 1.0f);
    int temporal = p.i("temporalBehavior", 0);
    int seed = p.i("randomSeed", 1);
    if (amount <= 0.0f) return;

    int frame = 0;
    if (temporal == 1) frame = ctx.frame;
    else if (temporal == 2) frame = int(std::floor(ctx.time * 24.0f)) * 17;

    static const int bayer4[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
    static const int bayer8[64] = {
         0, 32,  8, 40,  2, 34, 10, 42,
        48, 16, 56, 24, 50, 18, 58, 26,
        12, 44,  4, 36, 14, 46,  6, 38,
        60, 28, 52, 20, 62, 30, 54, 22,
         3, 35, 11, 43,  1, 33,  9, 41,
        51, 19, 59, 27, 49, 17, 57, 25,
        15, 47,  7, 39, 13, 45,  5, 37,
        63, 31, 55, 23, 61, 29, 53, 21};

    float cellSize = std::max(1.0f, scale * resFactor(img));
    float inv = 1.0f / std::max(0.0001f, 255.0f);
    float amplitude = amount * inv;

    img.forEach([&](Vec4& c, int x, int y) {
        int sx = int(float(x) / cellSize);
        int sy = int(float(y) / cellSize);
        if (pattern == 4) {
            float spacing = std::max(3.0f, scale * 4.0f * resFactor(img));
            float fx = std::fmod(float(x)+0.5f, spacing)/spacing-0.5f;
            float fy = std::fmod(float(y)+0.5f, spacing)/spacing-0.5f;
            float luminance = clampf(0.2126f*c.r+0.7152f*c.g+0.0722f*c.b,0.0f,1.0f);
            float radius = 0.68f*std::sqrt(1.0f-luminance);
            float tone = fx*fx+fy*fy <= radius*radius ? 0.0f : 1.0f;
            float mixAmount=clampf(amount/4.0f,0.0f,1.0f);
            c.r=lerpf(c.r,tone,mixAmount); c.g=lerpf(c.g,tone,mixAmount); c.b=lerpf(c.b,tone,mixAmount);
            return;
        }
        if(temporal != 0 && (pattern==0 || pattern==1)) { sx+=frame; sy+=frame*3; }
        float t = 0.0f;
        switch (pattern) {
            case 0: t = (float(bayer4[(sy & 3) * 4 + (sx & 3)]) + 0.5f) / 16.0f; break;
            case 1: t = (float(bayer8[(sy & 7) * 8 + (sx & 7)]) + 0.5f) / 64.0f; break;
            case 2: { // Interleaved gradient noise (blue-noise-ish)
                float fx = float(sx) + 0.5f;
                float fy = float(sy) + 0.5f + float(frame) * 5.588238f;
                float ign = std::fmod(52.9829189f * std::fmod(0.06711056f * fx + 0.00583715f * fy, 1.0f), 1.0f);
                t = ign;
                break;
            }
            default: { // Determinstic hash noise
                uint32_t h = hashCombine(hashCombine(uint32_t(sx), uint32_t(sy)), uint32_t(seed) + uint32_t(frame) * 7919u);
                t = hashToFloat(h);
                break;
            }
        }
        if (pattern <= 2) {
            const float levels = std::max(2.0f, std::round(255.0f / (1.0f + amount * 8.0f)));
            auto quantize = [&](float v) { return v < 0.0f || v > 1.0f ? v : clampf(std::floor(v*levels+t)/levels,0.0f,1.0f); };
            c.r=quantize(c.r); c.g=quantize(c.g); c.b=quantize(c.b);
        } else {
            float offset = (t - 0.5f) * amplitude;
            c.r += offset; c.g += offset; c.b += offset;
        }
    });
}

// ------------------------------------------------------------- Cinematic Bars
void applyCinematicBars(Image& img, const ParamSet& p, const RenderContext&) {
    int ratioIndex = p.i("aspectRatio", 7);
    float customRatio = p.f("customRatio", 2.39f);
    float extraSize = p.f("barSize", 0.0f);
    Vec4 barC = p.color("barColor", {0, 0, 0, 1});
    float opacity = p.f("opacity", 1.0f);
    float verticalOffset = p.f("verticalOffset", 0.0f);
    bool transparent = p.b("transparentBars", false);
    if (ratioIndex == 7) return; // Off
    if (opacity <= 0.0f && !transparent) return;

    static const float ratios[6] = {1.85f, 2.00f, 2.20f, 2.35f, 2.39f, 2.76f};
    float ratio = ratioIndex >= 0 && ratioIndex < 6 ? ratios[ratioIndex] : customRatio;
    ratio = std::max(0.5f, ratio);

    float imageAspect = img.height > 0 ? float(img.width) / float(img.height) : 1.0f;
    float contentHeight = float(img.height);
    if (imageAspect < ratio) contentHeight = float(img.width) / ratio;
    float barTotal = std::max(0.0f, (float(img.height) - contentHeight) * 0.5f);
    barTotal += extraSize * float(img.height) * 0.5f;
    float shift = verticalOffset * float(img.height) * 0.5f;

    float top = clampf(barTotal - shift, 0.0f, float(img.height));
    float bottom = clampf(barTotal + shift, 0.0f, float(img.height));

    Vec3 bc{barC.r, barC.g, barC.b};
    img.forEach([&](Vec4& c, int x, int y) {
        float py = float(y) + 0.5f;
        float cover = 0.0f;
        if (py < top) cover = 1.0f;
        else if (py > float(img.height) - bottom) cover = 1.0f;
        if (cover <= 0.0f) return;
        // One-pixel anti-aliased edge.
        float edgeDist = std::min(std::fabs(py - top), std::fabs(py - (float(img.height) - bottom)));
        cover = std::min(cover, clampf(edgeDist, 0.0f, 1.0f));
        if (transparent) {
            c.a = lerpf(c.a, 0.0f, cover);
            c.r *= (1.0f - cover);
            c.g *= (1.0f - cover);
            c.b *= (1.0f - cover);
        } else {
            float k = cover * saturate(opacity);
            c.r = lerpf(c.r, bc.r, k);
            c.g = lerpf(c.g, bc.g, k);
            c.b = lerpf(c.b, bc.b, k);
        }
        (void)x;
    });
}

} // namespace

void registerFilmEffects(EffectRegistry& r) {
    using P = ParamDef;

    r.add({"cf.three_strip", "3-Strip Process", category::Film,
           "Three color separations and dye-inspired film response.",
           {P::floatParam("strength", "Strength", 0.0f, 1.0f, 1.0f, "Look"),
            P::floatParam("amount", "Amount", -10.0f, 10.0f, 0.0f, "Look"),
            P::floatParam("exposureCompensation", "Exposure Compensation", -2.0f, 2.0f, 0.0f, "Look")},
           applyThreeStrip, 3});





    r.add({"cf.film_grain", "Film Grain", category::Film,
           "Organic, resolution-consistent and time-deterministic film grain.",
           {P::floatParam("amount", "Amount", 0.0f, 2.0f, 0.0f, "Grain"),
            P::floatParam("grainSize", "Grain Size", 0.25f, 12.0f, 2.0f, "Grain"),
            P::floatParam("grainSoftness", "Grain Softness", 0.0f, 1.0f, 0.5f, "Grain"),
            P::floatParam("shadowGrain", "Shadow Grain", 0.0f, 2.0f, 0.7f, "Response"),
            P::floatParam("midtoneGrain", "Midtone Grain", 0.0f, 2.0f, 1.0f, "Response"),
            P::floatParam("highlightGrain", "Highlight Grain", 0.0f, 2.0f, 0.4f, "Response"),
            P::floatParam("colorGrain", "Color Grain", 0.0f, 1.0f, 0.25f, "Color"),
            P::boolParam("monochrome", "Monochrome", false, "Color"),
            P::floatParam("animationSpeed", "Animation Speed", 0.0f, 4.0f, 1.0f, "Animation"),
            P::seed("randomSeed", "Random Seed", 1, "Animation"),
            P::choice("filmCharacter", "Film Character", {"Fine", "Classic", "Coarse", "Vintage"}, 1, "Character")},
           applyFilmGrain});

    r.add({"cf.gradient", "Gradient", category::Film,
           "Linear, radial, conic and diamond gradient overlays with multiple stops.",
           {P::choice("gradientType", "Gradient Type", {"Linear", "Radial", "Angle", "Diamond"}, 0, "Gradient"),
            P::wheel("startColor", "Start Color", {0, 0, 0, 1}, "Gradient"),
            P::wheel("endColor", "End Color", {1, 1, 1, 1}, "Gradient"),
            P::floatParam("startPosition", "Start Position", 0.0f, 1.0f, 0.0f, "Gradient"),
            P::floatParam("endPosition", "End Position", 0.0f, 1.0f, 1.0f, "Gradient"),
            P::floatParam("angle", "Angle", -180.0f, 180.0f, 0.0f, "Gradient"),
            P::floatParam("opacity", "Opacity", 0.0f, 1.0f, 0.0f, "Gradient"),
            P::floatParam("feather", "Feather", 0.0f, 0.5f, 0.0f, "Gradient"),
            P::choice("blendMode", "Blend Mode",
                      {"Normal", "Add", "Screen", "Multiply", "Overlay", "Soft Light", "Hard Light", "Lighten", "Darken", "Difference"},
                      0, "Output"),
            P::boolParam("multiStop", "Use Multi-Stop Gradient", false, "Multi-Stop"),
            P::gradient("stops", "Gradient Stops",
                        {{0.0f, {0, 0, 0, 1}}, {0.5f, {0.35f, 0.35f, 0.35f, 1}}, {1.0f, {1, 1, 1, 1}}},
                        "Multi-Stop")},
           applyGradient});



    r.add({"cf.cube_lut", "Cube LUT", category::Film,
           "Apply a 1D or 3D .cube LUT and create custom looks with grading controls.",
           {P::text("lutPath", "LUT File", "", "LUT"),
            P::floatParam("exposure", "Exposure", -3.0f, 3.0f, 0.0f, "Basic"),
            P::floatParam("contrast", "Contrast", -1.0f, 1.0f, 0.0f, "Basic"),
            P::floatParam("saturation", "Saturation", 0.0f, 2.0f, 1.0f, "Basic"),
            P::floatParam("warmth", "Warmth", -1.0f, 1.0f, 0.0f, "Basic"),
            P::floatParam("tint", "Tint", -1.0f, 1.0f, 0.0f, "Basic"),
            P::floatParam("highlights", "Highlights", -1.0f, 1.0f, 0.0f, "Tone"),
            P::floatParam("shadows", "Shadows", -1.0f, 1.0f, 0.0f, "Tone"),
            P::floatParam("whites", "Whites", -1.0f, 1.0f, 0.0f, "Tone"),
            P::floatParam("blacks", "Blacks", -1.0f, 1.0f, 0.0f, "Tone"),
            P::floatParam("fade", "Fade", 0.0f, 1.0f, 0.0f, "Tone"),
            P::floatParam("gamma", "Gamma", 0.25f, 4.0f, 1.0f, "Tone"),
            P::floatParam("vibrance", "Vibrance", -1.0f, 1.0f, 0.0f, "Color"),
            P::floatParam("hue", "Hue", -180.0f, 180.0f, 0.0f, "Color"),
            P::floatParam("redGain", "Red Gain", -1.0f, 1.0f, 0.0f, "Channels"),
            P::floatParam("greenGain", "Green Gain", -1.0f, 1.0f, 0.0f, "Channels"),
            P::floatParam("blueGain", "Blue Gain", -1.0f, 1.0f, 0.0f, "Channels")}, applyCubeLut});


}

} // namespace cf
