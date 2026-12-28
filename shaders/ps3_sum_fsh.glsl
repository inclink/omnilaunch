// The PlayStation 3 wave (3.3): see projects/menu/src/cards/Ps3Wave.hpp for its origin and MIT licence.
// AccGlare (postprocess.js): the six blurred levels, each times its weight (and times 8: see ps3_copy_fsh.glsl).
#version 460
layout (location = 0) in vec2 vUv;
layout (binding = 0) uniform sampler2D level0;
layout (binding = 1) uniform sampler2D level1;
layout (binding = 2) uniform sampler2D level2;
layout (binding = 3) uniform sampler2D level3;
layout (binding = 4) uniform sampler2D level4;
layout (binding = 5) uniform sampler2D level5;
layout (std140, binding = 1) uniform Sum { vec4 a; vec4 b; };
layout (location = 0) out vec4 outColor;
void main() {
    outColor = vec4(texture(level0, vUv).rgb * a.x + texture(level1, vUv).rgb * a.y + texture(level2, vUv).rgb * a.z +
                    texture(level3, vUv).rgb * a.w + texture(level4, vUv).rgb * b.x + texture(level5, vUv).rgb * b.y, 0.0);
}
