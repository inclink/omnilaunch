// The numbers that Ps3Background.cpp hands the shaders, for ours.py: set, hour, month, day, frames.
#include "cards/Ps3Wave.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
int main(int, char** v) {
    const std::string s = v[1]; using S = ps3::Set;
    const S set = s == "yoake" ? S::Dawn : s == "day" ? S::Day : s == "higure" ? S::Dusk : s == "night" ? S::Night : s == "music" ? S::Music : S::Base;
    const ps3::Params p = ps3::paramsOf(set); ps3::Wave w;
    for (int i = 0; i < std::atoi(v[5]); ++i) w.update(p, 1 / 60.f, 16 / 9.f);
    w.update(p, 0.f, 16 / 9.f);
    const auto put = [](const void* d, std::size_t n) { std::fwrite(d, 1, n, stdout); };
    put(w.control().data(), sizeof(w.control())); const float look[4] = {p.mipmapBias, p.brightness, p.fresnel, 0}; put(look, 16);
    const auto f = ps3::fresnelTable(); put(f.data(), sizeof(f));
    const auto b = ps3::backdropAt(p, float(std::atof(v[2])), std::atoi(v[3]), std::atoi(v[4]), set == S::Music); put(b.day, sizeof(b.day)); put(b.night, sizeof(b.night));
    const float clock[8] = {b.dayTime, b.nightTime, b.monthTime, b.nightBrightness, b.nightDayBlend, set == S::Music ? 1.f : 0.f, 1.f, b.dayTime}; put(clock, 32);
    float c[16]{}; for (int i = 0; i < 4; ++i) for (int k = 0; k < 3; ++k) c[4 * i + k] = p.colour[i][k]; put(c, 64);
    const float post[6] = {1280, 720, p.exposure, 1 / (p.whiteLevel * p.whiteLevel), p.glareThresh, p.dither}; put(post, 24); const unsigned n = 0; put(&n, 4); const float one = 1; put(&one, 4);
    const auto g = ps3::glareOf(p); put(g.gauss, sizeof(g.gauss)); put(g.levels, sizeof(g.levels));
}
