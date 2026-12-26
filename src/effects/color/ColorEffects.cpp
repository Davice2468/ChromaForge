#include "Effects.h"
#include <cmath>

namespace cf {
namespace {

Vec3 wheelOffset(const Vec4& c) {
    return {(c.r - 0.5f) * 2.0f, (c.g - 0.5f) * 2.0f, (c.b - 0.5f) * 2.0f};
}

std::vector<CurvePoint> identityCurve() {
    return {{0.0f, 0.0f}, {1.0f, 1.0f}};
}

// ---------------------------------------------------------------- Exposure
void applyExposure(Image& img, const ParamSet& p, const RenderContext&) {
    const float ev = p.f("exposure", 0.0f);
    const float offset = p.f("offset", 0.0f);
    const float hp = p.f("highlightProtection", 0.0f);
    const float sp = p.f("shadowProtection", 0.0f);
    const float gain = std::pow(2.0f, ev);
    img.forEach([&](Vec4& c, int, int) {
        if (c.a <= 0.0f) return;
        float l = c.luminance();
        float hpw = hp * smoothstepf(0.7f, 1.6f, l);
        float spw = sp * (1.0f - smoothstepf(0.0f, 0.22f, l));
        float g = 1.0f + (gain - 1.0f) * (1.0f - hpw * 0.85f);
        float shadowScale = 1.0f - spw * 0.65f;
        c.r = c.r * g * shadowScale + offset;
        c.g = c.g * g * shadowScale + offset;
        c.b = c.b * g * shadowScale + offset;
        // Protect highlights from additive offset as well.
        if (hp > 0.0f && l > 0.9f) {
            float t = smoothstepf(0.9f, 1.6f, l) * hp;
            c.r = lerpf(c.r, c.r - offset * 0.75f, t);
            c.g = lerpf(c.g, c.g - offset * 0.75f, t);
            c.b = lerpf(c.b, c.b - offset * 0.75f, t);
        }
    });
}

// ------------------------------------------------------------ Lift Gamma Gain
void applyLiftGammaGain(Image& img, const ParamSet& p, const RenderContext&) {
    Vec3 lift = wheelOffset(p.color("liftWheel", {0.5f, 0.5f, 0.5f, 1}));
    Vec3 gammaW = wheelOffset(p.color("gammaWheel", {0.5f, 0.5f, 0.5f, 1}));
    Vec3 gainW = wheelOffset(p.color("gainWheel", {0.5f, 0.5f, 0.5f, 1}));
    float liftB = p.f("liftBrightness", 0.0f);
    float gammaB = p.f("gammaBrightness", 0.0f);
    float gainB = p.f("gainBrightness", 0.0f);
    float balance = p.f("balance", 0.0f);
    float range = p.f("range", 0.5f);
    float sat = p.f("saturation", 1.0f);

    // Nothing dialled in: leave the image completely untouched.
    const bool neutral = std::fabs(lift.r) + std::fabs(lift.g) + std::fabs(lift.b) +
                             std::fabs(gammaW.r) + std::fabs(gammaW.g) + std::fabs(gammaW.b) +
                             std::fabs(gainW.r) + std::fabs(gainW.g) + std::fabs(gainW.b) +
                             std::fabs(liftB) + std::fabs(gammaB) + std::fabs(gainB) < 1e-6f &&
                         std::fabs(sat - 1.0f) < 1e-6f;
    if (neutral) return;

    float shadowEnd = clampf(range * (0.75f - balance * 0.35f), 0.05f, 1.2f);
    float highlightStart = clampf(1.0f - range * (0.75f + balance * 0.35f), -0.2f, 0.95f);

    img.forEach([&](Vec4& c, int, int) {
        if (c.a <= 0.0f) return;
        float l = c.luminance();
        float sw = 1.0f - smoothstepf(0.0f, shadowEnd, l);
        float hw = smoothstepf(highlightStart, 1.0f, l);
        float mw = std::max(0.0f, 1.0f - sw - hw);

        Vec3 x = c.rgb();
        x = x + lift * (sw * 0.35f) + Vec3(liftB * sw);
        float gammaScale = 1.0f + gammaB * 0.5f;
        x.r = std::pow(std::max(x.r, 0.0f), 1.0f / std::max(0.15f, gammaScale + gammaW.r * mw * 0.3f));
        x.g = std::pow(std::max(x.g, 0.0f), 1.0f / std::max(0.15f, gammaScale + gammaW.g * mw * 0.3f));
        x.b = std::pow(std::max(x.b, 0.0f), 1.0f / std::max(0.15f, gammaScale + gammaW.b * mw * 0.3f));
        Vec3 gain = Vec3(1.0f + gainB + gainW.r * hw * 0.35f,
                         1.0f + gainB + gainW.g * hw * 0.35f,
                         1.0f + gainB + gainW.b * hw * 0.35f);
        x = x * gain;
        x = fx::applySaturation(x, sat);
        c.r = x.r; c.g = x.g; c.b = x.b;
    });
}

// --------------------------------------------------------------- 3-Way Color
void applyThreeWay(Image& img, const ParamSet& p, const RenderContext&) {
    Vec3 sw = wheelOffset(p.color("shadowWheel", {0.5f, 0.5f, 0.5f, 1}));
    Vec3 mw = wheelOffset(p.color("midtoneWheel", {0.5f, 0.5f, 0.5f, 1}));
    Vec3 hw = wheelOffset(p.color("highlightWheel", {0.5f, 0.5f, 0.5f, 1}));
    float shadowEnd = p.f("shadowEnd", 0.35f);
    float highlightStart = p.f("highlightStart", 0.65f);
    float softness = p.f("softness", 0.2f);
    float shadowBright = p.f("shadowBrightness", 0.0f);
    float midBright = p.f("midtoneBrightness", 0.0f);
    float highBright = p.f("highlightBrightness", 0.0f);
    float shadowSat = p.f("shadowSaturation", 1.0f);
    float midSat = p.f("midtoneSaturation", 1.0f);
    float highSat = p.f("highlightSaturation", 1.0f);
    float amount = p.f("amount", 1.0f);

    float sEnd = clampf(shadowEnd, 0.01f, 0.95f);
    float hStart = clampf(highlightStart, sEnd + 0.02f, 0.99f);

    img.forEach([&](Vec4& c, int, int) {
        if (c.a <= 0.0f) return;
        float l = c.luminance();
        float swW = 1.0f - smoothstepf(sEnd - softness, sEnd + softness, l);
        float hwW = smoothstepf(hStart - softness, hStart + softness, l);
        float mwW = std::max(0.0f, 1.0f - swW - hwW);
        Vec3 x = c.rgb();
        x = x + sw * (swW * 0.30f * amount) + Vec3(shadowBright * swW * amount);
        x = x + mw * (mwW * 0.30f * amount) + Vec3(midBright * mwW * amount);
        x = x + hw * (hwW * 0.30f * amount) + Vec3(highBright * hwW * amount);

        float sat = 1.0f + (shadowSat - 1.0f) * swW + (midSat - 1.0f) * mwW + (highSat - 1.0f) * hwW;
        x = fx::applySaturation(x, sat * amount + (1.0f - amount));
        c.r = x.r; c.g = x.g; c.b = x.b;
    });
}

// --------------------------------------------------------------- Color Filter
void applyColorFilter(Image& img, const ParamSet& p, const RenderContext&) {
    Vec4 fc = p.color("filterColor", {1.0f, 0.55f, 0.2f, 1.0f});
    float density = p.f("density", 0.5f);
    float intensity = p.f("intensity", 1.0f);
    bool preserveLuma = p.b("preserveLuminance", false);
    int mode = p.i("blendMode", 0);
    BlendMode bm = BlendMode(std::max(0, std::min(int(blendModeNames().size()) - 1, mode)));
    Vec3 filter{fc.r, fc.g, fc.b};

    img.forEach([&](Vec4& c, int, int) {
        if (c.a <= 0.0f) return;
        Vec3 base = c.rgb();
        Vec3 tinted = mix(Vec3(1.0f), filter, saturate(density));
        Vec3 res = blendChannel(base, tinted, bm);
        res = mix(base, res, saturate(intensity));
        if (preserveLuma) {
            float oldL = std::max(base.luminance(), 1e-4f);
            float newL = res.luminance();
            res = res * (oldL / std::max(newL, 1e-4f));
        }
        c.r = res.r; c.g = res.g; c.b = res.b;
    });
}

// ------------------------------------------------------- Temperature & Tint
void applyTemperatureTint(Image& img, const ParamSet& p, const RenderContext&) {
    float temp = p.f("temperature", 0.0f) / 100.0f;
    float tint = p.f("tint", 0.0f) / 100.0f;
    float strength = p.f("strength", 1.0f);
    float preserveHighlights = p.f("preserveHighlights", 0.5f);
    float preserveSat = p.f("preserveSaturation", 0.0f);

    // Normalize gains around 1.0 so overall exposure is roughly preserved.
    Vec3 gain{1.0f + temp * 0.35f + tint * 0.10f,
              1.0f - tint * 0.28f,
              1.0f - temp * 0.35f + tint * 0.10f};
    float avg = (gain.r + gain.g + gain.b) / 3.0f;
    gain = gain * (1.0f / std::max(avg, 1e-4f));

    img.forEach([&](Vec4& c, int, int) {
        if (c.a <= 0.0f) return;
        Vec3 base = c.rgb();
        float l = base.luminance();
        float hw = preserveHighlights * smoothstepf(0.7f, 1.2f, l);
        Vec3 corrected{base.r * lerpf(gain.r, 1.0f, hw),
                       base.g * lerpf(gain.g, 1.0f, hw),
                       base.b * lerpf(gain.b, 1.0f, hw)};
        Vec3 res = mix(base, corrected, saturate(strength));
        if (preserveSat > 0.0f) {
            float oldSat = rgbToHsv(base).g;
            Vec3 hsv = rgbToHsv(res);
            hsv.g = lerpf(hsv.g, oldSat, preserveSat);
            res = hsvToRgb(hsv);
        }
        c.r = res.r; c.g = res.g; c.b = res.b;
    });
}

// -------------------------------------------------------------------- Curves
void applyCurves(Image& img, const ParamSet& p, const RenderContext&) {
    auto master = p.curve("master");
    auto red = p.curve("red");
    auto green = p.curve("green");
    auto blue = p.curve("blue");
    if (master.size() < 2) master = identityCurve();
    if (red.size() < 2) red = identityCurve();
    if (green.size() < 2) green = identityCurve();
    if (blue.size() < 2) blue = identityCurve();

    float scStrength = p.f("sCurveStrength", 0.0f);
    float scContrast = p.f("contrast", 0.0f);
    float pivot = p.f("pivot", 0.5f);
    float shadowAmount = p.f("shadowAmount", 0.0f);
    float highlightAmount = p.f("highlightAmount", 0.0f);
    float toe = p.f("toe", 0.0f);
    float shoulder = p.f("shoulder", 0.0f);
    float blackPoint = p.f("blackPoint", 0.0f);
    float whitePoint = p.f("whitePoint", 1.0f);
    bool rgbEnabled = p.b("rgbEnabled", false);

    auto isIdentityCurve = [](const std::vector<CurvePoint>& pts) {
        if (pts.size() != 2) return false;
        return pts[0].x <= 1e-4f && pts[0].y <= 1e-4f &&
               std::fabs(pts[1].x - 1.0f) <= 1e-4f && std::fabs(pts[1].y - 1.0f) <= 1e-4f;
    };
    const bool identity = isIdentityCurve(master) && isIdentityCurve(red) &&
                          isIdentityCurve(green) && isIdentityCurve(blue) &&
                          scStrength <= 1e-5f && std::fabs(scContrast) <= 1e-5f &&
                          shadowAmount <= 1e-5f && highlightAmount <= 1e-5f &&
                          toe <= 1e-5f && shoulder <= 1e-5f &&
                          blackPoint <= 1e-5f && std::fabs(whitePoint - 1.0f) <= 1e-5f;
    if (identity) return; // Straight-through, including values outside 0..1.

    auto masterLut = buildCurveLut(master);
    auto redLut = buildCurveLut(red);
    auto greenLut = buildCurveLut(green);
    auto blueLut = buildCurveLut(blue);

    auto sampleLut = [](const std::array<float, 1024>& lut, float v) {
        if (v < 0.0f) return lut[0] + v * (lut[1] - lut[0]) * 1023.0f;
        if (v > 1.0f) return lut[1023] + (v - 1.0f) * (lut[1023] - lut[1022]) * 1023.0f;
        float pos = v * 1023.0f;
        int i0 = int(pos);
        int i1 = std::min(1023, i0 + 1);
        float t = pos - i0;
        return lerpf(lut[i0], lut[i1], t);
    };

    float wp = std::max(whitePoint, blackPoint + 0.01f);
    img.forEach([&](Vec4& c, int, int) {
        if (c.a <= 0.0f) return;
        float rgb[3] = {c.r, c.g, c.b};
        for (int ch = 0; ch < 3; ++ch) {
            float v = (rgb[ch] - blackPoint) / (wp - blackPoint);
            // Parametric S-curve.
            float pv = v;
            if (std::fabs(scContrast) > 1e-5f) {
                pv = fx::contrastCurve(Vec3(pv), scContrast, pivot).r;
            }
            if (scStrength > 0.0f && pv >= 0.0f && pv <= 1.0f) {
                float s = pv * pv * (3.0f - 2.0f * pv);
                pv = lerpf(pv, s, saturate(scStrength));
            }
            if (shadowAmount > 0.0f) {
                float w = 1.0f - smoothstepf(0.0f, 0.5f, pv);
                pv *= 1.0f - shadowAmount * 0.5f * w;
            }
            if (highlightAmount > 0.0f) {
                float w = smoothstepf(0.5f, 1.0f, pv);
                pv += highlightAmount * 0.25f * w;
            }
            if (toe > 0.0f && pv >= 0.0f && pv <= 1.0f) {
                float w = 1.0f - smoothstepf(0.0f, 0.3f, pv);
                pv = lerpf(pv, pv * pv * (3.0f - 2.0f * pv), toe * w);
            }
            if (shoulder > 0.0f && pv >= 0.0f && pv <= 1.0f) {
                float w = smoothstepf(0.7f, 1.0f, pv);
                float compressed = 1.0f - (1.0f - pv) * (1.0f - pv);
                pv = lerpf(pv, compressed, shoulder * w);
            }
            pv = sampleLut(masterLut, pv);
            if (rgbEnabled) {
                if (ch == 0) pv = sampleLut(redLut, pv);
                else if (ch == 1) pv = sampleLut(greenLut, pv);
                else pv = sampleLut(blueLut, pv);
            }
            rgb[ch] = pv * (wp - blackPoint) + blackPoint;
        }
        c.r = rgb[0]; c.g = rgb[1]; c.b = rgb[2];
    });
}

// --------------------------------------------------------- Ranged Saturation
void applyRangedSaturation(Image& img, const ParamSet& p, const RenderContext&) {
    float shadowSat = p.f("shadowSaturation", 1.0f);
    float midSat = p.f("midtoneSaturation", 1.0f);
    float highSat = p.f("highlightSaturation", 1.0f);
    float shadowEnd = p.f("shadowEnd", 0.3f);
    float highStart = p.f("highlightStart", 0.7f);
    float softness = p.f("softness", 0.15f);
    float hueSoftness = p.f("hueSoftness", 0.12f);
    bool customEnabled = p.b("customEnabled", false);
    Vec4 customColor = p.color("customColor", {0.5f, 0.5f, 0.5f, 1});
    float customSat = p.f("customSaturation", 1.0f);
    float customRange = p.f("customRange", 0.15f);

    const char* names[7] = {"red", "orange", "yellow", "green", "cyan", "blue", "magenta"};
    const float centers[7] = {0.0f, 0.08f, 0.16f, 0.33f, 0.5f, 0.66f, 0.83f};
    float bandSat[7];
    for (int i = 0; i < 7; ++i) bandSat[i] = p.f(std::string(names[i]) + "Saturation", 1.0f);

    Vec3 customHsv = rgbToHsv({customColor.r, customColor.g, customColor.b});

    img.forEach([&](Vec4& c, int, int) {
        if (c.a <= 0.0f) return;
        Vec3 base = c.rgb();
        Vec3 hsv = rgbToHsv(base);
        float l = base.luminance();
        float sw = 1.0f - smoothstepf(shadowEnd - softness, shadowEnd + softness, l);
        float hw = smoothstepf(highStart - softness, highStart + softness, l);
        float mw = std::max(0.0f, 1.0f - sw - hw);
        float satScale = shadowSat * sw + midSat * mw + highSat * hw;

        for (int i = 0; i < 7; ++i) {
            float w = hueRange(hsv.r, centers[i], hueSoftness * 2.0f);
            satScale += (bandSat[i] - 1.0f) * w;
        }
        if (customEnabled) {
            float w = hueRange(hsv.r, customHsv.r, std::max(0.02f, customRange));
            satScale += (customSat - 1.0f) * w;
        }
        hsv.g = saturate(hsv.g * satScale);
        Vec3 res = hsvToRgb(hsv);
        res = fx::applySaturation(res, 1.0f); // keep luma stable
        c.r = res.r; c.g = res.g; c.b = res.b;
    });
}

// ---------------------------------------------------------- Intelligent Vibrance
void applyVibrance(Image& img, const ParamSet& p, const RenderContext&) {
    float vibrance = p.f("vibrance", 0.35f);
    float saturation = p.f("saturation", 1.0f);
    float protection = p.f("protection", 0.35f);
    float highlightProtection = p.f("highlightProtection", 0.0f);
    float shadowProtection = p.f("shadowProtection", 0.0f);
    float colorPreservation = p.f("colorPreservation", 0.0f);

    img.forEach([&](Vec4& c, int, int) {
        if (c.a <= 0.0f) return;
        Vec3 base = c.rgb();
        Vec3 hsv = rgbToHsv(base);
        float l = base.luminance();
        // Skin / red-orange protection.
        float skin = hueRange(hsv.r, 0.055f, 0.10f) * protection;
        float adaptive = (1.0f - hsv.g) * (1.0f - skin);
        float vAmount = vibrance * adaptive;
        float hw = 1.0f - highlightProtection * smoothstepf(0.7f, 1.0f, l);
        float sw = 1.0f - shadowProtection * (1.0f - smoothstepf(0.0f, 0.25f, l));
        hsv.g = saturate(hsv.g * (1.0f + vAmount) * saturation * hw * sw);
        Vec3 res = hsvToRgb(hsv);
        if (colorPreservation > 0.0f) {
            Vec3 preserved = fx::applySaturation(res, 1.0f);
            res = mix(res, preserved, colorPreservation);
        }
        c.r = res.r; c.g = res.g; c.b = res.b;
    });
}

// ---------------------------------------------------------- Cinematic Balance
void applyCinematicBalance(Image& img, const ParamSet& p, const RenderContext&) {
    const float strength=p.f("strength",0.0f), tint=p.f("tint",0.0f);
    const float warm=p.f("warmCool",0.0f), punch=p.f("punch",0.0f), fade=p.f("fade",0.0f);
    const float sat=p.f("saturation",1.0f), skinProtection=p.f("skinProtection",0.5f);
    const float bleach=p.f("bleach",0.0f), blueSqueeze=p.f("blueSqueeze",0.0f);
    const float skinSqueeze=p.f("skinSqueeze",0.0f), greenMagenta=p.f("greenMagenta",0.0f);
    const float skinYellowPink=p.f("skinYellowPink",0.0f);
    const float exposure=std::exp2(p.f("exposure",0.0f));
    if(strength==0 && warm==0 && punch==0 && fade==0 && sat==1 && exposure==1 &&
       bleach==0 && blueSqueeze==0 && skinSqueeze==0 && greenMagenta==0 && skinYellowPink==0) return;
    img.forEach([&](Vec4& c,int,int) {
        if(c.a<=0.0f) return;
        const Vec3 base=c.rgb(); const float l=std::max(0.0f,base.luminance());
        const Vec3 hsv=rgbToHsv(base);
        const float hueDist=std::min(std::fabs(hsv.r-0.075f),1.0f-std::fabs(hsv.r-0.075f));
        const float skin=(1.0f-smoothstepf(0.045f,0.12f,hueDist))*smoothstepf(0.08f,0.30f,hsv.g)*smoothstepf(0.02f,0.14f,l);
        const float protect=1.0f-skin*skinProtection;
        const float shadows=1.0f-smoothstepf(0.08f,0.8f,l), highlights=smoothstepf(0.15f,1.0f,l);
        // Warm highlights and cool shadows while keeping overall brightness
        // stable; the tint parameter steers the shadow hue from blue to green.
        const float effect=strength*protect;
        const float blue=0.72f-0.30f*tint, green=0.18f+0.32f*tint;
        Vec3 out=base;
        out.r *= std::exp2(effect*(0.46f*highlights-0.52f*shadows));
        out.g *= std::exp2(effect*(green*shadows+0.05f*highlights));
        out.b *= std::exp2(effect*(blue*shadows-0.48f*highlights));
        const float balancedLuma=out.luminance();
        if (l > 1e-6f && balancedLuma > 1e-6f)
            out=out*(l/balancedLuma);
        out.r *= std::exp2(warm*0.22f); out.b *= std::exp2(-warm*0.22f);
        out.r *= std::exp2(greenMagenta*0.08f); out.g *= std::exp2(-greenMagenta*0.16f);
        out.b *= std::exp2(greenMagenta*0.08f);
        if(std::fabs(punch)>1e-6f) {
            Vec3 adjusted=fx::contrastCurve(out,punch*0.75f,0.42f);
            out=adjusted;
        }
        if(fade>0.0f) out=out+Vec3(fade*0.10f*shadows);
        out=fx::applySaturation(out,sat*std::exp2(-bleach))*exposure;
        if ((blueSqueeze!=0 || skinSqueeze!=0 || skinYellowPink!=0) &&
            out.r>=0.0f && out.g>=0.0f && out.b>=0.0f) {
            Vec3 shifted=rgbToHsv(out);
            const float blueWeight=smoothstepf(0.42f,0.50f,shifted.r)*(1.0f-smoothstepf(0.68f,0.76f,shifted.r));
            shifted.r=lerpf(shifted.r,0.60f,blueSqueeze*blueWeight);
            shifted.r=lerpf(shifted.r,0.075f,skinSqueeze*skin);
            shifted.r-=skinYellowPink*skin*0.025f;
            out=hsvToRgb(shifted);
        }
        c.r=out.r; c.g=out.g; c.b=out.b;
    });
}

// --------------------------------------------------------------- Color Remap
void applyColorRemap(Image& img, const ParamSet& p, const RenderContext&) {
    struct Remap {
        Vec4 source, target;
        float range, feather, hueShift, sat, lum, strength;
    };
    Remap maps[4];
    const char* suffixes[4] = {"1", "2", "3", "4"};
    for (int i = 0; i < 4; ++i) {
        std::string s = suffixes[i];
        maps[i].source = p.color("source" + s, i == 0 ? Vec4{0.8f, 0.25f, 0.2f, 1} : Vec4{0.5f, 0.5f, 0.5f, 1});
        maps[i].target = p.color("target" + s, i == 0 ? Vec4{0.2f, 0.45f, 0.8f, 1} : Vec4{0.5f, 0.5f, 0.5f, 1});
        maps[i].range = p.f("range" + s, 0.12f);
        maps[i].feather = p.f("feather" + s, 0.1f);
        maps[i].hueShift = p.f("hueShift" + s, 0.0f);
        maps[i].sat = p.f("saturation" + s, 1.0f);
        maps[i].lum = p.f("luminance" + s, 1.0f);
        maps[i].strength = p.f("strength" + s, i == 0 ? 1.0f : 0.0f);
    }

    img.forEach([&](Vec4& c, int, int) {
        if (c.a <= 0.0f) return;
        Vec3 base = c.rgb();
        Vec3 hsv = rgbToHsv(base);
        for (auto& m : maps) {
            if (m.strength <= 0.0f) continue;
            Vec3 srcHsv = rgbToHsv({m.source.r, m.source.g, m.source.b});
            Vec3 tgtHsv = rgbToHsv({m.target.r, m.target.g, m.target.b});
            float d = hueDistance(hsv.r, srcHsv.r);
            float feather = std::max(m.feather, 0.005f);
            float hueW = 1.0f - smoothstepf(std::max(0.0f, m.range - feather),
                                             m.range + feather, d);
            float satW = smoothstepf(0.02f, 0.12f, hsv.g);
            float w = hueW * satW * m.strength;
            if (w <= 0.0f) continue;
            Vec3 target = hsv;
            target.r = wrapHue(hsv.r + tgtHsv.r - srcHsv.r + m.hueShift);
            target.g = saturate(hsv.g * (tgtHsv.g / std::max(srcHsv.g, 0.05f)) * m.sat);
            target.b = hsv.b * (tgtHsv.b / std::max(srcHsv.b, 0.05f)) * m.lum;
            Vec3 mapped = hsvToRgb(target);
            Vec3 res = mix(base, mapped, saturate(w));
            c.r = res.r; c.g = res.g; c.b = res.b;
            base = res;
            hsv = rgbToHsv(base);
        }
    });
}

} // namespace

void registerColorEffects(EffectRegistry& r) {
    using P = ParamDef;

    r.add({"cf.exposure", "Exposure", category::Color,
           "Professional exposure compensation with highlight and shadow protection.",
           {P::floatParam("exposure", "Exposure", -8.0f, 8.0f, 0.0f, "Exposure", "Stops of exposure.", 0.01f),
            P::floatParam("offset", "Offset", -0.5f, 0.5f, 0.0f, "Exposure", "Additive offset.", 0.001f),
            P::floatParam("highlightProtection", "Highlight Protection", 0.0f, 1.0f, 0.0f, "Protection"),
            P::floatParam("shadowProtection", "Shadow Protection", 0.0f, 1.0f, 0.0f, "Protection")},
           applyExposure});

    r.add({"cf.lift_gamma_gain", "Lift Gamma Gain", category::Color,
           "Independent shadow, midtone and highlight correction including split toning.",
           {P::wheel("liftWheel", "Lift", {0.5f, 0.5f, 0.5f, 1}, "Lift"),
            P::floatParam("liftBrightness", "Lift Brightness", -0.3f, 0.3f, 0.0f, "Lift"),
            P::wheel("gammaWheel", "Gamma", {0.5f, 0.5f, 0.5f, 1}, "Gamma"),
            P::floatParam("gammaBrightness", "Gamma Brightness", -0.5f, 0.5f, 0.0f, "Gamma"),
            P::wheel("gainWheel", "Gain", {0.5f, 0.5f, 0.5f, 1}, "Gain"),
            P::floatParam("gainBrightness", "Gain Brightness", -0.5f, 0.5f, 0.0f, "Gain"),
            P::floatParam("balance", "Balance", -1.0f, 1.0f, 0.0f, "Range"),
            P::floatParam("range", "Range", 0.1f, 1.0f, 0.5f, "Range"),
            P::floatParam("saturation", "Saturation", 0.0f, 2.0f, 1.0f, "Color")},
           applyLiftGammaGain});

    r.add({"cf.three_way", "3-Way Color", category::Color,
           "Classic three-way color correction with soft, adjustable tonal ranges.",
           {P::wheel("shadowWheel", "Shadows", {0.5f, 0.5f, 0.5f, 1}, "Shadows"),
            P::floatParam("shadowBrightness", "Shadow Brightness", -0.3f, 0.3f, 0.0f, "Shadows"),
            P::floatParam("shadowSaturation", "Shadow Saturation", 0.0f, 2.0f, 1.0f, "Shadows"),
            P::wheel("midtoneWheel", "Midtones", {0.5f, 0.5f, 0.5f, 1}, "Midtones"),
            P::floatParam("midtoneBrightness", "Midtone Brightness", -0.3f, 0.3f, 0.0f, "Midtones"),
            P::floatParam("midtoneSaturation", "Midtone Saturation", 0.0f, 2.0f, 1.0f, "Midtones"),
            P::wheel("highlightWheel", "Highlights", {0.5f, 0.5f, 0.5f, 1}, "Highlights"),
            P::floatParam("highlightBrightness", "Highlight Brightness", -0.3f, 0.3f, 0.0f, "Highlights"),
            P::floatParam("highlightSaturation", "Highlight Saturation", 0.0f, 2.0f, 1.0f, "Highlights"),
            P::floatParam("shadowEnd", "Shadow Range", 0.05f, 0.6f, 0.33f, "Ranges"),
            P::floatParam("highlightStart", "Highlight Range", 0.4f, 0.95f, 0.67f, "Ranges"),
            P::floatParam("softness", "Softness", 0.01f, 0.4f, 0.12f, "Ranges"),
            P::floatParam("amount", "Amount", 0.0f, 2.0f, 1.0f, "Color")},
           applyThreeWay});

    r.add({"cf.color_filter", "Color Filter", category::Color,
           "Applies a freely selectable color filter with density and blend modes.",
           {P::wheel("filterColor", "Filter Color", {1.0f, 0.55f, 0.2f, 1}, "Filter"),
            P::floatParam("density", "Density", 0.0f, 1.0f, 0.0f, "Filter"),
            P::floatParam("intensity", "Intensity", 0.0f, 1.0f, 1.0f, "Filter"),
            P::boolParam("preserveLuminance", "Preserve Luminance", false, "Filter"),
            P::choice("blendMode", "Blend Mode", {"Normal", "Add", "Screen", "Multiply", "Overlay", "Soft Light",
                                                  "Hard Light", "Lighten", "Darken", "Difference"}, 3, "Filter")},
           applyColorFilter});

    r.add({"cf.temperature_tint", "Temperature & Tint", category::Color,
           "Intuitive white balance correction with highlight and saturation protection.",
           {P::tinted(P::floatParam("temperature", "Temperature", -100.0f, 100.0f, 0.0f, "White Balance"),
                      {0.92f, 0.60f, 0.24f, 1}),
            P::tinted(P::floatParam("tint", "Tint", -100.0f, 100.0f, 0.0f, "White Balance"),
                      {0.80f, 0.42f, 0.74f, 1}),
            P::floatParam("strength", "Strength", 0.0f, 1.0f, 1.0f, "White Balance"),
            P::floatParam("preserveHighlights", "Preserve Highlights", 0.0f, 1.0f, 0.5f, "Protection"),
            P::floatParam("preserveSaturation", "Preserve Saturation", 0.0f, 1.0f, 0.0f, "Protection")},
           applyTemperatureTint});

    r.add({"cf.curves", "Curves", category::Color,
           "Graphical master/RGB curves plus a complete parametric S-curve section.",
           {P::curve("master", "Master Curve", identityCurve(), "Curves"),
            P::boolParam("rgbEnabled", "Enable RGB Curves", false, "Curves"),
            P::curve("red", "Red Curve", identityCurve(), "RGB Curves"),
            P::curve("green", "Green Curve", identityCurve(), "RGB Curves"),
            P::curve("blue", "Blue Curve", identityCurve(), "RGB Curves"),
            P::floatParam("sCurveStrength", "S-Curve Strength", 0.0f, 1.0f, 0.0f, "S-Curve"),
            P::floatParam("contrast", "Contrast", -1.0f, 1.0f, 0.0f, "S-Curve"),
            P::floatParam("pivot", "Pivot", 0.1f, 0.9f, 0.5f, "S-Curve"),
            P::floatParam("shadowAmount", "Shadow Amount", 0.0f, 1.0f, 0.0f, "S-Curve"),
            P::floatParam("highlightAmount", "Highlight Amount", 0.0f, 1.0f, 0.0f, "S-Curve"),
            P::floatParam("toe", "Toe", 0.0f, 1.0f, 0.0f, "S-Curve"),
            P::floatParam("shoulder", "Shoulder", 0.0f, 1.0f, 0.0f, "S-Curve"),
            P::floatParam("blackPoint", "Black Point", 0.0f, 0.4f, 0.0f, "Levels"),
            P::floatParam("whitePoint", "White Point", 0.5f, 1.5f, 1.0f, "Levels")},
           applyCurves});

    r.add({"cf.ranged_saturation", "Ranged Saturation", category::Color,
           "Saturation control by luminance range, hue band and custom color range.",
           {P::floatParam("shadowSaturation", "Shadows", 0.0f, 2.0f, 1.0f, "Luminance"),
            P::floatParam("midtoneSaturation", "Midtones", 0.0f, 2.0f, 1.0f, "Luminance"),
            P::floatParam("highlightSaturation", "Highlights", 0.0f, 2.0f, 1.0f, "Luminance"),
            P::floatParam("shadowEnd", "Shadow Range", 0.05f, 0.6f, 0.3f, "Luminance"),
            P::floatParam("highlightStart", "Highlight Range", 0.4f, 0.95f, 0.7f, "Luminance"),
            P::floatParam("softness", "Softness", 0.01f, 0.5f, 0.15f, "Luminance"),
            P::tinted(P::floatParam("redSaturation", "Reds", 0.0f, 2.0f, 1.0f, "Hue Bands"),
                      {0.86f, 0.24f, 0.22f, 1}),
            P::tinted(P::floatParam("orangeSaturation", "Oranges", 0.0f, 2.0f, 1.0f, "Hue Bands"),
                      {0.92f, 0.54f, 0.18f, 1}),
            P::tinted(P::floatParam("yellowSaturation", "Yellows", 0.0f, 2.0f, 1.0f, "Hue Bands"),
                      {0.90f, 0.80f, 0.22f, 1}),
            P::tinted(P::floatParam("greenSaturation", "Greens", 0.0f, 2.0f, 1.0f, "Hue Bands"),
                      {0.36f, 0.70f, 0.34f, 1}),
            P::tinted(P::floatParam("cyanSaturation", "Cyans", 0.0f, 2.0f, 1.0f, "Hue Bands"),
                      {0.30f, 0.72f, 0.78f, 1}),
            P::tinted(P::floatParam("blueSaturation", "Blues", 0.0f, 2.0f, 1.0f, "Hue Bands"),
                      {0.34f, 0.48f, 0.86f, 1}),
            P::tinted(P::floatParam("magentaSaturation", "Magentas", 0.0f, 2.0f, 1.0f, "Hue Bands"),
                      {0.74f, 0.36f, 0.74f, 1}),
            P::floatParam("hueSoftness", "Hue Softness", 0.01f, 0.3f, 0.08f, "Hue Bands"),
            P::boolParam("customEnabled", "Custom Color Range", false, "Custom Range"),
            P::wheel("customColor", "Custom Color", {0.5f, 0.5f, 0.5f, 1}, "Custom Range"),
            P::floatParam("customSaturation", "Custom Saturation", 0.0f, 2.0f, 1.0f, "Custom Range"),
            P::floatParam("customRange", "Custom Range Width", 0.01f, 0.5f, 0.15f, "Custom Range")},
           applyRangedSaturation});



    r.add({"cf.cinematic_balance", "Cinematic Balance", category::Color,
           "Cinematic complementary colors with independent punch and fade.",
           {P::floatParam("strength", "Look Strength", 0.0f, 1.0f, 0.0f, "Look"),
            P::floatParam("tint", "Tint", -1.0f, 1.0f, 0.0f, "Look"),
            P::floatParam("warmCool", "Warm / Cool", -1.0f, 1.0f, 0.0f, "Look"),
            P::floatParam("punch", "Punch", -1.0f, 1.0f, 0.0f, "Tone"),
            P::floatParam("fade", "Fade", 0.0f, 1.0f, 0.0f, "Tone"),
            P::floatParam("bleach", "Bleach", -1.0f, 1.0f, 0.0f, "Tone"),
            P::floatParam("saturation", "Saturation", 0.0f, 2.0f, 1.0f, "Tone"),
            P::floatParam("blueSqueeze", "Blue Squeeze", 0.0f, 1.0f, 0.0f, "Color"),
            P::floatParam("skinSqueeze", "Skin Squeeze", 0.0f, 1.0f, 0.0f, "Color"),
            P::floatParam("skinYellowPink", "Skin Yellow / Pink", -1.0f, 1.0f, 0.0f, "Color"),
            P::floatParam("greenMagenta", "Green / Magenta", -1.0f, 1.0f, 0.0f, "Color"),
            P::floatParam("skinProtection", "Skin Protection", 0.0f, 1.0f, 0.5f, "Protection"),
            P::floatParam("exposure", "Exposure", -3.0f, 3.0f, 0.0f, "Tone")},
           applyCinematicBalance});

    std::vector<ParamDef> remapParams;
    const char* suffixes[4] = {"1", "2", "3", "4"};
    for (int i = 0; i < 4; ++i) {
        std::string s = suffixes[i];
        remapParams.push_back(P::wheel("source" + s, "Source Color", i == 0 ? Vec4{0.8f, 0.25f, 0.2f, 1} : Vec4{0.5f, 0.5f, 0.5f, 1}, "Range " + std::to_string(i + 1)));
        remapParams.push_back(P::wheel("target" + s, "Target Color", i == 0 ? Vec4{0.2f, 0.45f, 0.8f, 1} : Vec4{0.5f, 0.5f, 0.5f, 1}, "Range " + std::to_string(i + 1)));
        remapParams.push_back(P::floatParam("range" + s, "Color Range", 0.01f, 0.5f, 0.12f, "Range " + std::to_string(i + 1)));
        remapParams.push_back(P::floatParam("feather" + s, "Feather", 0.0f, 0.3f, 0.1f, "Range " + std::to_string(i + 1)));
        remapParams.push_back(P::floatParam("hueShift" + s, "Hue Shift", -0.5f, 0.5f, 0.0f, "Range " + std::to_string(i + 1)));
        remapParams.push_back(P::floatParam("saturation" + s, "Saturation", 0.0f, 2.0f, 1.0f, "Range " + std::to_string(i + 1)));
        remapParams.push_back(P::floatParam("luminance" + s, "Luminance", 0.0f, 2.0f, 1.0f, "Range " + std::to_string(i + 1)));
        remapParams.push_back(P::floatParam("strength" + s, "Strength", 0.0f, 1.0f, 0.0f, "Range " + std::to_string(i + 1)));
    }
    r.add({"cf.color_remap", "Color Remap", category::Color,
           "Changes selected colors with up to four independent, feathered ranges.",
           std::move(remapParams), applyColorRemap});
}

} // namespace cf
