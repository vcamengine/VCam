// JNI entry point of com.vcam.photon.SamEngine2. The photo's pixels are a direct ByteBuffer of
// the rendered frame (RGBA_8888, no row padding); they are finished in place.
#include <jni.h>

#include <android/log.h>

#include <cstdio>
#include <cstdint>

#include "samengine2.h"

#define LOG_TAG "SamEngine2"
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

extern "C" {

JNIEXPORT jstring JNICALL
Java_com_vcam_photon_SamEngine2_nativeProcess(
        JNIEnv* env, jclass, jobject pixels, jint width, jint height, jint strengthPercent) {
    if (pixels == nullptr || width <= 0 || height <= 0) return nullptr;
    auto* data = static_cast<uint8_t*>(env->GetDirectBufferAddress(pixels));
    const jlong capacity = env->GetDirectBufferCapacity(pixels);
    if (data == nullptr || capacity < jlong(width) * height * 4) {
        LOGE("unreadable pixels: %lld bytes for %dx%d", static_cast<long long>(capacity),
             width, height);
        return nullptr;
    }
    try {
        const samengine2::Report report = samengine2::process(data, width, height, strengthPercent);
        char text[96];
        std::snprintf(text, sizeof(text), "v1 strength %d, skin %d/1000, %d ms",
                      report.strength, report.skinPermille, report.ms);
        return env->NewStringUTF(text);
    } catch (...) {
        LOGE("no memory for a %dx%d photo", width, height);
        return nullptr;
    }
}

}  // extern "C"
