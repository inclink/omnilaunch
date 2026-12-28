// The PlayStation 3 wave (3.3): see projects/menu/src/cards/Ps3Wave.hpp for its origin and MIT licence.
// The coloured backdrop (backdrop.js): back_colours0 over the months' fits, and back_colours1, the music's.
#version 460
layout (location = 0) in vec2 vUv;
layout (location = 1) in float vUp;
layout (std140, binding = 1) uniform Back {
    vec4 day1[10]; vec4 day2[10]; vec4 night1[10]; vec4 night2[10];
    vec4 clock; // _DayTime, _NightTime, _MonthTime, _NightBrightness
    vec4 mode;  // _NightDayBlend, how much of the music's, how much of all of it, the music's clock
};
layout (location = 0) out vec4 outColor;

// The four months are read in one go.
#define MONTH(k) clamp(k[0].rgb + k[1].rgb * st.x + k[2].rgb * st.y + k[3].rgb * (st.x * st.y) + k[4].rgb * (st.x * st.x) + k[5].rgb * (st.y * st.y) \
    + k[6].rgb * (st.x * st.x * st.x) + k[7].rgb * (st.y * st.y * st.y) + k[8].rgb * (st.x * st.x * st.y) + k[9].rgb * (st.x * st.y * st.y), 0.0, 1.0)

vec2 smoothCoord(vec2 uv) { // a quintic step across each of their 64 x 32 texels
    vec2 size = vec2(64.0, 32.0), t = uv * size + 0.5, i = floor(t), f = t - i;
    return (i + f * f * f * (f * (f * 6.0 - 15.0) + 10.0) - 0.5) / size;
}
vec3 rgb2hsv(vec3 c) {
    float mx = max(c.r, max(c.g, c.b)), mn = min(c.r, min(c.g, c.b));
    if (mx == mn) return vec3(0.0, 0.0, mx);
    vec3 d = (mx - c) / (6.0 * (mx - mn)) + 0.5;
    float h = c.r == mx ? d.b - d.g : c.g == mx ? 1.0 / 3.0 + d.r - d.b : 2.0 / 3.0 + d.g - d.r;
    if (h < 0.0) h += 1.0;
    if (h > 1.0) h -= 1.0;
    return vec3(h, (mx - mn) / mx, mx);
}
vec3 hsv2rgb(vec3 hsv) {
    float v = hsv.z, s = hsv.y;
    if (s == 0.0) return vec3(v);
    float h6 = clamp(hsv.x - 0.0001, 0.0, 1.0) * 6.0, f = fract(h6);
    float p = v * (1.0 - s), q = v * (1.0 - s * f), t = v * (1.0 - s * (1.0 - f));
    if (h6 < 1.0) return vec3(v, t, p);
    if (h6 < 2.0) return vec3(q, v, p);
    if (h6 < 3.0) return vec3(p, v, t);
    if (h6 < 4.0) return vec3(p, q, v);
    if (h6 < 5.0) return vec3(t, p, v);
    return vec3(v, p, q);
}
float rise(float k) { float e = exp(2.0 * clamp(k, -10.0, 10.0)); return 0.5 + 0.5 * (e - 1.0) / (e + 1.0); }
float lit(float c, float a, float b) { return rise(a * (c - 600.0)) * rise(b * (1800.0 - c)); }
// The console's exp() goes wrong where the result is almost nothing (between 2^-126
// and 2^-149): the glow blew up and the backdrop went white and pink for some
// minutes of the day, when the clock was at that distance of its middle.
float fall(float x) { return exp(clamp(x, -40.0, 0.0)); }
// A clock's two glows: a broad one low in the middle, and a small one that goes round as the clock does.
float glow(float c, vec2 uv) {
    float a = (c - 600.0) * 3.14159265 / 1200.0, dx = uv.x - 0.5 - 0.4 * cos(a);
    float broad = 4.0 * (uv.y - 0.05) * (uv.y - 0.05) + dx * dx / (1.0 + fall(-0.008 * (c - 1200.0) * (c - 1200.0)));
    float ex = uv.x - 0.5 + 0.8 * cos(a), ey = uv.y - 0.99 * sin(a);
    return clamp(0.2 * fall(-4.0 * broad) + 0.19 * fall(-8.0 * (1.25 * ey * ey + ex * ex)), 0.0, 0.39);
}

vec3 months(vec2 uv) {
    vec2 st = smoothCoord(uv);
    float dayTime = clock.x, nightTime = clock.y, m = clock.z;
    float dayGlow = glow(dayTime, uv), mid = exp(-0.01 * (m - 15.0) * (m - 15.0));
    float value = lit(dayTime, 0.005, 0.01) * exp(-6.4 * uv.y * (1.0 - lit(dayTime, 0.005, 0.005))) * (dayGlow + 0.6);
    float saturation = (2.0 - exp(-6.4 * uv.y * (1.0 - lit(dayTime, 0.01, 0.01))) - 0.25 * mid) * (0.9 - dayGlow);
    vec3 hsv1 = rgb2hsv(MONTH(day1)), hsv2 = rgb2hsv(MONTH(day2));
    vec3 a = clamp(hsv2rgb(vec3(hsv1.x, hsv1.y * saturation, hsv1.z * value)), 0.0, 1.0);
    vec3 b = clamp(hsv2rgb(vec3(hsv2.x, hsv2.y * saturation, hsv2.z * value)), 0.0, 1.0);
    // Next month comes in from the bottom of the screen up.
    float next = 1.0 - rise(clamp((uv.y + 1.0 - 0.1 * m) * (0.1 + (0.4 / 9.0) * (m - 15.0) * (m - 15.0)), -10.0, 10.0));
    float level = lit(nightTime, 0.005, 0.01) * exp(-6.4 * uv.y * (1.0 - lit(nightTime, 0.005, 0.005))) * (glow(nightTime, uv) + 0.6);
    level = clamp(max(level, clock.w), 0.0, 1.0);
    vec3 night = level * mix(MONTH(night1), MONTH(night2), next);
    return mix(night, mix(a, b, next), mode.x);
}
vec3 music(vec2 uv) {
    float u = uv.x, v = uv.y;
    float far = exp(-0.5 * ((u - 1.5) * (u - 1.5) + (v - 1.5) * (v - 1.5)));
    float low = (u - 0.4) * (u - 0.4) / 6.0 + (v - 0.1) * (v - 0.1), pulse = 1.0 + 0.5 * cos(mode.w);
    vec3 c = vec3(0.4 * exp(-0.4 * (1.0 - v)) + 0.6 * exp(-16.0 * pulse * low) + 0.375 * far,
                  0.3 * exp(-0.2 * (1.0 - v)) + 0.25 * exp(-12.0 * low) + 0.3 * far,
                  0.5 * exp(-0.1 * (1.0 - v)) + 0.45 * exp(-8.0 * low) + 0.6 * far);
    float e = exp(2.0 * clamp(2.5 * (v - 0.2 * u - 0.4), -10.0, 10.0));
    return c * 0.4 * (1.0 + (e - 1.0) / (e + 1.0));
}
void main() {
    vec2 uv = vec2(vUv.x, vUp);
    vec3 c = mode.y < 1.0 ? months(uv) : vec3(0.0);
    if (mode.y > 0.0) c = mix(c, music(uv), mode.y);
    outColor = vec4(c, mode.z);
}
