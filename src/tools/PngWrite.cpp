#include "PngWrite.h"
#include <cstdio>
#include <cstring>

namespace cf {
namespace {

uint32_t crcTable[256];
bool crcReady = false;

void initCrc() {
    if (crcReady) return;
    for (uint32_t n = 0; n < 256; ++n) {
        uint32_t c = n;
        for (int k = 0; k < 8; ++k) c = (c & 1) ? (0xedb88320u ^ (c >> 1)) : (c >> 1);
        crcTable[n] = c;
    }
    crcReady = true;
}

uint32_t crc32(const uint8_t* data, size_t len, uint32_t crc = 0xffffffffu) {
    initCrc();
    for (size_t i = 0; i < len; ++i) crc = crcTable[(crc ^ data[i]) & 0xff] ^ (crc >> 8);
    return crc;
}

uint32_t adler32(const std::vector<uint8_t>& data) {
    uint32_t a = 1, b = 0;
    for (uint8_t v : data) {
        a = (a + v) % 65521u;
        b = (b + a) % 65521u;
    }
    return (b << 16) | a;
}

void putBE32(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back(uint8_t(v >> 24));
    out.push_back(uint8_t(v >> 16));
    out.push_back(uint8_t(v >> 8));
    out.push_back(uint8_t(v));
}

void writeChunk(std::vector<uint8_t>& out, const char type[5], const std::vector<uint8_t>& data) {
    putBE32(out, uint32_t(data.size()));
    size_t start = out.size();
    out.push_back(uint8_t(type[0]));
    out.push_back(uint8_t(type[1]));
    out.push_back(uint8_t(type[2]));
    out.push_back(uint8_t(type[3]));
    out.insert(out.end(), data.begin(), data.end());
    uint32_t crc = crc32(out.data() + start, 4 + data.size()) ^ 0xffffffffu;
    putBE32(out, crc);
}

std::vector<uint8_t> deflateStored(const std::vector<uint8_t>& raw) {
    std::vector<uint8_t> z;
    z.reserve(raw.size() + raw.size() / 65535 * 5 + 16);
    z.push_back(0x78);
    z.push_back(0x01);
    size_t pos = 0;
    if (raw.empty()) {
        z.push_back(1);
        z.push_back(0); z.push_back(0);
        z.push_back(0xff); z.push_back(0xff);
    }
    while (pos < raw.size()) {
        size_t n = raw.size() - pos;
        if (n > 65535) n = 65535;
        bool final = (pos + n == raw.size());
        z.push_back(final ? 1 : 0);
        uint16_t len = uint16_t(n);
        uint16_t nlen = uint16_t(~len);
        z.push_back(uint8_t(len & 0xff));
        z.push_back(uint8_t(len >> 8));
        z.push_back(uint8_t(nlen & 0xff));
        z.push_back(uint8_t(nlen >> 8));
        z.insert(z.end(), raw.begin() + pos, raw.begin() + pos + n);
        pos += n;
    }
    putBE32(z, adler32(raw));
    return z;
}

std::vector<uint8_t> buildPngFromRaw(int width, int height, int bitDepth,
                                     const std::vector<uint8_t>& raw) {
    std::vector<uint8_t> out;
    const uint8_t sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    out.insert(out.end(), sig, sig + 8);

    std::vector<uint8_t> ihdr;
    putBE32(ihdr, uint32_t(width));
    putBE32(ihdr, uint32_t(height));
    ihdr.push_back(uint8_t(bitDepth));
    ihdr.push_back(6);
    ihdr.push_back(0);
    ihdr.push_back(0);
    ihdr.push_back(0);
    writeChunk(out, "IHDR", ihdr);
    writeChunk(out, "IDAT", deflateStored(raw));
    writeChunk(out, "IEND", {});
    return out;
}

std::vector<uint8_t> buildPng(int width, int height, const std::vector<uint8_t>& rgba) {
    std::vector<uint8_t> raw;
    raw.reserve(size_t(height) * (1 + size_t(width) * 4));
    for (int y = 0; y < height; ++y) {
        raw.push_back(0);
        const uint8_t* row = rgba.data() + size_t(y) * width * 4;
        raw.insert(raw.end(), row, row + size_t(width) * 4);
    }
    return buildPngFromRaw(width, height, 8, raw);
}

} // namespace

bool writePngRGBA8(const std::string& path, int width, int height,
                   const std::vector<uint8_t>& rgba) {
    if (width <= 0 || height <= 0 || rgba.size() < size_t(width) * height * 4) return false;
    std::vector<uint8_t> png = buildPng(width, height, rgba);
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    size_t written = std::fwrite(png.data(), 1, png.size(), f);
    std::fclose(f);
    return written == png.size();
}

bool writePng(const std::string& path, const Image& img) {
    if (img.empty()) return false;
    std::vector<uint8_t> rgba(size_t(img.width) * img.height * 4);
    img.forEach([&](const Vec4& c, int x, int y) {
        size_t i = (size_t(y) * img.width + x) * 4;
        rgba[i + 0] = Image::toU8(c.r);
        rgba[i + 1] = Image::toU8(c.g);
        rgba[i + 2] = Image::toU8(c.b);
        rgba[i + 3] = Image::toU8(c.a);
    });
    return writePngRGBA8(path, img.width, img.height, rgba);
}

bool writePng16(const std::string& path, const Image& img) {
    if (img.empty()) return false;
    const int w = img.width, h = img.height;
    std::vector<uint8_t> raw;
    raw.reserve(size_t(h) * (1 + size_t(w) * 8));
    for (int y = 0; y < h; ++y) {
        raw.push_back(0);
        for (int x = 0; x < w; ++x) {
            Vec4 c = img.get(x, y);
            uint16_t ch[4] = {Image::toU16(c.r), Image::toU16(c.g),
                              Image::toU16(c.b), Image::toU16(c.a)};
            for (int i = 0; i < 4; ++i) {
                raw.push_back(uint8_t(ch[i] >> 8));
                raw.push_back(uint8_t(ch[i] & 0xff));
            }
        }
    }
    std::vector<uint8_t> png = buildPngFromRaw(w, h, 16, raw);
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    size_t written = std::fwrite(png.data(), 1, png.size(), f);
    std::fclose(f);
    return written == png.size();
}

#ifdef _WIN32
bool writePng16W(const std::wstring& path, const Image& img) {
    if (img.empty()) return false;
    const int w = img.width, h = img.height;
    std::vector<uint8_t> raw;
    raw.reserve(size_t(h) * (1 + size_t(w) * 8));
    for (int y = 0; y < h; ++y) {
        raw.push_back(0);
        for (int x = 0; x < w; ++x) {
            Vec4 c = img.get(x, y);
            uint16_t ch[4] = {Image::toU16(c.r), Image::toU16(c.g),
                              Image::toU16(c.b), Image::toU16(c.a)};
            for (int i = 0; i < 4; ++i) {
                raw.push_back(uint8_t(ch[i] >> 8));
                raw.push_back(uint8_t(ch[i] & 0xff));
            }
        }
    }
    std::vector<uint8_t> png = buildPngFromRaw(w, h, 16, raw);
    FILE* f = _wfopen(path.c_str(), L"wb");
    if (!f) return false;
    size_t written = std::fwrite(png.data(), 1, png.size(), f);
    std::fclose(f);
    return written == png.size();
}
#endif

void drawNumber(Image& img, int x, int y, int scale, int value, const Vec4& color) {
    static const uint8_t seg[10] = {
        0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7d, 0x07, 0x7f, 0x6f};
    // segment bits: a b c d e f g
    auto digit = [&](int d, int ox) {
        uint8_t s = seg[d];
        auto rect = [&](int rx, int ry, int rw, int rh) {
            for (int yy = 0; yy < rh * scale; ++yy)
                for (int xx = 0; xx < rw * scale; ++xx)
                    img.set(x + ox + rx * scale + xx, y + ry * scale + yy, color);
        };
        int w = 5, h = 9;
        if (s & 0x01) rect(1, 0, w - 2, 1);       // a
        if (s & 0x02) rect(w - 1, 1, 1, h / 2 - 1); // b
        if (s & 0x04) rect(w - 1, h / 2 + 1, 1, h / 2 - 1); // c
        if (s & 0x08) rect(1, h - 1, w - 2, 1);   // d
        if (s & 0x10) rect(0, h / 2 + 1, 1, h / 2 - 1); // e
        if (s & 0x20) rect(0, 1, 1, h / 2 - 1);   // f
        if (s & 0x40) rect(1, h / 2, w - 2, 1);   // g
    };
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%d", value);
    int ox = 0;
    for (const char* p = buf; *p; ++p) {
        if (*p >= '0' && *p <= '9') digit(*p - '0', ox);
        ox += 7 * scale;
    }
}

} // namespace cf
