// The PlayStation 3 wave (3.3): see projects/menu/src/cards/Ps3Wave.hpp for its origin and MIT licence.
// ToneApplyDisplay (postprocess.js): the screen and its glare, into the menu, as much of it as is asked for.
#version 460
layout (location = 0) in vec2 vUv;
layout (binding = 0) uniform sampler2D screenTex;
layout (binding = 1) uniform sampler2D glareTex;
layout (std140, binding = 1) uniform Post {
    vec4 colour[4];
    vec2 size;
    float exposure, whiteSqrRcp, threshold, dither;
    uint noiseCount;
    float opacity;
};
layout (location = 0) out vec4 outColor;
// preexpose_Noise: 32 x 32 texels of white noise, another fill in every frame (postprocess.js, fillNoise).
float noiseAt(vec2 px) {
    uvec2 c = uvec2(px) & 31u;
    uint n = noiseCount + 32u * c.y + c.x + 1u, x = (n << 13) ^ n;
    uint h = (x * (x * x * 15731u + 789221u) + 1376312589u) & 0x7fffffffu;
    float u = (float(h) * -9.313225746154785e-10 + 1.0) * 0.5 + 0.5;
    return trunc(clamp(u * dither * 8.0, -1.0, 1.0) * 255.0) / 255.0;
}
void main() {
    vec3 screen = texture(screenTex, vUv).rgb, glare = texture(glareTex, vUv).rgb;
    outColor = vec4(screen + clamp(glare - noiseAt(vUv * size) * 0.125, 0.0, 1.0), opacity);
}
