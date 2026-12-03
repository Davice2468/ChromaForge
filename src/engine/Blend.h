// ChromaForge - blend modes and mask engine
#pragma once

#include "Effect.h"

namespace cf {

Vec3 blendChannel(const Vec3& base, const Vec3& layer, BlendMode mode);

// Blend `layer` over `base` using mode and coverage (0..1). Alpha follows the
// layer where it expands coverage, otherwise keeps base alpha.
Vec4 blendPixel(const Vec4& base, const Vec4& layer, BlendMode mode, float coverage);

// Evaluates the universal mask of an effect instance at normalized coords and
// luminance. Returns 0..1 coverage.
float evaluateMask(const MaskSettings& m, float u, float v, float luminance,
                   float imageAspect, float pixelAspect);

} // namespace cf
