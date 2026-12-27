// The PlayStation 3's flakes (3.4): see projects/menu/src/cards/Ps3Wave.hpp for their origin and MIT licence.
// particles_quads: a disc that widens and softens with the blur. particles_second: a glare that falls off from its middle.
#version 460
layout (location = 0) in vec2 vUv;
layout (location = 1) in vec2 vBlur;
layout (location = 2) in vec3 vColour;
layout (std140, binding = 1) uniform Flake { vec4 opacity; };
layout (location = 0) out vec4 outColor;
void main() {
    float rho = length(vUv), blur = clamp(vBlur.x, 0.0, 1.0);
    float e = clamp((rho - (0.45 - 0.6345 * blur)) / (0.1 + 1.269 * blur), 0.0, 1.0);
    float disc = 1.0 - e * e * (3.0 - 2.0 * e);
    float body = disc + blur * (1.0 - disc - exp(-disc * vBlur.y));
    float glare = exp(-4.44 * min(rho, 1.0));
    outColor = vec4(vColour * ((vBlur.x < 0.0 ? glare : body) * opacity.x), 0.0);
}
