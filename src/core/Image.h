// ChromaForge - image buffer with native 8/16/32 bpc storage
#pragma once

#include "CFMath.h"
#include <cstring>
#include <vector>

namespace cf {

enum class PixelFormat { U8 = 8, U16 = 16, F32 = 32 };

inline int bytesPerChannel(PixelFormat f) {
    switch (f) {
        case PixelFormat::U8: return 1;
        case PixelFormat::U16: return 2;
        default: return 4;
    }
}

// 4-channel RGBA image. U8/U16 values are normalized (0..1); F32 may be HDR.
// Storage is interleaved RGBA. AE adapters convert from/to host layouts.
class Image {
public:
    Image() = default;
    Image(int w, int h, PixelFormat fmt = PixelFormat::F32) { resize(w, h, fmt); }

    void resize(int w, int h, PixelFormat fmt) {
        width = std::max(0, w);
        height = std::max(0, h);
        format = fmt;
        const size_t px = size_t(width) * size_t(height);
        data.resize(px * 4 * size_t(bytesPerChannel(fmt)));
        clear(0.0f, 0.0f, 0.0f, 0.0f);
    }

    bool empty() const { return width <= 0 || height <= 0 || data.empty(); }
    size_t byteSize() const { return data.size(); }
    int stride() const { return width * 4 * bytesPerChannel(format); }
    int channelCount() const { return 4; }

    void clear(float r, float g, float b, float a) {
        forEach([&](Vec4& c, int, int) { c = {r, g, b, a}; });
    }

    Vec4 get(int x, int y) const {
        if (x < 0 || y < 0 || x >= width || y >= height) return {0, 0, 0, 0};
        switch (format) {
            case PixelFormat::U8: {
                const uint8_t* p = reinterpret_cast<const uint8_t*>(data.data()) + (size_t(y) * width + x) * 4;
                return {p[0] / 255.0f, p[1] / 255.0f, p[2] / 255.0f, p[3] / 255.0f};
            }
            case PixelFormat::U16: {
                const uint16_t* p = reinterpret_cast<const uint16_t*>(data.data()) + (size_t(y) * width + x) * 4;
                return {p[0] / 65535.0f, p[1] / 65535.0f, p[2] / 65535.0f, p[3] / 65535.0f};
            }
            default: {
                const float* p = reinterpret_cast<const float*>(data.data()) + (size_t(y) * width + x) * 4;
                return {p[0], p[1], p[2], p[3]};
            }
        }
    }

    void set(int x, int y, const Vec4& c) {
        if (x < 0 || y < 0 || x >= width || y >= height) return;
        switch (format) {
            case PixelFormat::U8: {
                uint8_t* p = reinterpret_cast<uint8_t*>(data.data()) + (size_t(y) * width + x) * 4;
                p[0] = toU8(c.r); p[1] = toU8(c.g); p[2] = toU8(c.b); p[3] = toU8(c.a);
                break;
            }
            case PixelFormat::U16: {
                uint16_t* p = reinterpret_cast<uint16_t*>(data.data()) + (size_t(y) * width + x) * 4;
                p[0] = toU16(c.r); p[1] = toU16(c.g); p[2] = toU16(c.b); p[3] = toU16(c.a);
                break;
            }
            default: {
                float* p = reinterpret_cast<float*>(data.data()) + (size_t(y) * width + x) * 4;
                p[0] = c.r; p[1] = c.g; p[2] = c.b; p[3] = c.a;
                break;
            }
        }
    }

