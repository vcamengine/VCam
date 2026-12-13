// PhoneE++ GPU viewfinder pass: the same lift, gamma and shoulder as phoneepp.cpp's finishing
// stage, per pixel, without the guided filter or the skin guard. Keep the two in step: the CPU
// path is the reference.
#include <metal_stdlib>

using namespace metal;

static inline float shoulder(float v, float knee, float softness) {
    if (v <= knee) return v;
    const float over = (v - knee) / (1.0f - knee);
    return knee + (1.0f - knee) * (over / (1.0f + softness * over));
}

kernel void phoneepp_preview_tone(texture2d<float, access::read> source [[texture(0)]],
                                  texture2d<float, access::write> destination [[texture(1)]],
                                  constant float& strength [[buffer(0)]],
                                  uint2 gid [[thread_position_in_grid]]) {
    if (gid.x >= source.get_width() || gid.y >= source.get_height()) return;
    const float4 pixel = source.read(gid);
    const float luma = clamp(dot(pixel.rgb, float3(0.299f, 0.587f, 0.114f)), 0.0f, 1.0f);
    float tone = pow(luma, 1.0f / (1.0f + 0.22f * strength));
    tone = shoulder(tone, 0.78f, 0.45f * strength);
    const float gain = luma > 1e-4f ? tone / luma : 0.0f;
    destination.write(float4(clamp(pixel.rgb * gain, 0.0f, 1.0f), pixel.a), gid);
}
