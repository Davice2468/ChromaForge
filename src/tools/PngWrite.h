// ChromaForge - dependency-free PNG writer (8-bit RGBA, stored deflate)
#pragma once

#include "../core/Image.h"
#include <cstdint>
#include <string>
#include <vector>

namespace cf {

bool writePng(const std::string& path, const Image& img);
bool writePngRGBA8(const std::string& path, int width, int height,
                   const std::vector<uint8_t>& rgba);
// 16-bit RGBA export (keeps HDR-free highlight precision from U16/F32 sources).
bool writePng16(const std::string& path, const Image& img);
#ifdef _WIN32
bool writePng16W(const std::wstring& path, const Image& img);
#endif

// Small 7-segment style number renderer used by the contact-sheet tool.
void drawNumber(Image& img, int x, int y, int scale, int value, const Vec4& color);

} // namespace cf
