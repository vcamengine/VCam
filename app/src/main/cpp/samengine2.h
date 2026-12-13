// Sam Engine 2: Vcam's own photo finishing, applied to the rendered photo right before it is
// encoded (PhotonEngine.beforeEncode). The aim is a photo that keeps the scene's real colours,
// skin tone and fine texture: the tone curve stays gentle, local contrast works on a separated
// detail layer, and chroma is smoothed and then pulled back where skin is detected.
#pragma once

#include <cstdint>

namespace samengine2 {

struct Report {
    // Strength the photo was finished with, in percent
    int strength;
    // Share of the pixels the skin guard pulled back, in per mille
    int skinPermille;
    // Time spent, milliseconds
    int ms;
};

// Finishes RGBA_8888 pixels in place, row by row without padding, alpha kept.
// [strengthPercent] 0..100.
Report process(uint8_t* rgba, int width, int height, int strengthPercent);

}  // namespace samengine2
