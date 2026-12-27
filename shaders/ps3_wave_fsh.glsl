// The PlayStation 3 wave (3.3): see projects/menu/src/cards/Ps3Wave.hpp for its origin and MIT licence.
// The cloth's light (lines1.fpo, spline.js), written as _Encode holds it: a fine part in red and a
// coarse one in green, which add up over the layers of the cloth without losing the faint ones.
#version 460
layout (location = 0) in float vSize;
layout (location = 1) in vec4 vParams;
layout (std140, binding = 1) uniform Rim { vec4 fresnel[32]; }; // _FresLUT, its first 128 of 512 texels
layout (location = 0) out vec4 outColor;

// _Stripes at THINNESS 1: only its first column, 127, 5, 0 and 0 of 255, is read.
float stripes(float m) {
    float t = clamp(m * 4.0 - 0.5, 0.0, 3.0);
    return t < 1.0 ? mix(127.0, 5.0, t) / 255.0 : t < 2.0 ? mix(5.0, 0.0, t - 1.0) / 255.0 : 0.0;
}
float rim(float x) {
    float t = clamp(x, 0.0, 1.0) * 512.0 - 0.5;
    if (t >= 126.0) return 0.0;
    t = max(t, 0.0);
    int i = int(t);
    float a = fresnel[i >> 2][i & 3], b = fresnel[(i + 1) >> 2][(i + 1) & 3];
    return mix(a, b, t - float(i));
}
void main() {
    float light = (rim(vParams.z) * vParams.x + vParams.y * stripes(vSize)) * vParams.w;
    float n = clamp(floor(light * 4096.0), 0.0, 4095.0);
    float v = 128.0 * n / 4095.0, whole = floor(v);
    outColor = vec4(floor((v - whole) * 0.25 * 255.0) / 255.0, floor(min(whole * 0.015625, 1.0) * 255.0) / 255.0, 0.0, 0.0);
}
