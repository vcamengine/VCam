// PhoneE++'s processing core. See phoneepp.h for the contract.
//
// Nothing here knows about a camera or an operating system. Frames are BGRA_8888; all geometry
// is top row first; every loop is written so the plain compiler can vectorize it (no intrinsics
// yet: the CPU path must also run where NEON is unavailable).
#include "phoneepp.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <thread>
#include <vector>

namespace {

constexpr float kLumaR = 0.299f;
constexpr float kLumaG = 0.587f;
constexpr float kLumaB = 0.114f;

int clampi(int v, int lo, int hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

float clampf(float v, float lo, float hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

// Luma plane at 1/[scale], block averaged, in levels.
void lumaPlane(const phoneepp::Image& image, int scale, std::vector<float>& out, int* outW,
               int* outH) {
    const int w = (image.width + scale - 1) / scale;
    const int h = (image.height + scale - 1) / scale;
    out.assign(size_t(w) * h, 0.f);
    std::vector<int> counts(size_t(w) * h, 0);
    for (int y = 0; y < image.height; y++) {
        const uint8_t* row = image.pixels + size_t(y) * image.stride;
        for (int x = 0; x < image.width; x++) {
            const uint8_t* p = row + size_t(x) * 4;
            const float luma = kLumaR * p[2] + kLumaG * p[1] + kLumaB * p[0];
            const size_t i = size_t(y / scale) * w + x / scale;
            out[i] += luma;
            counts[i]++;
        }
    }
    for (size_t i = 0; i < out.size(); i++) {
        if (counts[i]) out[i] /= counts[i];
    }
    *outW = w;
    *outH = h;
}

// Mean absolute difference of [a] and [b] read at (x + dx, y + dy), sampled every [step] pixels
// on the overlapping area.
float sad(const std::vector<float>& a, int aw, int ah, const std::vector<float>& b, int bw,
          int bh, int dx, int dy, int step) {
    (void)aw;
    (void)ah;
    const int x0 = std::max(0, -dx);
    const int x1 = std::min(bw, bw - dx);
    const int y0 = std::max(0, -dy);
    const int y1 = std::min(bh, bh - dy);
    if (x1 - x0 < 8 || y1 - y0 < 8) return 1e9f;
    double sum = 0;
    long n = 0;
    for (int y = y0; y < y1; y += step) {
        const float* ra = &a[size_t(y) * aw];
        const float* rb = &b[size_t(y + dy) * bw];
        for (int x = x0; x < x1; x += step) {
            sum += std::fabs(ra[x] - rb[x + dx]);
            n++;
        }
    }
    return n ? float(sum / n) : 1e9f;
}

void search(const std::vector<float>& ref, int rw, int rh, const std::vector<float>& frame,
            int fw, int fh, int cx, int cy, int range, int step, int* bestX, int* bestY) {
    float best = 1e9f;
    for (int dy = cy - range; dy <= cy + range; dy++) {
        for (int dx = cx - range; dx <= cx + range; dx++) {
            const float score = sad(ref, rw, rh, frame, fw, fh, dx, dy, step);
            if (score < best) {
                best = score;
                *bestX = dx;
                *bestY = dy;
            }
        }
    }
}

void boxBlur(const std::vector<float>& in, std::vector<float>& out, int w, int h, int r,
             std::vector<float>& prefix, std::vector<float>& line) {
    for (int y = 0; y < h; y++) {
        const float* s = &in[size_t(y) * w];
        prefix[0] = 0.f;
        for (int x = 0; x < w; x++) prefix[x + 1] = prefix[x] + s[x];
        for (int x = 0; x < w; x++) {
            const int lo = std::max(0, x - r);
            const int hi = std::min(w - 1, x + r);
            line[x] = (prefix[hi + 1] - prefix[lo]) / float(hi - lo + 1);
        }
        std::memcpy(&out[size_t(y) * w], line.data(), sizeof(float) * w);
    }
    for (int x = 0; x < w; x++) {
        prefix[0] = 0.f;
        for (int y = 0; y < h; y++) prefix[y + 1] = prefix[y] + out[size_t(y) * w + x];
        for (int y = 0; y < h; y++) {
            const int lo = std::max(0, y - r);
            const int hi = std::min(h - 1, y + r);
            line[y] = (prefix[hi + 1] - prefix[lo]) / float(hi - lo + 1);
        }
        for (int y = 0; y < h; y++) out[size_t(y) * w + x] = line[y];
    }
}

void guided(const std::vector<float>& src, std::vector<float>& dst, int w, int h, int r,
            float eps, std::vector<float>& work, std::vector<float>& scratch,
            std::vector<float>& prefix, std::vector<float>& line) {
    const size_t n = size_t(w) * h;
    std::vector<float> mean(n), meanSq(n), a(n), b(n);
    work.resize(n);
    for (size_t i = 0; i < n; i++) work[i] = src[i] * src[i];
    boxBlur(src, mean, w, h, r, prefix, line);
    boxBlur(work, meanSq, w, h, r, prefix, line);
    for (size_t i = 0; i < n; i++) {
        const float var = std::max(0.f, meanSq[i] - mean[i] * mean[i]);
        const float ai = var / (var + eps);
        a[i] = ai;
        b[i] = mean[i] - ai * mean[i];
    }
    scratch.resize(n);
    boxBlur(a, scratch, w, h, r, prefix, line);
    boxBlur(b, work, w, h, r, prefix, line);
    dst.resize(n);
    for (size_t i = 0; i < n; i++) dst[i] = scratch[i] * src[i] + work[i];
}

float sample(const std::vector<float>& plane, int w, int h, float x, float y) {
    const float fx = clampf(x, 0.f, float(w - 1));
    const float fy = clampf(y, 0.f, float(h - 1));
    const int x0 = int(fx), y0 = int(fy);
    const int x1 = std::min(x0 + 1, w - 1), y1 = std::min(y0 + 1, h - 1);
    const float tx = fx - x0, ty = fy - y0;
    const float top = plane[size_t(y0) * w + x0] * (1 - tx) + plane[size_t(y0) * w + x1] * tx;
    const float bottom = plane[size_t(y1) * w + x0] * (1 - tx) + plane[size_t(y1) * w + x1] * tx;
    return top * (1 - ty) + bottom * ty;
}

// The films' shoulder: below [knee] the curve is untouched, above it the slope falls off so a
// clipped highlight becomes a soft roll-off instead of a flat white patch.
float shoulder(float v, float knee, float softness) {
    if (v <= knee) return v;
    const float over = (v - knee) / (1.f - knee);
    return knee + (1.f - knee) * (over / (1.f + softness * over));
}

}  // namespace

namespace phoneepp {

bool align(const Image& reference, const Image& frame, int maxShift, int* dx, int* dy) {
    if (reference.width != frame.width || reference.height != frame.height ||
        reference.pixels == nullptr || frame.pixels == nullptr) {
        return false;
    }
    // Coarse to fine. A single coarse pass locks onto texture (patterns repeat every few pixels),
    // so every level refines around the previous one and the finest level decides the pixel.
    int cx = 0, cy = 0;
    const int scales[4] = {8, 4, 2, 1};
    int previousScale = 8;
    for (int level = 0; level < 4; level++) {
        const int scale = scales[level];
        std::vector<float> ref, other;
        int rw, rh, fw, fh;
        lumaPlane(reference, scale, ref, &rw, &rh);
        lumaPlane(frame, scale, other, &fw, &fh);
        int range, centerX, centerY, step;
        if (level == 0) {
            range = std::max(1, (maxShift + scale - 1) / scale);
            centerX = 0;
            centerY = 0;
            step = 1;
        } else {
            const int ratio = previousScale / scale;
            range = 2;
            centerX = cx * ratio;
            centerY = cy * ratio;
            step = scale == 1 ? 2 : 1;
        }
        search(ref, rw, rh, other, fw, fh, centerX, centerY, range, step, &cx, &cy);
        previousScale = scale;
    }
    *dx = cx;
    *dy = cy;
    return true;
}

bool merge(const Image* frames, int count, uint8_t* out, int outStride, const Params& params,
           Report* report) {
    if (frames == nullptr || count < 1 || count > 8 || out == nullptr) return false;
    const Image& ref = frames[0];
    if (ref.pixels == nullptr || ref.width <= 0 || ref.height <= 0) return false;
    for (int i = 1; i < count; i++) {
        if (frames[i].width != ref.width || frames[i].height != ref.height) return false;
    }

    const auto start = std::chrono::steady_clock::now();
    int dx[8] = {};
    int dy[8] = {};
    for (int i = 1; i < count; i++) {
        if (!align(ref, frames[i], params.maxShift, &dx[i], &dy[i])) return false;
    }

    const int w = ref.width, h = ref.height;
    const int bands = clampi(int(std::thread::hardware_concurrency()), 1, 8);
    std::vector<double> noiseSums(bands, 0.0);
    std::vector<long> noiseCounts(bands, 0);

    auto band = [&](int index) {
        const int first = index * h / bands;
        const int end = (index + 1) * h / bands;
        double noise = 0;
        long count = 0;
        for (int y = first; y < end; y++) {
            uint8_t* dst = out + size_t(y) * outStride;
            for (int x = 0; x < w; x++, dst += 4) {
                float b[8], g[8], r[8];
                int n = 0;
                for (int i = 0; i < count; i++) {
                    const int sx = x + dx[i];
                    const int sy = y + dy[i];
                    if (sx < 0 || sy < 0 || sx >= w || sy >= h) continue;
                    const uint8_t* p = frames[i].pixels + size_t(sy) * frames[i].stride +
                                       size_t(sx) * 4;
                    b[n] = p[0];
                    g[n] = p[1];
                    r[n] = p[2];
                    n++;
                }
                if (n == 0) {
                    const uint8_t* p = ref.pixels + size_t(y) * ref.stride + size_t(x) * 4;
                    dst[0] = p[0];
                    dst[1] = p[1];
                    dst[2] = p[2];
                    dst[3] = 255;
                    continue;
                }
                // Robust mean: drop the values further than 2.5 sigma from the plain mean, but
                // never below 1.5 levels, so a moving leaf cannot drag the pixel
                auto robust = [&](const float* v) {
                    if (n <= 2) {
                        float sum = 0;
                        for (int i = 0; i < n; i++) sum += v[i];
                        return sum / n;
                    }
                    float sum = 0;
                    for (int i = 0; i < n; i++) sum += v[i];
                    const float mean = sum / n;
                    float var = 0;
                    for (int i = 0; i < n; i++) var += (v[i] - mean) * (v[i] - mean);
                    const float sigma = std::max(1.5f, std::sqrt(var / n));
                    float kept = 0, keptSum = 0;
                    for (int i = 0; i < n; i++) {
                        if (std::fabs(v[i] - mean) <= 2.5f * sigma) {
                            keptSum += v[i];
                            kept++;
                        }
                    }
                    return kept > 0 ? keptSum / kept : mean;
                };
                const float bo = robust(b), go = robust(g), ro = robust(r);
                dst[0] = uint8_t(clampf(bo + 0.5f, 0.f, 255.f));
                dst[1] = uint8_t(clampf(go + 0.5f, 0.f, 255.f));
                dst[2] = uint8_t(clampf(ro + 0.5f, 0.f, 255.f));
                dst[3] = 255;

                // Texture left after the merge, a proxy for the noise the finish stage sees
                const uint8_t* rp = ref.pixels + size_t(y) * ref.stride + size_t(x) * 4;
                const float refL = kLumaR * rp[2] + kLumaG * rp[1] + kLumaB * rp[0];
                const float outL = kLumaR * ro + kLumaG * go + kLumaB * bo;
                noise += std::fabs(outL - refL);
                count++;
            }
        }
        noiseSums[index] = noise;
        noiseCounts[index] = count;
    };

    std::vector<std::thread> threads;
    for (int i = 1; i < bands; i++) threads.emplace_back(band, i);
    band(0);
    for (auto& thread : threads) thread.join();

    if (report) {
        report->frames = count;
        report->dx = dx[count - 1];
        report->dy = dy[count - 1];
        double noise = 0;
        long countPixels = 0;
        for (int i = 0; i < bands; i++) {
            noise += noiseSums[i];
            countPixels += noiseCounts[i];
        }
        report->noise = countPixels ? float(noise / countPixels) : 0.f;
        report->mergeMs = int(std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - start).count());
    }
    return true;
}

Report finish(uint8_t* pixels, int width, int height, int stride, const Params& params) {
    Report report{};
    const int strength = clampi(params.strength, 0, 100);
    if (pixels == nullptr || width < 16 || height < 16 || stride < width * 4) return report;
    if (strength == 0) return report;
    const auto start = std::chrono::steady_clock::now();
    const float s = strength / 100.f;
    const int redIndex = params.bgra ? 2 : 0;
    const int blueIndex = params.bgra ? 0 : 2;
    const int scale = 4;

    const int sw = (width + scale - 1) / scale;
    const int sh = (height + scale - 1) / scale;
    const size_t sn = size_t(sw) * sh;

    // Quarter-size luma and chroma, block averaged
    std::vector<float> luma(sn, 0.f), cb(sn, 0.f), cr(sn, 0.f);
    std::vector<int> counts(sn, 0);
    for (int y = 0; y < height; y++) {
        const uint8_t* row = pixels + size_t(y) * stride;
        for (int x = 0; x < width; x++) {
            const uint8_t* p = row + size_t(x) * 4;
            const float r = p[redIndex], g = p[1], b = p[blueIndex];
            const size_t i = size_t(y / scale) * sw + x / scale;
            luma[i] += kLumaR * r + kLumaG * g + kLumaB * b;
            cb[i] += -0.168736f * r - 0.331264f * g + 0.5f * b + 128.f;
            cr[i] += 0.5f * r - 0.418688f * g - 0.081312f * b + 128.f;
            counts[i]++;
        }
    }
    for (int i = 0; i < int(sn); i++) {
        const float c = counts[i] ? 1.f / counts[i] : 0.f;
        luma[i] *= c;
        cb[i] *= c;
        cr[i] *= c;
    }

    const int radius = clampi(std::min(sw, sh) / 32, 1, 6);
    std::vector<float> base, work, scratch;
    std::vector<float> prefix(std::max(sw, sh) + 1), line(std::max(sw, sh));
    guided(luma, base, sw, sh, radius, 24.f, work, scratch, prefix, line);
    std::vector<float> cbBase(sn), crBase(sn);
    boxBlur(cb, cbBase, sw, sh, radius, prefix, line);
    boxBlur(cr, crBase, sw, sh, radius, prefix, line);

    const float gamma = 1.f / (1.f + 0.22f * s);
    const float detailGain = 1.f + 0.50f * s;
    const int bands = clampi(int(std::thread::hardware_concurrency()), 1, 8);
    std::vector<int> skinCounts(bands, 0);
    const float sx = float(sw) / width, sy = float(sh) / height;

    auto band = [&](int index) {
        const int first = index * height / bands;
        const int end = (index + 1) * height / bands;
        for (int y = first; y < end; y++) {
            const float fy = (y + 0.5f) * sy - 0.5f;
            uint8_t* p = pixels + size_t(y) * stride;
            for (int x = 0; x < width; x++, p += 4) {
                const float r = p[redIndex], g = p[1], b = p[blueIndex];
                const float lumaPx = kLumaR * r + kLumaG * g + kLumaB * b;
                const float fx = (x + 0.5f) * sx - 0.5f;
                const float basePx = sample(base, sw, sh, fx, fy);
                const float cbPx = -0.168736f * r - 0.331264f * g + 0.5f * b + 128.f;
                const float crPx = 0.5f * r - 0.418688f * g - 0.081312f * b + 128.f;
                const bool skin = crPx > 135.f && crPx < 178.f && cbPx > 72.f && cbPx < 130.f &&
                                  lumaPx > 40.f;
                if (skin) skinCounts[index]++;

                float t = clampf(basePx, 0.f, 255.f) / 255.f;
                t = std::pow(t, gamma);
                t = shoulder(t, 0.78f, 0.45f * s);
                const float baseOut = basePx + (t * 255.f - basePx) * (skin ? 0.65f : 1.f);

                float detail = lumaPx - basePx;
                detail *= std::fabs(detail) / (std::fabs(detail) + 1.5f);
                detail *= detailGain * (skin ? 0.75f : 1.f);
                detail = clampf(detail, -60.f, 60.f);
                const float outL = clampf(baseOut + detail, 0.f, 255.f);

                float outCb = cbPx, outCr = crPx;
                if (!skin) {
                    const float dark = std::max(0.f, 1.f - lumaPx / 90.f);
                    const float blend = s * (0.25f + 0.35f * dark);
                    outCb = cbPx + (sample(cbBase, sw, sh, fx, fy) - cbPx) * blend;
                    outCr = crPx + (sample(crBase, sw, sh, fx, fy) - crPx) * blend;
                }

                p[blueIndex] = uint8_t(clampf(outL + 1.772f * (outCb - 128.f), 0.f, 255.f));
                p[1] = uint8_t(clampf(outL - 0.344136f * (outCb - 128.f) -
                                      0.714136f * (outCr - 128.f), 0.f, 255.f));
                p[redIndex] = uint8_t(clampf(outL + 1.402f * (outCr - 128.f), 0.f, 255.f));
            }
        }
    };

    std::vector<std::thread> threads;
    for (int i = 1; i < bands; i++) threads.emplace_back(band, i);
    band(0);
    for (auto& thread : threads) thread.join();

    int skin = 0;
    for (int count : skinCounts) skin += count;
    report.frames = 1;
    report.skinPermille = int(1000.0 * skin / (double(width) * height));
    report.finishMs = int(std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - start).count());
    return report;
}

}  // namespace phoneepp
