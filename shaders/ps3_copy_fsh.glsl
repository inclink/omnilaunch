// The PlayStation 3 wave (3.3): see projects/menu/src/cards/Ps3Wave.hpp for its origin and MIT licence.
// GlareSourcePre and Copy (postprocess.js): the screen times its mask; or a texture as it is. The original
// also multiplies by 8 here: Ps3Background.cpp does it at the end, so that every step stays from 0 to 1.
#version 460
layout (location = 0) in vec2 vUv;
layout (binding = 0) uniform sampler2D tex;
layout (std140, binding = 1) uniform Copy { vec4 masked; }; // x: 1 with the mask
layout (location = 0) out vec4 outColor;
void main() {
    vec4 s = texture(tex, vUv);
    outColor = vec4(masked.x > 0.5 ? s.rgb * s.a : s.rgb, 0.0);
}
