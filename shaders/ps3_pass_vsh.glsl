// The PlayStation 3 wave (3.3): see projects/menu/src/cards/Ps3Wave.hpp for its origin and MIT licence.
// A pass over the whole target. vUv: as the textures are read, row 0 on top; vUp: 0 at the bottom of the screen.
#version 460
layout (location = 0) in vec2 inPos;
layout (location = 0) out vec2 vUv;
layout (location = 1) out float vUp;
void main() {
    vUp = inPos.y * 0.5 + 0.5;
    vUv = vec2(inPos.x * 0.5 + 0.5, 1.0 - vUp);
    gl_Position = vec4(inPos, 0.0, 1.0);
}
