// ChromaForge - conversion between After Effects effect worlds and engine images
#pragma once

#include "AEHeaders.h"
#include "../core/Image.h"

namespace cf {
namespace ae {

// Maps an AE pixel format to the engine buffer format. Returns false for
// unsupported (e.g. Premiere-only) formats.
bool engineFormatFor(PF_PixelFormat format, PixelFormat& out);

// Reads the pixel format of a world through the PF World Suite.
PF_PixelFormat worldFormat(PF_InData* in_data, PF_OutData* out_data, const PF_EffectWorld& world);

// Converts a host world into an engine image (premultiplied alpha, native depth).
bool worldToImage(const PF_EffectWorld& src, PixelFormat format, Image& out);

// Writes an engine image back into a host world of identical dimensions.
bool imageToWorld(const Image& src, PF_EffectWorld& dst, PixelFormat format);

// Copies rows host-to-host (used for error fallbacks and empty chains).
void copyWorld(const PF_EffectWorld& src, PF_EffectWorld& dst);

// Fast preview-sized reduction of a host world (strided box filter).
bool worldToPreview(const PF_EffectWorld& src, PixelFormat format, int maxWidth, Image& out);

} // namespace ae
} // namespace cf
