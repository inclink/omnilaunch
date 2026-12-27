// The PlayStation 3's flakes (3.4): see projects/menu/src/cards/Ps3Wave.hpp for their origin and MIT licence.
// One square for each, already worked out (Ps3Flakes.cpp): its middle and its two sides, seen from the eye.
#version 460
layout (location = 0) in vec4 inAt;     // and how blurred; under 0, a glare
layout (location = 1) in vec4 inAcross; // and how soft
layout (location = 2) in vec3 inUp;
layout (location = 3) in vec3 inColour;
layout (location = 4) in vec2 inCorner; // -1 or 1, the same four for all
layout (location = 0) out vec2 vUv;
layout (location = 1) out vec2 vBlur;
layout (location = 2) out vec3 vColour;
void main() {
    vec3 at = inAt.xyz + (inAcross.xyz * inCorner.x + inUp * inCorner.y) * 0.5;
    vUv = inCorner;
    vBlur = vec2(inAt.w, inAcross.w);
    vColour = inColour;
    const float f = 2.005688; // 1 / tan(0.925025 / 2)
    gl_Position = vec4(at.x * f * 0.5625, at.y * f, -0.5 * at.z, -at.z);
}
