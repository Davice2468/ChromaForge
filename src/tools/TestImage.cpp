#include "TestImage.h"
#include <cmath>
#include <vector>

namespace cf {
namespace {

struct Patch { const char* name; Vec3 color; };

// Named reference colors (original approximations, no third-party data).
const Patch kPatches[24] = {
    {"dark skin",   {0.35f, 0.24f, 0.18f}},
    {"light skin",  {0.78f, 0.60f, 0.48f}},
    {"blue sky",    {0.36f, 0.52f, 0.72f}},
    {"foliage",     {0.30f, 0.44f, 0.22f}},
    {"blue flower", {0.38f, 0.42f, 0.66f}},
    {"bluish green",{0.34f, 0.68f, 0.62f}},
    {"orange",      {0.86f, 0.48f, 0.14f}},
    {"purple blue", {0.28f, 0.32f, 0.62f}},
    {"moderate red",{0.70f, 0.24f, 0.26f}},
    {"purple",      {0.38f, 0.20f, 0.42f}},
    {"yellow green",{0.56f, 0.70f, 0.22f}},
    {"orange yellow",{0.90f, 0.62f, 0.14f}},
    {"blue",        {0.14f, 0.24f, 0.58f}},
    {"green",       {0.20f, 0.52f, 0.28f}},
    {"red",         {0.72f, 0.16f, 0.16f}},
    {"yellow",      {0.90f, 0.82f, 0.18f}},
    {"magenta",     {0.72f, 0.22f, 0.54f}},
    {"cyan",        {0.16f, 0.60f, 0.68f}},
    {"white",       {0.92f, 0.92f, 0.92f}},
    {"neutral 8",   {0.72f, 0.72f, 0.72f}},
    {"neutral 6.5", {0.54f, 0.54f, 0.54f}},
    {"neutral 5",   {0.38f, 0.38f, 0.38f}},
    {"neutral 3.5", {0.22f, 0.22f, 0.22f}},
    {"black",       {0.06f, 0.06f, 0.06f}},
};

inline void blendPixel(Image& img, int x, int y, const Vec3& color, float alpha) {
    if (alpha <= 0.0f) return;
    Vec4 c = img.get(x, y);
    c.r = lerpf(c.r, color.r, saturate(alpha));
    c.g = lerpf(c.g, color.g, saturate(alpha));
    c.b = lerpf(c.b, color.b, saturate(alpha));
    img.set(x, y, c);
}

void addGlow(Image& img, float cx, float cy, float radius, const Vec3& color, float peak) {
    for (int y = 0; y < img.height; ++y) {
        for (int x = 0; x < img.width; ++x) {
            float u = (x + 0.5f) / float(img.width);
            float v = (y + 0.5f) / float(img.height);
            float dx = (u - cx) * float(img.width) / float(img.height);
            float dy = v - cy;
            float d = std::sqrt(dx * dx + dy * dy) / std::max(radius, 1e-4f);
            if (d > 4.0f) continue;
            float core = std::exp(-d * d * 6.0f);
            float halo = 0.22f * std::exp(-d * 1.6f);
            float k = peak * (core + halo);
            Vec4 c = img.get(x, y);
            c.r += color.r * k;
            c.g += color.g * k;
            c.b += color.b * k;
            img.set(x, y, c);
        }
    }
}

void addSpot(Image& img, float u, float v, float radius, const Vec3& color, float peak) {
    for (int y = 0; y < img.height; ++y) {
        for (int x = 0; x < img.width; ++x) {
            float px = (x + 0.5f) / float(img.width);
            float py = (y + 0.5f) / float(img.height);
            float dx = (px - u) * float(img.width) / float(img.height);
            float dy = py - v;
            float d = std::sqrt(dx * dx + dy * dy);
            if (d > radius * 3.0f) continue;
            float k = std::exp(-d * d / std::max(radius * radius * 0.08f, 1e-6f));
            Vec4 c = img.get(x, y);
            c.r += color.r * peak * k;
            c.g += color.g * peak * k;
            c.b += color.b * peak * k;
            img.set(x, y, c);
        }
    }
}

void drawRect(Image& img, float x0, float y0, float x1, float y1, const Vec3& color, float alpha = 1.0f) {
    int ix0 = std::max(0, int(x0 * img.width));
    int ix1 = std::min(img.width, int(x1 * img.width));
    int iy0 = std::max(0, int(y0 * img.height));
    int iy1 = std::min(img.height, int(y1 * img.height));
    for (int y = iy0; y < iy1; ++y)
        for (int x = ix0; x < ix1; ++x)
            blendPixel(img, x, y, color, alpha);
}

void drawEllipse(Image& img, float cx, float cy, float rx, float ry, const Vec3& color, float feather = 0.01f) {
    float aspect = img.height > 0 ? float(img.width) / float(img.height) : 1.0f;
    for (int y = 0; y < img.height; ++y) {
        for (int x = 0; x < img.width; ++x) {
            float u = (x + 0.5f) / float(img.width);
            float v = (y + 0.5f) / float(img.height);
            float dx = (u - cx) * aspect / std::max(rx, 1e-4f);
            float dy = (v - cy) / std::max(ry, 1e-4f);
            float d = std::sqrt(dx * dx + dy * dy);
            float a = 1.0f - smoothstepf(1.0f - feather, 1.0f + feather, d);
            if (a <= 0.0f) continue;
            blendPixel(img, x, y, color, a);
        }
    }
}

} // namespace

Image makeTestImage(int width, int height, int variant) {
    width = std::max(16, width);
    height = std::max(9, height);
    Image img(width, height, PixelFormat::F32);
    float aspect = float(width) / float(height);

    if (variant == 2) {
        img.clear(0.5f, 0.5f, 0.5f, 1.0f);
        return img;
    }
    if (variant == 3) {
        // Narrow ramp: only ~20 8-bit levels across the frame, so banding is
        // visible and dither can be measured by spatial transitions.
        for (int y = 0; y < height; ++y) {
            float t = (y + 0.5f) / float(height);
            float g = 0.18f + t * 0.08f;
            Vec4 c{g, g * 0.985f, g * 0.97f, 1.0f};
            for (int x = 0; x < width; ++x) img.set(x, y, c);
        }
        return img;
    }

    // Base scene: cool shadowed background with a warm floor bounce.
    for (int y = 0; y < height; ++y) {
        float v = (y + 0.5f) / float(height);
        for (int x = 0; x < width; ++x) {
            float u = (x + 0.5f) / float(width);
            float vignette = 1.0f - 0.35f * std::sqrt(sq(u - 0.5f) + sq(v - 0.5f));
            Vec3 c{0.05f + 0.03f * v, 0.065f + 0.045f * v, 0.10f + 0.05f * v};
            c.r += 0.05f * std::max(0.0f, v - 0.5f) * 2.0f;
            c.g += 0.03f * std::max(0.0f, v - 0.5f) * 2.0f;
            img.set(x, y, Vec4(c * vignette, 1.0f));
        }
    }

    if (variant == 0) {
        // Large HDR studio lights.
        addGlow(img, 0.80f, 0.20f, 0.28f, {1.0f, 0.72f, 0.42f}, 2.6f);
        addGlow(img, 0.18f, 0.78f, 0.24f, {0.30f, 0.62f, 1.0f}, 1.6f);
        addSpot(img, 0.82f, 0.18f, 0.010f, {1.0f, 0.9f, 0.75f}, 8.0f);
        addSpot(img, 0.86f, 0.24f, 0.006f, {0.8f, 0.9f, 1.0f}, 6.0f);
        addSpot(img, 0.15f, 0.72f, 0.007f, {0.5f, 0.8f, 1.0f}, 5.0f);

        // High-frequency detail patch (rings + checker).
        int px0 = int(0.05f * width), px1 = int(0.32f * width);
        int py0 = int(0.06f * height), py1 = int(0.36f * height);
        for (int y = py0; y < py1; ++y) {
            for (int x = px0; x < px1; ++x) {
                float u = (x + 0.5f) / float(width);
                float v = (y + 0.5f) / float(height);
                float dx = (u - 0.185f) * aspect;
                float dy = v - 0.21f;
                float d = std::sqrt(dx * dx + dy * dy);
                float rings = 0.5f + 0.5f * std::sin(d * 320.0f);
                float checker = ((x / 3 + y / 3) & 1) ? 0.82f : 0.18f;
                float detail = lerpf(rings, checker, 0.45f);
                Vec3 c{0.18f + detail * 0.62f, 0.20f + detail * 0.55f, 0.24f + detail * 0.40f};
                img.set(x, y, Vec4(c, 1.0f));
            }
        }

        // 24 color patches.
        float gx = 0.045f, gy = 0.44f;
        float pw = 0.062f, ph = 0.075f, gap = 0.007f;
        for (int row = 0; row < 4; ++row) {
            for (int col = 0; col < 6; ++col) {
                float x0 = gx + col * (pw + gap);
                float y0 = gy + row * (ph + gap);
                drawRect(img, x0, y0, x0 + pw, y0 + ph, kPatches[row * 6 + col].color);
            }
        }

        // Smooth skin-tone subject.
        drawEllipse(img, 0.66f, 0.52f, 0.13f, 0.26f, {0.62f, 0.44f, 0.34f}, 0.02f);
        drawEllipse(img, 0.66f, 0.40f, 0.075f, 0.095f, {0.74f, 0.56f, 0.45f}, 0.03f);
        drawEllipse(img, 0.69f, 0.39f, 0.018f, 0.014f, {0.10f, 0.12f, 0.14f}, 0.10f);
        drawEllipse(img, 0.63f, 0.39f, 0.018f, 0.014f, {0.10f, 0.12f, 0.14f}, 0.10f);

        // Neutral ramp for banding and tone checks.
        int steps = 14;
        float rx0 = 0.55f, rx1 = 0.95f;
        float ry0 = 0.86f, ry1 = 0.94f;
        for (int i = 0; i < steps; ++i) {
            float t = float(i) / float(steps - 1);
            float x0 = rx0 + (rx1 - rx0) * float(i) / float(steps);
            float x1 = rx0 + (rx1 - rx0) * float(i + 1) / float(steps);
            Vec3 g{t, t, t};
            drawRect(img, x0, ry0, x1 + 0.001f, ry1, g);
        }

        // Subtle sensor-like texture in the lower area.
        for (int y = int(0.60f * height); y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                float h = rand01(7u, x / 2, y / 2) - 0.5f;
                Vec4 c = img.get(x, y);
                c.r += h * 0.012f; c.g += h * 0.012f; c.b += h * 0.012f;
                img.set(x, y, c);
            }
        }
    } else {
        // Night scene: dark with small, very bright practical lights.
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                float u = (x + 0.5f) / float(width);
                float v = (y + 0.5f) / float(height);
                Vec3 c{0.012f + 0.01f * v, 0.014f + 0.012f * v, 0.022f + 0.02f * v};
                // Neon strip on the left.
                float strip = 1.0f - smoothstepf(0.0f, 0.012f, std::fabs(u - 0.10f));
                c.g += strip * 0.35f;
                c.b += strip * 0.45f;
                img.set(x, y, Vec4(c, 1.0f));
            }
        }
        addSpot(img, 0.28f, 0.35f, 0.010f, {1.0f, 0.55f, 0.2f}, 14.0f);
        addSpot(img, 0.52f, 0.28f, 0.006f, {0.6f, 0.8f, 1.0f}, 10.0f);
        addSpot(img, 0.78f, 0.62f, 0.012f, {1.0f, 0.25f, 0.2f}, 9.0f);
        addSpot(img, 0.68f, 0.18f, 0.005f, {1.0f, 0.9f, 0.7f}, 12.0f);
        addGlow(img, 0.28f, 0.35f, 0.16f, {1.0f, 0.55f, 0.2f}, 0.35f);
        addGlow(img, 0.78f, 0.62f, 0.14f, {1.0f, 0.2f, 0.15f}, 0.28f);
        addGlow(img, 0.10f, 0.5f, 0.10f, {0.2f, 0.8f, 1.0f}, 0.35f);
        drawEllipse(img, 0.50f, 0.72f, 0.16f, 0.20f, {0.06f, 0.07f, 0.09f}, 0.05f);
    }

    return img;
}

} // namespace cf
