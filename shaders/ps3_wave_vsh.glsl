// The PlayStation 3 wave (3.3): see projects/menu/src/cards/Ps3Wave.hpp for its origin and MIT licence.
// The cloth: a bicubic B-spline over 19 x 19 control points (wave-reverse.js, evaluateSurface),
// 128 x 128 vertices, each worked out here from its place in the net. Then lines1.vpo (spline.js).
#version 460
layout (location = 0) in vec2 inCell; // column, row: 0 to 127
layout (std140, binding = 0) uniform Wave {
    vec4 ctrl[361]; // clip space, a row of 19 for each line
    vec4 look;      // MIPMAP BIAS, BRIGHTNESS, FRESNEL
};
layout (location = 0) out float vSize;
layout (location = 1) out vec4 vParams;

void weights(float t, out vec4 w, out vec4 d) {
    float u = 1.0 - t;
    w = vec4(u * u * u, 3.0 * t * t * t - 6.0 * t * t + 4.0, -3.0 * t * t * t + 3.0 * t * t + 3.0 * t + 1.0, t * t * t) / 6.0;
    d = vec4(-u * u, 3.0 * t * t - 4.0 * t, -3.0 * t * t + 2.0 * t + 1.0, t * t) * 0.5;
}
float edge(float i) { return min(1.0, 10.0 * min(i, 127.0 - i) / 127.0); }

void main() {
    ivec2 cell = ivec2(inCell + 0.5), span = cell >> 3;
    vec4 wx, dx, wy, dy;
    weights(float(cell.x & 7) * (16.0 / 127.0), wx, dx);
    weights(float(cell.y & 7) * (16.0 / 127.0), wy, dy);
    vec4 pos = vec4(0.0);
    vec3 across = vec3(0.0), along = vec3(0.0);
    for (int a = 0; a < 4; ++a) {
        int row = 19 * (span.y + a) + span.x;
        vec4 c0 = ctrl[row], c1 = ctrl[row + 1], c2 = ctrl[row + 2], c3 = ctrl[row + 3];
        vec4 line = c0 * wx.x + c1 * wx.y + c2 * wx.z + c3 * wx.w;
        pos += line * wy[a];
        across += line.xyz * dy[a];
        along += (c0.xyz * dx.x + c1.xyz * dx.y + c2.xyz * dx.z + c3.xyz * dx.w) * wy[a];
    }
    vec3 normal = cross(across, along);
    float invLen = inversesqrt(max(dot(pos.xyz, pos.xyz), 1e-10));
    vec3 e = pos.xyz * invLen, n = normal * inversesqrt(max(dot(normal, normal), 1e-10));
    float m = abs(dot(e, normal)) * invLen * look.x; // the cell's size on screen
    vSize = m;
    vParams = vec4(look.z * m, look.y * m, abs(dot(e, n)) * m, edge(inCell.x) * edge(inCell.y));
    gl_Position = vec4(pos.xy, (pos.z + pos.w) * 0.5, pos.w); // depth from 0 to 1 here
}
