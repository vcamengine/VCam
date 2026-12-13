// JNI entry points of com.vcam.phoneepp.PhoneEpp. The camera module (or any other caller) hands
// over direct ByteBuffers that already point at locked memory: no pixel is copied here.
#include <jni.h>

#include <android/log.h>

#include <cstdint>
#include <vector>

#include "phoneepp.h"

#define LOG_TAG "PhoneEpp"
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

namespace {

constexpr int kReportSize = 7;

bool imageOf(JNIEnv* env, jobject buffer, int width, int height, int stride,
             phoneepp::Image* out) {
    if (buffer == nullptr) return false;
    auto* data = static_cast<const uint8_t*>(env->GetDirectBufferAddress(buffer));
    const jlong capacity = env->GetDirectBufferCapacity(buffer);
    if (data == nullptr || capacity < 0) return false;
    if (stride < width * 4) return false;
    if (capacity < jlong(stride) * (height - 1) + jlong(width) * 4) return false;
    out->pixels = data;
    out->width = width;
    out->height = height;
    out->stride = stride;
    return true;
}

// frames, dx, dy, noise in tenths, skin in per mille, merge ms, finish ms
void setReport(JNIEnv* env, jintArray report, const phoneepp::Report& r) {
    if (report == nullptr || env->GetArrayLength(report) < kReportSize) return;
    const jint values[kReportSize] = {r.frames, r.dx, r.dy, jint(r.noise * 10.f + 0.5f),
                                      r.skinPermille, r.mergeMs, r.finishMs};
    env->SetIntArrayRegion(report, 0, kReportSize, values);
}

}  // namespace

extern "C" {

JNIEXPORT jboolean JNICALL
Java_com_vcam_phoneepp_PhoneEpp_nativeAlign(
        JNIEnv* env, jclass, jobject ref, jint refStride, jobject frame, jint frameStride,
        jint width, jint height, jint maxShift, jintArray outShift) {
    phoneepp::Image a{}, b{};
    if (!imageOf(env, ref, width, height, refStride, &a) ||
        !imageOf(env, frame, width, height, frameStride, &b)) {
        return JNI_FALSE;
    }
    int dx = 0, dy = 0;
    if (!phoneepp::align(a, b, maxShift, &dx, &dy)) return JNI_FALSE;
    if (outShift != nullptr && env->GetArrayLength(outShift) >= 2) {
        const jint values[2] = {dx, dy};
        env->SetIntArrayRegion(outShift, 0, 2, values);
    }
    return JNI_TRUE;
}

JNIEXPORT jboolean JNICALL
Java_com_vcam_phoneepp_PhoneEpp_nativeMerge(
        JNIEnv* env, jclass, jobjectArray frames, jintArray strides, jint width, jint height,
        jobject out, jint outStride, jint strength, jint maxShift, jintArray report) {
    if (frames == nullptr || strides == nullptr || out == nullptr) return JNI_FALSE;
    const jsize count = env->GetArrayLength(frames);
    if (count < 1 || count > 8 || env->GetArrayLength(strides) < count) return JNI_FALSE;
    jint strideValues[8] = {};
    env->GetIntArrayRegion(strides, 0, count, strideValues);

    std::vector<phoneepp::Image> images;
    images.resize(static_cast<size_t>(count));
    for (jsize i = 0; i < count; i++) {
        auto* buffer = env->GetObjectArrayElement(frames, i);
        const bool ok = imageOf(env, buffer, width, height, strideValues[i], &images[size_t(i)]);
        env->DeleteLocalRef(buffer);
        if (!ok) return JNI_FALSE;
    }
    auto* data = static_cast<uint8_t*>(env->GetDirectBufferAddress(out));
    if (data == nullptr) return JNI_FALSE;

    phoneepp::Params params{};
    params.strength = strength;
    params.maxShift = maxShift;
    phoneepp::Report r{};
    if (!phoneepp::merge(images.data(), count, data, outStride, params, &r)) return JNI_FALSE;
    setReport(env, report, r);
    return JNI_TRUE;
}

JNIEXPORT jboolean JNICALL
Java_com_vcam_phoneepp_PhoneEpp_nativeFinish(
        JNIEnv* env, jclass, jobject pixels, jint width, jint height, jint stride,
        jint strength, jboolean bgra, jintArray report) {
    phoneepp::Image image{};
    if (!imageOf(env, pixels, width, height, stride, &image)) return JNI_FALSE;
    phoneepp::Params params{};
    params.strength = strength;
    params.bgra = bgra == JNI_TRUE;
    const phoneepp::Report r =
            phoneepp::finish(const_cast<uint8_t*>(image.pixels), width, height, stride, params);
    setReport(env, report, r);
    return JNI_TRUE;
}

}  // extern "C"
