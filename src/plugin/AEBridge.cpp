#include "AEBridge.h"

#include <algorithm>
#include <cstring>

namespace cf {
namespace ae {

namespace {

constexpr float kMax16 = 32768.0f; // AE 16 bpc white point (PF_MAX_CHAN16)

inline Vec4 read8(const PF_Pixel& p) {
    return {p.red / 255.0f, p.green / 255.0f, p.blue / 255.0f, p.alpha / 255.0f};
}

inline Vec4 read16(const PF_Pixel16& p) {
    const float inv = 1.0f / kMax16;
    return {p.red * inv, p.green * inv, p.blue * inv, p.alpha * inv};
}

inline Vec4 readFloat(const PF_PixelFloat& p) {
    return {p.red, p.green, p.blue, p.alpha};
}

inline void write8(PF_Pixel& p, const Vec4& c) {
    p.alpha = Image::toU8(c.a);
    p.red = Image::toU8(c.r);
    p.green = Image::toU8(c.g);
    p.blue = Image::toU8(c.b);
}

inline void write16(PF_Pixel16& p, const Vec4& c) {
    const float scale = kMax16;
    p.alpha = uint16_t(clampf(nanGuard(c.a), 0.0f, 1.0f) * scale + 0.5f);
    p.red = uint16_t(clampf(nanGuard(c.r), 0.0f, 1.0f) * scale + 0.5f);
    p.green = uint16_t(clampf(nanGuard(c.g), 0.0f, 1.0f) * scale + 0.5f);
    p.blue = uint16_t(clampf(nanGuard(c.b), 0.0f, 1.0f) * scale + 0.5f);
}

inline void writeFloat(PF_PixelFloat& p, const Vec4& c) {
    p.alpha = nanGuard(c.a);
    p.red = nanGuard(c.r);
    p.green = nanGuard(c.g);
    p.blue = nanGuard(c.b);
}

} // namespace

bool engineFormatFor(PF_PixelFormat format, PixelFormat& out) {
    switch (format) {
        case PF_PixelFormat_ARGB32: out = PixelFormat::U8; return true;
        case PF_PixelFormat_ARGB64: out = PixelFormat::U16; return true;
        case PF_PixelFormat_ARGB128: out = PixelFormat::F32; return true;
        default: return false;
    }
}

PF_PixelFormat worldFormat(PF_InData* in_data, PF_OutData* out_data, const PF_EffectWorld& world) {
    if (!in_data) return PF_PixelFormat_INVALID;
    AEFX_SuiteScoper<PF_WorldSuite2, true> suites(in_data, kPFWorldSuite, kPFWorldSuiteVersion2,
                                                 out_data);
    PF_PixelFormat format = PF_PixelFormat_INVALID;
    if (!suites.get()) return PF_PixelFormat_INVALID;
    if (suites->PF_GetPixelFormat(&world, &format) != PF_Err_NONE) return PF_PixelFormat_INVALID;
    return format;
}

bool worldToImage(const PF_EffectWorld& src, PixelFormat format, Image& out) {
    if (src.width <= 0 || src.height <= 0 || !src.data) return false;
    if (src.width > 32768 || src.height > 32768) return false;
    out.resize(src.width, src.height, format);
    const uint8_t* base = reinterpret_cast<const uint8_t*>(src.data);
    const int stride = src.rowbytes;

    if (format == PixelFormat::U8) {
        for (int y = 0; y < src.height; ++y) {
            const PF_Pixel* row = reinterpret_cast<const PF_Pixel*>(base + size_t(y) * size_t(stride));
            for (int x = 0; x < src.width; ++x) out.set(x, y, read8(row[x]));
        }
    } else if (format == PixelFormat::U16) {
        for (int y = 0; y < src.height; ++y) {
            const PF_Pixel16* row = reinterpret_cast<const PF_Pixel16*>(base + size_t(y) * size_t(stride));
            for (int x = 0; x < src.width; ++x) out.set(x, y, read16(row[x]));
        }
    } else {
        for (int y = 0; y < src.height; ++y) {
            const PF_PixelFloat* row =
                reinterpret_cast<const PF_PixelFloat*>(base + size_t(y) * size_t(stride));
            for (int x = 0; x < src.width; ++x) out.set(x, y, readFloat(row[x]));
        }
    }
    return true;
}

bool imageToWorld(const Image& src, PF_EffectWorld& dst, PixelFormat format) {
    if (src.empty() || !dst.data) return false;
    if (src.width != dst.width || src.height != dst.height) return false;
    uint8_t* base = reinterpret_cast<uint8_t*>(dst.data);
    const int stride = dst.rowbytes;

    if (format == PixelFormat::U8) {
        for (int y = 0; y < src.height; ++y) {
            PF_Pixel* row = reinterpret_cast<PF_Pixel*>(base + size_t(y) * size_t(stride));
            for (int x = 0; x < src.width; ++x) write8(row[x], src.get(x, y));
        }
    } else if (format == PixelFormat::U16) {
        for (int y = 0; y < src.height; ++y) {
            PF_Pixel16* row = reinterpret_cast<PF_Pixel16*>(base + size_t(y) * size_t(stride));
            for (int x = 0; x < src.width; ++x) write16(row[x], src.get(x, y));
        }
    } else {
        for (int y = 0; y < src.height; ++y) {
            PF_PixelFloat* row = reinterpret_cast<PF_PixelFloat*>(base + size_t(y) * size_t(stride));
            for (int x = 0; x < src.width; ++x) writeFloat(row[x], src.get(x, y));
        }
    }
    return true;
}

void copyWorld(const PF_EffectWorld& src, PF_EffectWorld& dst) {
    if (!src.data || !dst.data || src.width <= 0 || src.height <= 0) return;
    const int bytes = std::min(src.rowbytes, dst.rowbytes);
    const int rows = std::min(src.height, dst.height);
    const uint8_t* s = reinterpret_cast<const uint8_t*>(src.data);
    uint8_t* d = reinterpret_cast<uint8_t*>(dst.data);
    for (int y = 0; y < rows; ++y) std::memcpy(d + size_t(y) * dst.rowbytes, s + size_t(y) * src.rowbytes, size_t(bytes));
}

bool worldToPreview(const PF_EffectWorld& src, PixelFormat format, int maxWidth, Image& out) {
    if (src.width <= 0 || src.height <= 0 || !src.data) return false;
    const int maxDim = std::max(64, maxWidth);
    int tw = src.width;
    int th = src.height;
    if (tw > maxDim) {
        th = std::max(1, int(std::lround(double(th) * double(maxDim) / double(tw))));
        tw = maxDim;
    }
    out.resize(tw, th, PixelFormat::F32);

    const double sx = double(src.width) / double(tw);
    const double sy = double(src.height) / double(th);
    const uint8_t* base = reinterpret_cast<const uint8_t*>(src.data);
    const int stride = src.rowbytes;

    for (int ty = 0; ty < th; ++ty) {
        const int y0 = int(ty * sy);
        const int y1 = std::min(src.height, std::max(y0 + 1, int((ty + 1) * sy)));
        for (int tx = 0; tx < tw; ++tx) {
            const int x0 = int(tx * sx);
            const int x1 = std::min(src.width, std::max(x0 + 1, int((tx + 1) * sx)));
            // Sample a small strided grid inside the source block (cheap box filter).
            const int stepX = std::max(1, (x1 - x0) / 3);
            const int stepY = std::max(1, (y1 - y0) / 3);
            Vec4 sum{0, 0, 0, 0};
            int count = 0;
            for (int y = y0; y < y1; y += stepY) {
                const uint8_t* row = base + size_t(y) * size_t(stride);
                for (int x = x0; x < x1; x += stepX) {
                    Vec4 c;
                    if (format == PixelFormat::U8) {
                        c = read8(reinterpret_cast<const PF_Pixel*>(row)[x]);
                    } else if (format == PixelFormat::U16) {
                        c = read16(reinterpret_cast<const PF_Pixel16*>(row)[x]);
                    } else {
                        c = readFloat(reinterpret_cast<const PF_PixelFloat*>(row)[x]);
                    }
                    sum.r += c.r; sum.g += c.g; sum.b += c.b; sum.a += c.a;
                    ++count;
                }
            }
            if (count > 0) {
                const float inv = 1.0f / float(count);
                out.set(tx, ty, {sum.r * inv, sum.g * inv, sum.b * inv, sum.a * inv});
            }
        }
    }
    return true;
}

} // namespace ae
} // namespace cf
