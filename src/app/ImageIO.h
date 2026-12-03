// ChromaForge - image import/export (WIC + built-in 16-bit PNG writer)
#pragma once

#include "../core/Image.h"
#include <string>

namespace cf {

struct ImageLoadResult {
    bool ok = false;
    bool sixteenBit = false;
    std::wstring error;
};

ImageLoadResult loadImageFile(const std::wstring& path, Image& out);

// Writes an 8-bit PNG or JPEG through WIC. `jpeg` selects the container from
// the file extension unless explicitly forced.
bool saveImageFile(const std::wstring& path, const Image& straightAlpha, bool forceJpeg,
                   std::wstring& error);

bool savePng16File(const std::wstring& path, const Image& straightAlpha, std::wstring& error);

} // namespace cf
