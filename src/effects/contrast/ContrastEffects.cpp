#include "Effects.h"
#include <cmath>

namespace cf {
namespace {

float resScale(const Image& img) {
    if (img.width <= 0 || img.height <= 0) return 1.0f;
    return std::sqrt(float(img.width) * float(img.height) / (1920.0f * 1080.0f));
}

int blurRadius(float radius1080, const Image& img, const RenderContext& ctx) {
    float s = resScale(img);
    return std::max(1, int(std::round(radius1080 * s)));
}

// ---------------------------------------------------------------- Pop
void applyPop(Image& img, const ParamSet& p, const RenderContext& ctx) {
    float strength = p.f("strength", 0.8f);
    float size = p.f("detailSize", 1.0f);
    float smallAmt = p.f("smallDetails", 0.8f);
    float mediumAmt = p.f("mediumDetails", 0.55f);
    float largeAmt = p.f("largeDetails", 0.3f);
    float contrast = p.f("contrast", 0.0f);
    float edgeProtection = p.f("edgeProtection", 0.35f);
    float haloSuppression = p.f("haloSuppression", 0.4f);
    float noiseProtection = p.f("noiseProtection", 0.2f);
    float shadowProtection = p.f("shadowProtection", 0.1f);
    float highlightProtection = p.f("highlightProtection", 0.1f);
    float preserveDetail = p.f("preserveDetail", 0.0f);
    if (std::fabs(strength) <= 1e-6f) return;

    Image src = img.toFormat(PixelFormat::F32);
    float baseR = 1.5f * std::max(size, 0.1f);
    Image b1 = blurredCopy(src, baseR, 2);
    Image b2 = blurredCopy(src, baseR * 3.0f, 2);
    Image b3 = blurredCopy(src, baseR * 8.0f, 2);

    img.forEach([&](Vec4& c, int x, int y) {
        if (c.a <= 0.0f) return;
        Vec4 s = src.get(x, y);
        Vec4 l1 = b1.get(x, y), l2 = b2.get(x, y), l3 = b3.get(x, y);
        Vec3 small{s.r - l1.r, s.g - l1.g, s.b - l1.b};
        Vec3 med{l1.r - l2.r, l1.g - l2.g, l1.b - l2.b};
        Vec3 large{l2.r - l3.r, l2.g - l3.g, l2.b - l3.b};
        Vec3 detail = small * smallAmt + med * mediumAmt + large * largeAmt;
        float l = s.luminance();

        // Protect flat areas and existing noise from amplification.
        float localContrast = std::fabs(small.luminance()) + std::fabs(med.luminance()) + std::fabs(large.luminance());
        float noiseGate = smoothstepf(noiseProtection * 0.02f, noiseProtection * 0.09f + 0.005f, localContrast);
        float edgeGate = 1.0f - edgeProtection * smoothstepf(0.25f, 0.9f, localContrast);
        float haloGate = 1.0f - haloSuppression * smoothstepf(0.12f, 0.6f, localContrast);
        float shadowGate = 1.0f - shadowProtection * (1.0f - smoothstepf(0.0f, 0.25f, l));
        float highGate = 1.0f - highlightProtection * smoothstepf(0.8f, 1.0f, l);
        float detailGate = 1.0f - preserveDetail * smoothstepf(0.01f, 0.20f, std::fabs(small.luminance()));
        float gate = strength * noiseGate * edgeGate * haloGate * shadowGate * highGate * detailGate;

        Vec3 res{s.r + detail.r * gate, s.g + detail.g * gate, s.b + detail.b * gate};
        res = fx::contrastCurve(res, contrast, 0.45f);
        c.r = res.r; c.g = res.g; c.b = res.b;
    });
}

// ---------------------------------------------------------------- Clarity
void applyClarity(Image& img, const ParamSet& p, const RenderContext& ctx) {
    float clarity = p.f("clarity", 0.5f);
    float radius = p.f("radius", 24.0f);
    float midFocus = p.f("midtoneFocus", 0.7f);
    float contrast = p.f("contrast", 0.0f);
    float haloSup = p.f("haloSuppression", 0.5f);
    float edgeProt = p.f("edgeProtection", 0.3f);
    if (clarity <= 0.0f) return;

    Image src = img.toFormat(PixelFormat::F32);
    Image blur = blurredCopy(src, radius * resScale(src) / 4.0f, 3);
    img.forEach([&](Vec4& c, int x, int y) {
        if (c.a <= 0.0f) return;
        Vec4 s = src.get(x, y);
        Vec4 b = blur.get(x, y);
        Vec3 diff{s.r - b.r, s.g - b.g, s.b - b.b};
        float l = s.luminance();
        float midW = lerpf(1.0f, lumaRange(l, 0.08f, 0.85f, 0.25f), midFocus);
        float diffL = std::fabs(diff.luminance());
        float haloGate = 1.0f - haloSup * smoothstepf(0.15f, 0.6f, diffL);
        float edgeGate = 1.0f - edgeProt * smoothstepf(0.2f, 0.8f, diffL);
        float gate = clarity * midW * haloGate * edgeGate;
        Vec3 res{s.r + diff.r * gate, s.g + diff.g * gate, s.b + diff.b * gate};
        res = fx::contrastCurve(res, contrast, 0.45f);
        c.r = res.r; c.g = res.g; c.b = res.b;
    });
}

// ---------------------------------------------------------------- Deflare
void applyDeflare(Image& img, const ParamSet& p, const RenderContext& ctx) {
    float amount = p.f("amount", 0.5f);
    float hazeRemoval = p.f("hazeRemoval", 0.5f);
    float blackRecovery = p.f("blackRecovery", 0.3f);
    float colorRecovery = p.f("colorRecovery", 0.3f);
    float contrast = p.f("contrast", 0.1f);
    float highlightProtection = p.f("highlightProtection", 0.5f);
    if (amount <= 0.0f) return;

    Image src = img.toFormat(PixelFormat::F32);
    // Estimate the low-frequency veil and the darkest local channel (dark
    // channel prior) to remove glare without inventing detail.
    Image veil = blurredCopy(src, 40.0f * resScale(src) / 4.0f, 3);
    img.forEach([&](Vec4& c, int x, int y) {
        if (c.a <= 0.0f) return;
        Vec4 s = src.get(x, y);
        Vec4 v = veil.get(x, y);
        float dark = std::min({s.r, s.g, s.b});
        float l = s.luminance();
        float hp = highlightProtection * smoothstepf(0.8f, 1.4f, l);
        float strength = amount * (1.0f - hp * 0.7f);
        float veilL = std::min(v.luminance(), dark * 1.5f + 0.02f);
        float remove = veilL * strength * (0.5f + hazeRemoval);
        Vec3 res{s.r - remove, s.g - remove, s.b - remove};

        // Black recovery: pull the deepest values back toward true black.
        float blackFloor = (1.0f - smoothstepf(0.0f, 0.22f, l)) * blackRecovery;
        res = res - Vec3(blackFloor * 0.08f * (1.0f - l));

        // Recover color that was washed out by uniform glare.
        float sat = 1.0f + colorRecovery * 0.35f * (1.0f - smoothstepf(0.6f, 1.2f, l));
        res = fx::applySaturation(res, sat);
        res = fx::contrastCurve(res, contrast, 0.45f);
        c.r = res.r; c.g = res.g; c.b = res.b;
    });
}

// ---------------------------------------------------------------- Soft Clip
void applySoftClip(Image& img, const ParamSet& p, const RenderContext&) {
    float threshold = p.f("threshold", 0.8f);
    float knee = p.f("softKnee", 0.2f);
    float compression = p.f("compression", 0.7f);
    float maximum = p.f("maximum", 1.0f);
    bool preserveColor = p.b("preserveColor", true);

    auto soft = [&](float v) {
        if (compression <= 0.0f || v <= threshold) return v;
        float amount = saturate(compression);
        // Above the knee the curve approaches `maximum` smoothly.
        float limit = std::max(maximum - threshold, 0.0001f);
        float over = v - threshold;
        float rolled = threshold + limit * (1.0f - std::exp(-over / limit * 3.0f * amount));
        // Soft knee: fade the roll in over the first `knee` units above the threshold.
        float t = smoothstepf(0.0f, std::max(knee, 0.001f), over);
        return lerpf(v, rolled, t * amount);
    };

    img.forEach([&](Vec4& c, int, int) {
        if (c.a <= 0.0f) return;
        Vec3 base = c.rgb();
        Vec3 res{soft(base.r), soft(base.g), soft(base.b)};
        if (preserveColor) {
            float before = std::max({base.r, base.g, base.b});
            float after = std::max({res.r, res.g, res.b});
            if (before > 1e-5f && after > 1e-5f) {
                float f = after / before;
                res = base * f;
                res.r = soft(res.r); res.g = soft(res.g); res.b = soft(res.b);
            }
        }
        c.r = res.r; c.g = res.g; c.b = res.b;
    });
}

// --------------------------------------------------------------- Black Crush
void applyBlackCrush(Image& img, const ParamSet& p, const RenderContext&) {
    float blackLevel = p.f("blackLevel", 0.0f);
    float amount = p.f("crushAmount", 0.3f);
    float threshold = p.f("threshold", 0.15f);
    float softness = p.f("softness", 0.08f);
    bool preserveColor = p.b("colorPreservation", true);

    img.forEach([&](Vec4& c, int, int) {
        if (c.a <= 0.0f) return;
        Vec3 base = c.rgb();
        float l = base.luminance();
        float w = 1.0f - smoothstepf(threshold - softness, threshold + softness, l);
        float target = blackLevel + (l - blackLevel) * (1.0f - amount * w);
        if (l > 1e-5f) {
            Vec3 res = base * (target / l);
            if (!preserveColor) {
                res = {target + (base.r - l), target + (base.g - l), target + (base.b - l)};
            }
            c.r = res.r; c.g = res.g; c.b = res.b;
        }
    });
}

// ----------------------------------------------------------- Shadow Recovery
void applyShadowRecovery(Image& img, const ParamSet& p, const RenderContext&) {
    float recovery = p.f("recovery", 0.5f);
    float shadowRange = p.f("shadowRange", 0.35f);
    float transition = p.f("transition", 0.2f);
    float contrast = p.f("contrast", 0.0f);
    float saturation = p.f("saturation", 1.0f);
    float noiseProtection = p.f("noiseProtection", 0.25f);

    img.forEach([&](Vec4& c, int, int) {
        if (c.a <= 0.0f) return;
        Vec3 base = c.rgb();
        float l = base.luminance();
        float w = 1.0f - smoothstepf(shadowRange - transition, shadowRange + transition, l);
        // Limit lift in near-black areas where it mostly amplifies noise.
        float noiseGate = 1.0f - noiseProtection * (1.0f - smoothstepf(0.0f, 0.06f, l));
        float lift = recovery * w * noiseGate;
        Vec3 res{base.r + lift * (1.0f - base.r) * 0.55f,
                 base.g + lift * (1.0f - base.g) * 0.55f,
                 base.b + lift * (1.0f - base.b) * 0.55f};
        res = fx::contrastCurve(res, contrast, 0.4f);
        res = fx::applySaturation(res, saturation);
        c.r = res.r; c.g = res.g; c.b = res.b;
    });
}

// ------------------------------------------------------- Highlight Roll-Off
void applyHighlightRollOff(Image& img, const ParamSet& p, const RenderContext&) {
    float threshold = p.f("threshold", 0.75f);
    float shoulder = p.f("shoulder", 0.4f);
    float compression = p.f("compression", 0.6f);
    float softness = p.f("softness", 0.1f);
    float highlightSat = p.f("highlightSaturation", 1.0f);
    float whitePoint = p.f("whitePoint", 1.0f);
    if (shoulder <= 0.0f) return; // Nothing dialled in: pass through.

    auto roll = [&](float v) {
        float t = smoothstepf(threshold - softness, threshold + softness, v);
        float range = std::max(whitePoint - threshold, 1e-4f);
        float over = std::max(v - threshold, 0.0f);
        float shoulderCurve = threshold + range * (1.0f - std::exp(-over / range * (0.5f + compression * 2.0f)));
        return lerpf(v, shoulderCurve, t * shoulder);
    };

    img.forEach([&](Vec4& c, int, int) {
        if (c.a <= 0.0f) return;
        Vec3 base = c.rgb();
        float l = base.luminance();
        Vec3 res{roll(base.r), roll(base.g), roll(base.b)};
        if (l > threshold) res = fx::applySaturation(res, highlightSat);
        c.r = res.r; c.g = res.g; c.b = res.b;
    });
}

// ---------------------------------------------------------------- Sharpen
void applySharpen(Image& img, const ParamSet& p, const RenderContext& ctx) {
    float amount = p.f("amount", 0.5f);
    float radius = p.f("radius", 1.2f);
    float threshold = p.f("threshold", 0.0f);
    float edgeProtection = p.f("edgeProtection", 0.25f);
    float noiseProtection = p.f("noiseProtection", 0.15f);
    float haloSuppression = p.f("haloSuppression", 0.3f);
    if (amount <= 0.0f) return;

    Image src = img.toFormat(PixelFormat::F32);
    Image blur = blurredCopy(src, std::max(0.6f, radius * resScale(src)), 2);
    img.forEach([&](Vec4& c, int x, int y) {
        if (c.a <= 0.0f) return;
        Vec4 s = src.get(x, y);
        Vec4 b = blur.get(x, y);
        Vec3 diff{s.r - b.r, s.g - b.g, s.b - b.b};
        float d = diff.luminance();
        float gate = smoothstepf(threshold, threshold + 0.02f + noiseProtection * 0.05f, std::fabs(d));
        float edge = 1.0f - edgeProtection * smoothstepf(0.2f, 0.7f, std::fabs(d));
        float halo = 1.0f - haloSuppression * smoothstepf(0.1f, 0.5f, std::fabs(d));
        float k = amount * gate * edge * halo;
        Vec3 res{s.r + diff.r * k, s.g + diff.g * k, s.b + diff.b * k};
        c.r = res.r; c.g = res.g; c.b = res.b;
    });
}

// ------------------------------------------------------------ Dodge & Burn
void applyDodgeBurn(Image& img, const ParamSet& p, const RenderContext&) {
    struct Region {
        bool enabled;
        int shape;
        Vec2 pos;
        float size, feather, rotation, exposure;
    };
    Region regions[4];
    const char* s[4] = {"1", "2", "3", "4"};
    for (int i = 0; i < 4; ++i) {
        std::string k = s[i];
        regions[i].enabled = p.b("enabled" + k, i == 0);
        regions[i].shape = p.i("shape" + k, 0);
        regions[i].pos = p.point("position" + k, {0.5f, 0.5f});
        regions[i].size = p.f("size" + k, 0.35f);
        regions[i].feather = p.f("feather" + k, 0.5f);
        regions[i].rotation = p.f("rotation" + k, 0.0f);
        regions[i].exposure = p.f("exposure" + k, 0.0f);
    }
    float dodge = p.f("dodge", 0.0f);
    float burn = p.f("burn", 0.0f);
    float lumaMask = p.f("luminanceMasking", 0.0f);
    float globalSize = p.f("size", 0.35f);
    float globalFeather = p.f("feather", 0.5f);

    img.forEach([&](Vec4& c, int x, int y) {
        if (c.a <= 0.0f) return;
        float u = (x + 0.5f) / float(img.width);
        float v = (y + 0.5f) / float(img.height);
        float aspect = img.height > 0 ? float(img.width) / float(img.height) : 1.0f;
        float total = 0.0f;
        for (auto& r : regions) {
            if (!r.enabled || std::fabs(r.exposure) < 1e-5f) continue;
            float siz = std::max(0.01f, r.size > 0.0f ? r.size : globalSize);
            float feather = std::max(0.001f, r.feather > 0.0f ? r.feather : globalFeather);
            float ang = r.rotation * kPi / 180.0f;
            float ca = std::cos(ang), sa = std::sin(ang);
            float dx = (u - r.pos.x) * aspect;
            float dy = (v - r.pos.y);
            float rx = dx * ca + dy * sa;
            float ry = -dx * sa + dy * ca;
            float mask = 0.0f;
            if (r.shape == 0) {
                float d = std::sqrt(rx * rx + ry * ry) / siz;
                mask = 1.0f - smoothstepf(1.0f - feather, 1.0f, d);
            } else if (r.shape == 1) {
                float d = std::fabs(ry) / siz;
                mask = 1.0f - smoothstepf(1.0f - feather, 1.0f, d);
            } else {
                float d = std::max(std::fabs(rx) / siz, std::fabs(ry) / siz);
                mask = 1.0f - smoothstepf(1.0f - feather, 1.0f, d);
            }
            total += r.exposure * mask;
        }
        total = clampf(total, -4.0f, 4.0f);
        float l = c.luminance();
        float lGate = 1.0f;
        if (lumaMask > 0.0f) {
            lGate = total >= 0.0f ? 1.0f - lumaMask * smoothstepf(0.6f, 1.0f, l)
                                  : 1.0f - lumaMask * (1.0f - smoothstepf(0.0f, 0.35f, l));
        }
        float ev = (dodge - burn) * 2.0f + total;
        ev *= lGate;
        float gain = std::pow(2.0f, ev);
        c.r *= gain; c.g *= gain; c.b *= gain;
    });
}

} // namespace

void registerContrastEffects(EffectRegistry& r) {
    using P = ParamDef;

    r.add({"cf.pop", "Pop", category::Contrast,
           "High quality multi-scale micro-contrast for surface detail and depth.",
           {P::floatParam("strength", "Pop", -2.0f, 2.0f, 0.0f, "Pop"),
            P::floatParam("detailSize", "Detail Size", 0.1f, 3.0f, 1.0f, "Pop"),
            P::floatParam("preserveDetail", "Preserve Detail", 0.0f, 1.0f, 0.0f, "Pop"),
            P::floatParam("smallDetails", "Small Details", 0.0f, 2.0f, 0.8f, "Detail"),
            P::floatParam("mediumDetails", "Medium Details", 0.0f, 2.0f, 0.55f, "Detail"),
            P::floatParam("largeDetails", "Large Details", 0.0f, 2.0f, 0.3f, "Detail"),
            P::floatParam("contrast", "Contrast", -1.0f, 1.0f, 0.0f, "Detail"),
            P::floatParam("edgeProtection", "Edge Protection", 0.0f, 1.0f, 0.35f, "Protection"),
            P::floatParam("haloSuppression", "Halo Suppression", 0.0f, 1.0f, 0.4f, "Protection"),
            P::floatParam("noiseProtection", "Noise Protection", 0.0f, 1.0f, 0.2f, "Protection"),
            P::floatParam("shadowProtection", "Shadow Protection", 0.0f, 1.0f, 0.1f, "Protection"),
            P::floatParam("highlightProtection", "Highlight Protection", 0.0f, 1.0f, 0.1f, "Protection")},
           applyPop});

    r.add({"cf.clarity", "Clarity", category::Contrast,
           "Local contrast focused on midtones and medium-sized structures.",
           {P::floatParam("clarity", "Clarity", 0.0f, 1.5f, 0.0f, "Clarity"),
            P::floatParam("radius", "Radius", 2.0f, 120.0f, 24.0f, "Clarity"),
            P::floatParam("midtoneFocus", "Midtone Focus", 0.0f, 1.0f, 0.7f, "Clarity"),
            P::floatParam("contrast", "Contrast", -1.0f, 1.0f, 0.0f, "Detail"),
            P::floatParam("haloSuppression", "Halo Suppression", 0.0f, 1.0f, 0.5f, "Protection"),
            P::floatParam("edgeProtection", "Edge Protection", 0.0f, 1.0f, 0.3f, "Protection")},
           applyClarity});

    r.add({"cf.deflare", "Deflare", category::Contrast,
           "Reduces veiling glare and haze while recovering existing blacks and color.",
           {P::floatParam("amount", "Deflare Amount", 0.0f, 1.0f, 0.0f, "Deflare"),
            P::floatParam("hazeRemoval", "Haze Removal", 0.0f, 1.0f, 0.5f, "Deflare"),
            P::floatParam("blackRecovery", "Black Recovery", 0.0f, 1.0f, 0.3f, "Recovery"),
            P::floatParam("colorRecovery", "Color Recovery", 0.0f, 1.0f, 0.3f, "Recovery"),
            P::floatParam("contrast", "Contrast", -1.0f, 1.0f, 0.1f, "Recovery"),
            P::floatParam("highlightProtection", "Highlight Protection", 0.0f, 1.0f, 0.5f, "Protection")},
           applyDeflare});

    r.add({"cf.soft_clip", "Soft Clip", category::Contrast,
           "Smooth compression of extreme highlights and color values for CGI renders.",
           {P::floatParam("threshold", "Threshold", 0.0f, 1.5f, 0.8f, "Soft Clip"),
            P::floatParam("softKnee", "Soft Knee", 0.01f, 0.8f, 0.2f, "Soft Clip"),
            P::floatParam("compression", "Compression", 0.0f, 1.0f, 0.30f, "Soft Clip"),
            P::floatParam("maximum", "Maximum", 0.5f, 4.0f, 1.0f, "Soft Clip"),
            P::boolParam("preserveColor", "Preserve Color", true, "Soft Clip")},
           applySoftClip});









    std::vector<ParamDef> db;
    db.push_back(P::floatParam("dodge", "Dodge", -2.0f, 2.0f, 0.0f, "Global"));
    db.push_back(P::floatParam("burn", "Burn", -2.0f, 2.0f, 0.0f, "Global"));
    db.push_back(P::floatParam("size", "Size", 0.01f, 2.0f, 0.35f, "Global"));
    db.push_back(P::floatParam("feather", "Feather", 0.01f, 1.0f, 0.5f, "Global"));
    db.push_back(P::floatParam("luminanceMasking", "Luminance Masking", 0.0f, 1.0f, 0.0f, "Global"));
    const char* suffixes[4] = {"1", "2", "3", "4"};
    for (int i = 0; i < 4; ++i) {
        std::string s = suffixes[i];
        std::string g = "Region " + std::to_string(i + 1);
        db.push_back(P::boolParam("enabled" + s, "Enable Region", i == 0, g));
        db.push_back(P::choice("shape" + s, "Shape", {"Radial", "Linear", "Free"}, 0, g));
        db.push_back(P::point("position" + s, "Position", {0.5f, 0.5f}, g));
        db.push_back(P::floatParam("size" + s, "Size", 0.01f, 2.0f, 0.35f, g));
        db.push_back(P::floatParam("feather" + s, "Feather", 0.01f, 1.0f, 0.5f, g));
        db.push_back(P::floatParam("rotation" + s, "Rotation", -180.0f, 180.0f, 0.0f, g));
        db.push_back(P::floatParam("exposure" + s, "Exposure", -2.0f, 2.0f, 0.0f, g));
    }
    r.add({"cf.dodge_burn", "Dodge & Burn", category::Contrast,
           "Targeted brightening and darkening with radial, linear and free regions.",
           std::move(db), applyDodgeBurn});
}

} // namespace cf
