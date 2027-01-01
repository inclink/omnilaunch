#pragma once
// The PlayStation 3's wave (3.3): how its cloth moves, the console's own sets of
// parameters and what its backdrop reads from the clock. No drawing here (that
// is Ps3Background.cpp and shaders/ps3_*.glsl) and nothing of the Switch: the
// PC's test runs this very file next to the original.
//
// Ported from ps3xmbwave/ of https://github.com/bungholesurfers/Nagare
// (wave-reverse.js, spline-settings.js, scene-themes.js, backdrop.js,
// background-months.js, postprocess.js, particles-reverse.js, particles.js), the work of
// https://github.com/faquino/PlayStation-3-XMB and
// https://github.com/linkev/PlayStation-3-XMB. No file of the console's is here.
//
//   MIT License
//   Copyright (c) 2025 Mart
//   Copyright (c) 2026 Fran
//   Permission is hereby granted, free of charge, to any person obtaining a copy
//   of this software and associated documentation files (the "Software"), to deal
//   in the Software without restriction, including without limitation the rights
//   to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
//   copies of the Software, and to permit persons to whom the Software is
//   furnished to do so, subject to the following conditions:
//   The above copyright notice and this permission notice shall be included in all
//   copies or substantial portions of the Software.
//   THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
//   IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
//   FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
//   AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
//   LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
//   OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
//   SOFTWARE.

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace ps3 {

/// LINE1.mnu, HDR.mnu and BACKGROUND.mnu under their own names; the values here are the base set's.
struct Params {
    float damping = 0.0001f, length = 0.306001f, tension = 0.25f, timestep = 4.f, perturbation = 0.0998587f;
    float endY = 0.4f, endZ = 0.2f;
    float pos[3] = {-7.67933f, -1.08844f, -6.40287f}, ang[3] = {-0.994157f, 0.0867576f, 0.065364f}, angRot = 18.1208f;
    float ffdScale1[3] = {5.67726f, 1.00077f, 1.f}, ffdScale2[3] = {2.82755f, 1.27579f, 2.88782f};
    float ffdOffset[3] = {0.f, -0.469999f, 0.f}, ffdParam1 = -1.33509f;
    float brightness = 0.701917f, mipmapBias = 1.86707f, fresnel = 0.638971f; // (SPACING and FALLOFF do nothing at THINNESS 1, which every set has)
    float exposure = 1.05f, whiteLevel = 0.899181f, glareLevel = 1.10245f, glareThresh = 0.738857f;
    float gaussianRad[3] = {1.23888f, 1.43176f, 1.55787f}, glareSumPow = 0.557478f, dither = 0.00392157f;
    float colour[4][3] = {{1.f, 1.f, 1.f}, {1.f, 1.f, 1.f}, {0.847347f, 0.846155f, 0.846448f}, {0.92487f, 0.922603f, 0.922933f}};
    float nightBlend = 1.f, night2dayBegin = 4.f, night2dayEnd = 6.f, day2nightBegin = 18.f, day2nightEnd = 20.f;
    float dayspread = 1.f, nightWhitBias = 0.5f;
    float flakeSize = 0.0536233f, flakeFar = 12.8327f, flakeFarDist = 3.54129f, flakeGlare = 0.159705f; // PARTICLES.mnu's that change with the set
};
static_assert(sizeof(Params) % sizeof(float) == 0);

/// The console's sets that a person sees for long: the four of its day, the music's and the base one.
enum class Set { Base, Dawn, Day, Dusk, Night, Music };
Params paramsOf(Set set);
/// The day's own cycle: which two sets are on at an hour (0 to 24), blended as the console does.
Params paramsAt(float hour);
/// Every value a share `k` of the way from one to the other.
Params blend(const Params& from, const Params& to, float k);

/// The 19 lines of 19 points, held by springs, that make the cloth.
class Wave {
public:
    static constexpr int kSide = 19, kPoints = kSide * kSide;
    static constexpr int kMesh = 128;                // vertices to each side of the surface over them
    Wave() { reset(); }
    void reset();
    /// `dt` seconds on. The control points come out in clip space, as x, y, z, w.
    void update(const Params& p, float dt, float aspect);
    const std::array<float, kPoints * 4>& control() const { return m_control; }
    /// As it is now, to go on from here in another run of the menu (4.2).
    void keep(std::vector<unsigned char>& out) const;
    /// False, and nothing changes: those bytes are not a wave.
    bool take(const unsigned char*& at, const unsigned char* end);

private:
    void step(const Params& p);
    void setClock(double value);
    double crossFrame(double now, double dt);
    std::array<float, kPoints * 4> m_p{}, m_prev{}, m_v{}, m_control{};
    double m_clock = 0, m_smoothed = 0, m_acc = 0, m_latticeTime = 0, m_latticeFrom = 0, m_latticeShare = 0;
    unsigned m_noise = 0;
};

/// The console turning on (5.7, Prisma's own): the cloth comes in from below, from the left to the
/// right, and a swell crosses it. `in` 0 to 1: how much of it came. `rush` 0 to 1: how agitated it
/// is. At 1 and 0 the control points stay as they are. `t`: seconds, for the swell.
void arrive(std::array<float, Wave::kPoints * 4>& control, float in, float rush, float t);

/// The flakes that the cloth lets go (3.4): particles-reverse.js and particles.js,
/// at rest: no pad, no icons that blow them. Each one is worked out here whole,
/// so that the GPU only has to paint a spot.
class Flakes {
public:
    static constexpr int kMost = 2049;
    struct Spot { float at[3], blur, across[3], fuzz, up[3], colour[3]; }; // from the eye; blur under 0: a glint's glare
    static_assert(sizeof(Spot) == 56);
    Flakes();
    /// `dt` seconds on; the wave's control points of this frame and of the one before.
    void update(const Params& p, const float* now, const float* before, float dt, float aspect);
    /// What is seen of them, for a screen of `aspect`. Good until the next one.
    const std::vector<Spot>& spots(const Params& p, float aspect);
    int alive() const { return kMost - int(m_free.size()); }
    void keep(std::vector<unsigned char>& out) const;
    bool take(const unsigned char*& at, const unsigned char* end);

private:
    void step(const Params& p, const float* now, const float* before, float dt, float aspect);
    void born(int cell, const float* now, const float* before, float dt, float aspect);
    double draw();
    double share() { return (draw() + 1) * 0.5; }
    struct One { float p[3], life, v[3], aging, q[4]; };
    std::vector<One> m_all;
    std::vector<std::uint16_t> m_free;
    std::vector<int> m_picked, m_due;
    std::vector<Spot> m_spots;
    int m_sweep = 0, m_column = 0, m_line = 0, m_warm = 300;
    unsigned m_frame = 0;
    std::uint32_t m_seed = 1;
    float m_carry = 0.f;
};

/// What the backdrop's program reads (backdrop.js `uniforms`), at an hour of a day of a month (0 to 11, 1 to 31).
struct Backdrop {
    float dayTime = 0.f, nightTime = 0.f, monthTime = 0.f, nightBrightness = 0.f, nightDayBlend = 0.f;
    float day[2][10][4]{}, night[2][10][4]{}; // this month's and the next one's fits, as the shader takes them
};
Backdrop backdropAt(const Params& p, float hour, int month, int day, bool music);

/// The glare's blur (each channel's weights, k = 0 to 7) and its six levels' (postprocess.js `uniforms`).
struct Glare { float gauss[8][4]{}, levels[6]{}; };
Glare glareOf(const Params& p);

/// The rim light's table (spline.js `fresnelTexels`), its first 128 of 512 texels: the rest are 0.
std::array<float, 128> fresnelTable();

} // namespace ps3