    template <typename Fn>
    void forEach(Fn&& fn) {
        const int w = width, h = height;
        switch (format) {
            case PixelFormat::U8: {
                uint8_t* base = reinterpret_cast<uint8_t*>(data.data());
                for (int y = 0; y < h; ++y) {
                    uint8_t* p = base + size_t(y) * w * 4;
                    for (int x = 0; x < w; ++x, p += 4) {
                        Vec4 c{p[0] / 255.0f, p[1] / 255.0f, p[2] / 255.0f, p[3] / 255.0f};
                        fn(c, x, y);
                        p[0] = toU8(c.r); p[1] = toU8(c.g); p[2] = toU8(c.b); p[3] = toU8(c.a);
                    }
                }
                break;
            }
            case PixelFormat::U16: {
                uint16_t* base = reinterpret_cast<uint16_t*>(data.data());
                const float inv = 1.0f / 65535.0f;
                for (int y = 0; y < h; ++y) {
                    uint16_t* p = base + size_t(y) * w * 4;
                    for (int x = 0; x < w; ++x, p += 4) {
                        Vec4 c{p[0] * inv, p[1] * inv, p[2] * inv, p[3] * inv};
                        fn(c, x, y);
                        p[0] = toU16(c.r); p[1] = toU16(c.g); p[2] = toU16(c.b); p[3] = toU16(c.a);
                    }
                }
                break;
            }
            default: {
                float* base = reinterpret_cast<float*>(data.data());
                for (int y = 0; y < h; ++y) {
                    float* p = base + size_t(y) * w * 4;
                    for (int x = 0; x < w; ++x, p += 4) {
                        Vec4 c{p[0], p[1], p[2], p[3]};
                        fn(c, x, y);
                        p[0] = nanGuard(c.r); p[1] = nanGuard(c.g); p[2] = nanGuard(c.b); p[3] = nanGuard(c.a);
                    }
                }
                break;
            }
        }
    }

    template <typename Fn>
    void forEach(const Fn& fn) const {
        const int w = width, h = height;
        switch (format) {
            case PixelFormat::U8: {
                const uint8_t* base = reinterpret_cast<const uint8_t*>(data.data());
                for (int y = 0; y < h; ++y) {
                    const uint8_t* p = base + size_t(y) * w * 4;
                    for (int x = 0; x < w; ++x, p += 4)
                        fn(Vec4{p[0] / 255.0f, p[1] / 255.0f, p[2] / 255.0f, p[3] / 255.0f}, x, y);
                }
                break;
            }
            case PixelFormat::U16: {
                const uint16_t* base = reinterpret_cast<const uint16_t*>(data.data());
                const float inv = 1.0f / 65535.0f;
                for (int y = 0; y < h; ++y) {
                    const uint16_t* p = base + size_t(y) * w * 4;
                    for (int x = 0; x < w; ++x, p += 4)
                        fn(Vec4{p[0] * inv, p[1] * inv, p[2] * inv, p[3] * inv}, x, y);
                }
                break;
            }
            default: {
                const float* base = reinterpret_cast<const float*>(data.data());
                for (int y = 0; y < h; ++y) {
                    const float* p = base + size_t(y) * w * 4;
                    for (int x = 0; x < w; ++x, p += 4)
                        fn(Vec4{p[0], p[1], p[2], p[3]}, x, y);
                }
                break;
            }
        }
    }

    Image toFormat(PixelFormat fmt) const {
        if (fmt == format) return *this;
        Image out(width, height, fmt);
        out.forEach([&](Vec4& c, int x, int y) { c = get(x, y); });
        return out;
    }

    void premultiply() {
        forEach([](Vec4& c, int, int) {
            c.r *= c.a; c.g *= c.a; c.b *= c.a;
        });
    }
    void unpremultiply() {
        forEach([](Vec4& c, int, int) {
            float a = std::max(c.a, 1.0e-6f);
            c.r /= a; c.g /= a; c.b /= a;
        });
    }

    static uint8_t toU8(float v) {
        v = nanGuard(v);
        return uint8_t(clampf(v, 0.0f, 1.0f) * 255.0f + 0.5f);
    }
    static uint16_t toU16(float v) {
        v = nanGuard(v);
        return uint16_t(clampf(v, 0.0f, 1.0f) * 65535.0f + 0.5f);
    }

    int width = 0;
    int height = 0;
    PixelFormat format = PixelFormat::F32;
    std::vector<uint8_t> data;
};

} // namespace cf
