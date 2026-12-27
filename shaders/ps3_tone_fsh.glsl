// The PlayStation 3 wave (3.3): see projects/menu/src/cards/Ps3Wave.hpp for its origin and MIT licence.
// LinesController (postprocess.js): the backdrop and the wave's light, exposed and tone-mapped. Alpha: the glare's mask.
#version 460
layout (location = 0) in vec2 vUv;
layout (location = 1) in float vUp;
layout (binding = 0) uniform sampler2D backTex;
layout (binding = 1) uniform sampler2D waveTex;
layout (std140, binding = 1) uniform Post {
    vec4 colour[4]; // BACKGROUND.mnu's: 1 and 2 the backdrop's, top and bottom; 3 and 4 the wave's, left and right
    vec2 size;      // of this target, in pixels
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
vec3 tone(vec3 x) { return x * (1.0 + x * whiteSqrRcp) / (1.0 + x); }
void main() {
    // The order is on purpose (3.4). uam issued the blue of the wave's colour in
    // the same cycle as the second texture read, and the console lost it: the
    // wave was seen in red and green alone. The min() is always 0 and makes the
    // second read wait for the first. tools/ps3wave_test/pairs.py checks it.
    vec3 back = texture(backTex, vUv).rgb;
    vec2 code = texture(waveTex, vUv + vec2(0.25, -0.25) / size + min(back.r, 0.0)).rg; // a quarter of a pixel up and right
    float light = code.r * 0.03125 + code.g * 0.5;
    vec3 wave = mix(light * colour[2].rgb, light * colour[3].rgb, vUv.x);
    back *= mix(colour[1].rgb, colour[0].rgb, vUp);
    vec3 texel = clamp((back + wave) * 8.0 - 0.5, 0.0, 127.0);
    vec3 y = tone(exposure * (16.0 / 127.0) * texel);
    float top = tone(vec3(exposure * (16.0 / 127.0) * max(texel.r, max(texel.g, texel.b)))).r;
    float mask = top > 0.0 ? (top - threshold) * top / (8.0 * min(top, 1.0)) : 0.0;
    outColor = vec4(y + noiseAt(vUv * size) * 0.125, mask);
}
