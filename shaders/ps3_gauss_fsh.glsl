// The PlayStation 3 wave (3.3): see projects/menu/src/cards/Ps3Wave.hpp for its origin and MIT licence.
// Gaussian (postprocess.js): along one axis, each channel with its own weights.
#version 460
layout (location = 0) in vec2 vUv;
layout (binding = 0) uniform sampler2D tex;
layout (std140, binding = 1) uniform Blur { vec4 weight[8]; vec4 stepBy; };
layout (location = 0) out vec4 outColor;
void main() {
    vec3 sum = texture(tex, vUv).rgb * weight[0].rgb;
    for (int k = 1; k < 8; ++k) {
        vec2 d = stepBy.xy * float(k);
        sum += (texture(tex, vUv + d).rgb + texture(tex, vUv - d).rgb) * weight[k].rgb;
    }
    outColor = vec4(sum, 0.0);
}
