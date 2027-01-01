// The numbers of each frame of the console turning on (ps3::arrive), for intro.py.  intro <set> <hour> <frames>
// The times are those of CardsStart.cpp, with the HOME beginning to come at 4 s.
#include "cards/Ps3Wave.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
int main(int, char** v) {
    const float hour = float(std::atof(v[1])); const ps3::Params base = ps3::paramsAt(hour); ps3::Wave w; float in = 0, rush = 1; bool bad = false;
    const auto put = [](const void* d, std::size_t n) { std::fwrite(d, 1, n, stdout); }; const auto b = ps3::backdropAt(base, hour, 11, 31, false);
    for (int f = 0; f < std::atoi(v[2]); ++f) {
        const float t = f / 30.f, dt = 1 / 30.f;
        for (int half = 0; half < 2; ++half) {
            if (t >= 0.45f) in = std::min(1.f, in + dt / 2 / 2.6f);
            if (t >= 4.f) rush = std::max(0.f, rush - dt / 2 / 3.2f);
            const float r = rush * rush * (3 - 2 * rush); const int n = r > 0 ? 3 : 1;
            for (int i = 0; i < n; ++i) w.update(base, n == 1 ? dt / 2 : dt / 2 * (1 + 4 * r) / 3, 16 / 9.f);
        }
        const float r = rush * rush * (3 - 2 * rush); ps3::Params p = base; p.brightness *= 1 + 0.35f * r;
        auto c = w.control(); ps3::arrive(c, in * (2 - in), r, t); for (const float x : c) bad |= !std::isfinite(x);
        if (in >= 1 && r <= 0) bad |= c != w.control();
        put(c.data(), sizeof(c)); const float look[4] = {p.mipmapBias, p.brightness, p.fresnel, 0}; put(look, 16); const auto fr = ps3::fresnelTable(); put(fr.data(), sizeof(fr));
        put(b.day, sizeof(b.day)); put(b.night, sizeof(b.night)); const float clock[8] = {b.dayTime, b.nightTime, b.monthTime, b.nightBrightness, b.nightDayBlend, 0, 1, b.dayTime}; put(clock, 32);
        float col[16]{}; for (int i = 0; i < 4; ++i) for (int k = 0; k < 3; ++k) col[4 * i + k] = p.colour[i][k]; put(col, 64);
        const float post[6] = {1280, 720, p.exposure, 1 / (p.whiteLevel * p.whiteLevel), p.glareThresh, p.dither}; put(post, 24); const unsigned n = 0; put(&n, 4); const float one = 1; put(&one, 4);
        const auto g = ps3::glareOf(p); put(g.gauss, sizeof(g.gauss)); put(g.levels, sizeof(g.levels));
    }
    return bad;
}
