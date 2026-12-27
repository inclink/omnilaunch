// The PlayStation 3 wave (3.3): see projects/menu/src/cards/Ps3Wave.hpp for its origin and MIT licence.
// GlareSourcePre and Copy (postprocess.js): the screen times its mask, times 8; or a texture as it is.
#version 460
layout (location = 0) in vec2 vUv;
layout (binding = 0) uniform sampler2D tex;
layout (std140, binding = 1) uniform Copy { vec4 masked; }; // x: 1 with the mask
layout (location = 0) out vec4 outColor;
void main() {
    vec4 s = texture(tex, vUv);
    outColor = vec4(masked.x > 0.5 ? s.rgb * s.a * 8.0 : s.rgb, 0.0);
}
