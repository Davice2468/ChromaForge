// ChromaForge - procedural test images for the headless harness
#pragma once

#include "../core/Image.h"

namespace cf {

// variant 0: bright studio scene with HDR lights, color patches, ramp, detail
// variant 1: dark night scene with small HDR lights and neon color
// variant 2: flat mid-gray (mask inspection)
// variant 3: smooth vertical ramp (banding/dither inspection)
Image makeTestImage(int width, int height, int variant = 0);

} // namespace cf
