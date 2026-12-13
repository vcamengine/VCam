// Sam Engine 2's pipeline. Everything is done on 8-bit sRGB values: a 4x downscaled luma goes
// through a guided filter, which separates the base (tone) from the detail (texture), so the tone
// curve can lift shadows without flattening the texture and the detail can be sharpened without
// halos. Chroma is smoothed on the same scale and left alone around skin, where it is easiest to
// see a colour drift. Photon has already merged the burst and HDRX has rendered it, so this stage
// only has to finish what is there; it does not invent dynamic range.
#include "samengine2.h"

#include <android/log.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <thread>
#include <vector>

#define LOG_TAG "SamEngine2"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)

namespace {

constexpr float kLumaR = 0.299f;
constexpr float kLumaG = 0.587f;
constexpr float kLumaB = 0.114f;
// The luma and chroma planes the guided filter works on are this much smaller than the photo
constexpr int kScale = 4;

void boxBlur(const std::vector<float>& in, std::vector<float>& out, int w, int h, int r,
             std::vector<float>& prefix, std::vector<float>& row) {
    // Horizontal, one row at a time through a running sum
    for (int y = 0; y < h; y++) {
        const float* s = &in[y * w];
        for (int x = 0; x < w; x++) prefix[x + 1] = prefix[x] + s[x];
        for (int x = 0; x < w; x++) {
            const int lo = std::max(0, x - r);
            const int hi = std::min(w - 1, x + r);
            row[x] = (prefix[hi + 1] - prefix[lo]) / float(hi - lo + 1);
        }
        std::memcpy(&out[y * w], row.data(), sizeof(float) * w);
    }
    // Vertical, one column at a time
    for (int x = 0; x < w; x++) {
        for (int y = 0; y < h; y++) prefix[y + 1] = prefix[y] + out[y * w + x];
        for (int y = 0; y < h; y++) {
            const int lo = std::max(0, y - r);
            const int hi = std::min(h - 1, y + r);
            row[y] = (prefix[hi + 1] - prefix[lo]) / float(hi - lo + 1);
        }
        for (int y = 0; y < h; y++) out[y * w + x] = row[y];
    }
}

// Guided filter with a box window, the usual O(n) approximation: the base follows the image
// where it is flat and keeps edges where it has variance.
void guidedFilter(const std::vector<float>& src, std::vector<float>& dst, int w, int h, int r,
                  float eps, std::vector<float>& work, std::vector<float>& scratch,
                  std::vector<float>& prefix, std::vector<float>& row) {
    const int n = w * h;
    std::vector<float> mean(n), meanSq(n), a(n), b(n);
    work.resize(n);
    for (int i = 0; i < n; i++) work[i] = src[i] * src[i];
    boxBlur(src, mean, w, h, r, prefix, row);
    boxBlur(work, meanSq, w, h, r, prefix, row);
    for (int i = 0; i < n; i++) {
        const float var = std::max(0.f, meanSq[i] - mean[i] * mean[i]);
        const float ai = var / (var + eps);
        a[i] = ai;
        b[i] = mean[i] - ai * mean[i];
    }
    scratch.resize(n);
    boxBlur(a, scratch, w, h, r, prefix, row);
    boxBlur(b, work, w, h, r, prefix, row);
    dst.resize(n);
    for (int i = 0; i < n; i++) dst[i] = scratch[i] * src[i] + work[i];
}

int clampInt(int v, int lo, int hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

float bilinear(const std::vector<float>& plane, int w, int h, float sx, float sy) {
    const float fx = std::min(std::max(sx, 0.f), float(w - 1));
    const float fy = std::min(std::max(sy, 0.f), float(h - 1));
    const int x0 = int(fx);
    const int y0 = int(fy);
    const int x1 = std::min(x0 + 1, w - 1);
    const int y1 = std::min(y0 + 1, h - 1);
    const float tx = fx - float(x0);
    const float ty = fy - float(y0);
    const float top = plane[y0 * w + x0] * (1 - tx) + plane[y0 * w + x1] * tx;
    const float bottom = plane[y1 * w + x0] * (1 - tx) + plane[y1 * w + x1] * tx;
    return top * (1 - ty) + bottom * ty;
}

}  // namespace

namespace samengine2 {

Report process(uint8_t* rgba, int width, int height, int strengthPercent) {
    Report report{};
    const int strength = clampInt(strengthPercent, 0, 100);
    if (rgba == nullptr || width < 16 || height < 16 || strength == 0) return report;
    report.strength = strength;
    const float s = strength / 100.f;

    const int sw = (width + kScale - 1) / kScale;
    const int sh = (height + kScale - 1) / kScale;
    const int sn = sw * sh;

    std::vector<float> lumaSmall(sn), cbSmall(sn), crSmall(sn);
    std::vector<int> counts(sn, 0);
    for (int y = 0; y < height; y++) {
        const int sy = y / kScale;
        const size_t row = size_t(y) * width * 4;
        for (int x = 0; x < width; x++) {
            const uint8_t* p = rgba + row + size_t(x) * 4;
            const float r = p[0], g = p[1], b = p[2];
            const int i = sy * sw + x / kScale;
            lumaSmall[i] += kLumaR * r + kLumaG * g + kLumaB * b;
            cbSmall[i] += -0.168736f * r - 0.331264f * g + 0.5f * b + 128.f;
            crSmall[i] += 0.5f * r - 0.418688f * g - 0.081312f * b + 128.f;
            counts[i]++;
        }
    }
    for (int i = 0; i < sn; i++) {
        const float c = counts[i] ? 1.f / counts[i] : 0.f;
        lumaSmall[i] *= c;
        cbSmall[i] *= c;
        crSmall[i] *= c;
    }

    // Radius about a hundredth of the short side; eps in levels squared
    const int radius = clampInt(std::min(sw, sh) / 32, 1, 6);
    std::vector<float> base, work, scratch, prefix(std::max(sw, sh) + 1), row(std::max(sw, sh));
    guidedFilter(lumaSmall, base, sw, sh, radius, 24.f, work, scratch, prefix, row);
    // Chroma's noise is filtered a little harder, it carries less detail
    std::vector<float> cbBase(sn), crBase(sn);
    boxBlur(cbSmall, cbBase, sw, sh, radius, prefix, row);
    boxBlur(crSmall, crBase, sw, sh, radius, prefix, row);

    const float gamma = 1.f / (1.f + 0.22f * s);
    const float detailGain = 1.f + 0.50f * s;
    const float knee = 0.78f;
    const int bands = clampInt(int(std::thread::hardware_concurrency()), 1, 8);
    std::vector<int> skinCounts(bands, 0);

    auto finishBand = [&](int band) {
        const int first = band * height / bands;
        const int end = (band + 1) * height / bands;
        float sx = (width > 1) ? float(sw) / width : 1.f;
        float sy = (height > 1) ? float(sh) / height : 1.f;
        for (int y = first; y < end; y++) {
            const float fy = (y + 0.5f) * sy - 0.5f;
            uint8_t* p = rgba + size_t(y) * width * 4;
            for (int x = 0; x < width; x++, p += 4) {
                const float r = p[0], g = p[1], b = p[2];
                const float yl = kLumaR * r + kLumaG * g + kLumaB * b;
                const float fx = (x + 0.5f) * sx - 0.5f;
                const float baseL = bilinear(base, sw, sh, fx, fy);
                const float cb = -0.168736f * r - 0.331264f * g + 0.5f * b + 128.f;
                const float cr = 0.5f * r - 0.418688f * g - 0.081312f * b + 128.f;
                const bool skin = cr > 135.f && cr < 178.f && cb > 72.f && cb < 130.f &&
                                  yl > 40.f;
                if (skin) skinCounts[band]++;

                // Tone: gentle lift, then a soft knee so highlights do not clip on a hard edge
                float t = std::max(0.f, std::min(255.f, baseL)) / 255.f;
                t = std::pow(t, gamma);
                if (t > knee) {
                    float v = (t - knee) / (1.f - knee);
                    v = v / (1.f + 0.45f * s * v);
                    t = knee + (1.f - knee) * v;
                }
                // Skin is left closer to the tone the camera gave it
                const float toneBlend = skin ? 0.65f : 1.f;
                const float baseOut = baseL + (t * 255.f - baseL) * toneBlend;

                // Detail: soft threshold keeps low light noise from growing with the gain
                float d = yl - baseL;
                d *= std::fabs(d) / (std::fabs(d) + 1.5f);
                d *= detailGain * (skin ? 0.75f : 1.f);
                d = std::max(-60.f, std::min(60.f, d));
                const float outL = std::max(0.f, std::min(255.f, baseOut + d));

                // Chroma: the smoothed plane where the photo is dark, original on skin
                float outCb = cb, outCr = cr;
                if (!skin) {
                    const float dark = std::max(0.f, 1.f - yl / 90.f);
                    const float blend = s * (0.25f + 0.35f * dark);
                    outCb = cb + (bilinear(cbBase, sw, sh, fx, fy) - cb) * blend;
                    outCr = cr + (bilinear(crBase, sw, sh, fx, fy) - cr) * blend;
                }

                float ro = outL + 1.402f * (outCr - 128.f);
                float go = outL - 0.344136f * (outCb - 128.f) - 0.714136f * (outCr - 128.f);
                float bo = outL + 1.772f * (outCb - 128.f);
                p[0] = uint8_t(std::max(0.f, std::min(255.f, ro)));
                p[1] = uint8_t(std::max(0.f, std::min(255.f, go)));
                p[2] = uint8_t(std::max(0.f, std::min(255.f, bo)));
            }
        }
    };

    long start = 0;
    {
        const auto t0 = std::chrono::steady_clock::now();
        std::vector<std::thread> threads;
        threads.reserve(bands);
        for (int b = 1; b < bands; b++) threads.emplace_back(finishBand, b);
        finishBand(0);
        for (auto& thread : threads) thread.join();
        start = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - t0).count();
    }

    int skin = 0;
    for (int c : skinCounts) skin += c;
    report.skinPermille = int(1000.0 * skin / (double(width) * height));
    report.ms = int(start);
    LOGI("v1 strength %d, skin %d/1000, %d ms", report.strength, report.skinPermille, report.ms);
    return report;
}

}  // namespace samengine2
