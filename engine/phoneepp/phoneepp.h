// PhoneE++: a camera finishing engine written from scratch. No Photon, no Halide, no OpenCV;
// only plain C++17 and the pixels the camera hands over.
//
// The pipeline is in three stages, the same on every platform:
//  1. capture   the platform fills BGRA_8888 frames (AVFoundation on iOS, Camera2 on Android)
//  2. bridge    the locked memory pointer, width, height and row stride come here untouched
//  3. process   align and merge the frames, then finish tone, chroma and texture
//
// Every function works in place on caller memory: no allocations belong to a frame, so a camera
// callback can call merge()/finish() without copying the image first.
#pragma once

#include <cstdint>

namespace phoneepp {

// A BGRA_8888 frame, top row first. [stride] is in bytes and may be larger than width * 4.
struct Image {
    const uint8_t* pixels;
    int width;
    int height;
    int stride;
};

struct Params {
    // How hard the finishing stage works, percent. 60 is the reference look.
    int strength = 60;
    // Alignment search radius in full resolution pixels
    int maxShift = 32;
    // Byte order of the buffers: true BGRA (camera output), false RGBA (Android Bitmap)
    bool bgra = true;
};

struct Report {
    int frames = 0;
    // Shift of the last aligned frame against the reference, full resolution pixels
    int dx = 0;
    int dy = 0;
    // Luma noise of the merged result, levels (0-255 scale)
    float noise = 0.f;
    // Share of the pixels the skin guard pulled back, in per mille
    int skinPermille = 0;
    int mergeMs = 0;
    int finishMs = 0;
};

// Finds the shift of [frame] against [reference] on a luma pyramid, ±maxShift full resolution
// pixels. Returns false if the frames do not have the same size.
bool align(const Image& reference, const Image& frame, int maxShift, int* dx, int* dy);

// Aligns [count] frames to frames[0], merges them with an outlier rejection and writes the
// result to [out] (BGRA_8888, outStride bytes per row, at least width * 4).
// [count] 1..8. [report] may be null.
bool merge(const Image* frames, int count, uint8_t* out, int outStride, const Params& params,
           Report* report);

// Finishes a merged photo in place: tone with a soft shoulder, separated detail, chroma noise
// smoothed where the photo is dark, colour and detail pulled back on skin. [strength] 0..100.
// Pixels through [stride] bytes per row are read and written; other bytes are untouched.
Report finish(uint8_t* pixels, int width, int height, int stride, const Params& params);

}  // namespace phoneepp
