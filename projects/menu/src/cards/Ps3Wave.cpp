// The PlayStation 3's wave: see Ps3Wave.hpp for where it comes from and its licence.
// The names and the order follow wave-reverse.js, so that both can be read side by side.
#include "cards/Ps3Wave.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <type_traits>

namespace ps3 {
namespace {
#include "cards/Ps3WaveData.inc"

constexpr int N = Wave::kSide, COUNT = Wave::kPoints;
constexpr double kPi = 3.14159265358979323846;
constexpr int kMaxSteps = 4;
constexpr double kClockRate = 0.0001, kClockWrap = 10, kSmoothing = 0.1, kPull = 0.02;
constexpr double kEndYFreq = 11, kEndZFreq = 15, kFarLength = 2, kFarTension = 10;
constexpr double kShapeRest = 1.3, kShapeReach = 5, kShapeBelow = 0.3;
constexpr int NX = 8, NY = 4, NZ = 4, LX = 11, LYZ = 7;
constexpr double kLatticeTime = 10, kCrossStep = 0.005, kCellLimit = 0.999;
constexpr double kEyeZ = 2, kFovy = 0.925025, kNear = 0.1, kFar = 1000;

double smooth(double t) { t = std::clamp(t, 0.0, 1.0); return t * t * (3 - 2 * t); }

// The integer hash of a counter, in (-1, 1].
double noise(std::uint32_t n) {
    const std::uint32_t x = (n << 13) ^ n;
    const std::uint32_t y = (x * (x * x * 15731u + 789221u) + 1376312589u) & 0x7fffffffu;
    return 1 - static_cast<double>(static_cast<float>(y)) / 1073741824.0;
}

// Each spring pulls i towards j by its stretch, and j back.
inline void spring(const float* p, float* v, int i, int j, double rest, double k) {
    const double dx = double(p[j]) - p[i], dy = double(p[j + 1]) - p[i + 1], dz = double(p[j + 2]) - p[i + 2];
    const double len = std::sqrt(dx * dx + dy * dy + dz * dz);
    if (len == 0) return;
    const double f = (len - rest) * k / len;
    v[i] = float(v[i] + dx * f); v[i + 1] = float(v[i + 1] + dy * f); v[i + 2] = float(v[i + 2] + dz * f);
    v[j] = float(v[j] - dx * f); v[j + 1] = float(v[j + 1] - dy * f); v[j + 2] = float(v[j + 2] - dz * f);
}

double shape(double x, double p1) {
    if (x < p1) return kShapeBelow;
    return kShapeRest - std::cos((x - p1) * kPi / 2) * (1 - smooth((x - p1) / kShapeReach));
}

using Lattice = std::array<double, LX * LYZ * LYZ * 3>;

// ffd_shader1's displacement at each base point, scaled and offset, each axis's ends repeated.
// Along Y every point is the same, so only X and Z are worked out.
void buildLattice(double T, const Params& s, Lattice& out) {
    double ctrl[NZ][NX][2];
    const double wobble = 0.24 * (std::sin(2 * T) + 3) * std::exp(-0.0001 * T), bumpAt = 0.833333 * (std::sin(0.1 * T) + 0.2);
    for (int k = 0; k < NZ; ++k)
        for (int i = 0; i < NX; ++i) {
            const double X = double(i) / NX, Z = double(k) / NZ;
            const double x = 1.3 * X * X + 0.2 * X - 0.15;
            const double y = wobble * (std::tanh(X - 0.5) + 1) * std::sin(7.85 * X - 2.5 * T - 1.25) + std::sin(0.25 * T) / 2 +
                             std::exp(-50 * (X - bumpAt) * (X - bumpAt)) + std::sin(T - 6.28 * Z) / 8;
            ctrl[k][i][0] = x * s.ffdScale1[0] + s.ffdOffset[0];
            ctrl[k][i][1] = y * s.ffdScale1[1] + s.ffdOffset[1];
        }
    std::size_t o = 0;
    for (int K = 0; K < LYZ; ++K)
        for (int J = 0; J < LYZ; ++J)
            for (int I = 0; I < LX; ++I) {
                const double* c = ctrl[std::clamp(K - 1, 0, NZ - 1)][std::clamp(I - 1, 0, NX - 1)];
                out[o++] = c[0];
                out[o++] = c[1];
                out[o++] = s.ffdOffset[2];
            }
}

void basis(double t, double* w) {
    const double u = 1 - t;
    w[0] = u * u * u / 6;
    w[1] = (3 * t * t * t - 6 * t * t + 4) / 6;
    w[2] = (-3 * t * t * t + 3 * t * t + 3 * t + 1) / 6;
    w[3] = t * t * t / 6;
}

// The point, normalised, displaced by the tricubic B-spline over the lattice, then scaled.
void deform(const double in[3], const Lattice& lattice, const Params& s, double out[3]) {
    static constexpr int cells[3] = {NX, NY, NZ}, stride[3] = {1, LX, LX * LYZ};
    double w[3][4], u[3], d[3] = {0, 0, 0};
    int base = 0;
    for (int a = 0; a < 3; ++a) {
        u[a] = (in[a] - s.ffdOffset[a]) / s.ffdScale1[a];
        const double q = std::clamp(u[a], 0.0, kCellLimit) * cells[a];
        const int cell = static_cast<int>(q);
        basis(q - cell, w[a]);
        base += cell * stride[a];
    }
    for (int c = 0; c < 4; ++c)
        for (int b = 0; b < 4; ++b) {
            const double wbc = w[1][b] * w[2][c];
            const double* at = &lattice[static_cast<std::size_t>(3 * (base + LX * (b + LYZ * c)))];
            for (int a = 0; a < 4; ++a, at += 3)
                for (int k = 0; k < 3; ++k) d[k] += w[0][a] * wbc * at[k];
        }
    for (int k = 0; k < 3; ++k) out[k] = (u[k] + d[k]) * s.ffdScale2[k];
}

// The camera's projection and view times the wave's turn and move. Column-major.
void buildMatrix(const Params& s, double aspect, double m[16]) {
    double ax = s.ang[0], ay = s.ang[1], az = s.ang[2];
    double al = std::sqrt(ax * ax + ay * ay + az * az);
    if (al == 0) al = 1;
    ax /= al; ay /= al; az /= al;
    const double th = s.angRot * kPi / 180, c = std::cos(th), sn = std::sin(th), t = 1 - c;
    const double r[3][3] = {{t * ax * ax + c, t * ax * ay + sn * az, t * ax * az - sn * ay},
                            {t * ax * ay - sn * az, t * ay * ay + c, t * ay * az + sn * ax},
                            {t * ax * az + sn * ay, t * ay * az - sn * ax, t * az * az + c}};
    const double tx = s.pos[0], ty = s.pos[1], tz = s.pos[2] - kEyeZ, f = 1 / std::tan(kFovy / 2);
    const double p00 = f / aspect, p22 = (kFar + kNear) / (kNear - kFar), p23 = 2 * kFar * kNear / (kNear - kFar);
    for (int col = 0; col < 3; ++col) {
        m[4 * col] = p00 * r[col][0];
        m[4 * col + 1] = f * r[col][1];
        m[4 * col + 2] = p22 * r[col][2];
        m[4 * col + 3] = -r[col][2];
    }
    m[12] = p00 * tx; m[13] = f * ty; m[14] = p22 * tz + p23; m[15] = -tz;
}
} // namespace

void Wave::reset() {
    for (std::size_t i = 0; i < COUNT; ++i)
        for (std::size_t k = 0; k < 4; ++k) {
            m_p[4 * i + k] = m_prev[4 * i + k] = k < 3 ? kStartPlace[i][k] : 1.f;
            m_v[4 * i + k] = k < 3 ? kStartSpeed[i][k] : 0.f;
        }
    m_clock = m_smoothed = m_acc = m_latticeTime = m_latticeFrom = m_latticeShare = 0;
    m_noise = 0;
}

// Setting the clock sets the lattice's time too, which starts its crossing over.
void Wave::setClock(double value) {
    m_clock = value;
    m_latticeFrom = m_latticeTime;
    m_latticeTime = value;
    m_latticeShare = 1;
}

double Wave::crossFrame(double now, double dt) {
    m_latticeFrom += now - m_latticeTime;
    m_latticeTime = now;
    const double a = m_latticeShare;
    if (a <= 0) return 0;
    m_latticeShare = std::max(0.0, a - kCrossStep * std::max(dt, 0.0) * 60);
    return a * a * (3 - 2 * a);
}

void Wave::keep(std::vector<unsigned char>& out) const {
    static_assert(std::is_trivially_copyable_v<Wave>);
    const auto* from = reinterpret_cast<const unsigned char*>(this);
    out.insert(out.end(), from, from + sizeof(*this));
}

bool Wave::take(const unsigned char*& at, const unsigned char* end) {
    if (static_cast<std::size_t>(end - at) < sizeof(*this)) return false;
    Wave w;
    std::memcpy(static_cast<void*>(&w), at, sizeof(w));
    for (const auto* list : {&w.m_p, &w.m_prev, &w.m_v, &w.m_control})
        for (const float f : *list)
            if (!std::isfinite(f)) return false;
    for (const double d : {w.m_clock, w.m_smoothed, w.m_acc, w.m_latticeTime, w.m_latticeFrom, w.m_latticeShare})
        if (!std::isfinite(d)) return false;
    at += sizeof(w);
    *this = w;
    return true;
}

void Wave::step(const Params& s) {
    float *p = m_p.data(), *v = m_v.data();
    m_prev = m_p;
    const double dt = double(s.timestep) * kClockRate;
    m_clock += dt;
    if (m_clock > kClockWrap) setClock(0);
    const double nearL = s.length, farL = s.length * kFarLength, k = s.tension, kFarT = s.tension * kFarTension;
    for (int r = 0; r < N; ++r)
        for (int c = 0; c < N; ++c) {
            const int i = 4 * (N * r + c);
            if (c > 0) spring(p, v, i, i - 4, nearL, k);
            if (c > 1) spring(p, v, i, i - 8, farL, kFarT);
            if (r > 0) spring(p, v, i, i - 4 * N, nearL, k);
            if (r > 1) spring(p, v, i, i - 8 * N, farL, kFarT);
            for (int a = 0; a < 3; ++a) v[i + a] = float(v[i + a] + s.perturbation * noise(++m_noise));
        }
    const double damp = double(s.damping) * s.timestep;
    for (int i = 0; i < 4 * COUNT; i += 4)
        for (int a = 0; a < 3; ++a) {
            p[i + a] = float(p[i + a] + v[i + a] * dt);
            v[i + a] = float(v[i + a] - v[i + a] * damp);
        }
    m_smoothed += (m_clock - m_smoothed) * kSmoothing;
    const double pull = s.timestep * kPull;
    for (int r = 0; r < N; ++r) {
        const double t = double(r) / N + m_smoothed;
        v[4 * N * r] = float(v[4 * N * r] + pull);
        const int e = 4 * (N * r + N - 1);
        p[e] = 0;
        p[e + 1] = float(s.endY * (0.5 * std::sin(kEndYFreq * t) + 0.5));
        p[e + 2] = float(s.endZ * 0.5 * (std::cos(kEndZFreq * t) + 1));
        p[e + 3] = 1;
        v[e] = v[e + 1] = v[e + 2] = v[e + 3] = 0;
    }
}

void arrive(std::array<float, Wave::kPoints * 4>& c, float in, float rush, float t) {
    if (in >= 1.f && rush <= 0.f) return;
    for (std::size_t i = 0; i < c.size(); i += 4) {
        const float w = c[i + 3];
        if (!(w > 0.01f)) continue; // behind the eye
        const float x = std::clamp(c[i] / w, -1.5f, 1.5f), far = std::clamp(x * 0.5f + 0.5f, 0.f, 1.f);
        float k = std::clamp(in * 1.9f - far * 0.9f, 0.f, 1.f);
        k = k * k * (3.f - 2.f * k);
        c[i + 1] += w * (rush * k * (0.15f * std::sin(x * 2.4f - t * 2.3f) + 0.06f * std::sin(x * 5.3f - t * 3.7f)) - (1.f - k) * 1.5f);
    }
}

void Wave::update(const Params& s, float dt, float aspect) {
    const double T = kLatticeTime * m_clock, old = crossFrame(T, dt);
    m_acc = std::min(m_acc + std::max(double(dt), 0.0) * 60, double(kMaxSteps + 1));
    while (m_acc > 1) {
        step(s);
        m_acc -= 1;
    }
    Lattice lattice;
    buildLattice(T, s, lattice);
    if (old > 0) {
        Lattice before;
        buildLattice(m_latticeFrom, s, before);
        for (std::size_t i = 0; i < lattice.size(); ++i) lattice[i] += (before[i] - lattice[i]) * old;
    }
    double m[16];
    buildMatrix(s, aspect, m);
    for (std::size_t i = 0; i < m_p.size(); i += 4) {
        double at[3], to[3];
        for (std::size_t a = 0; a < 3; ++a) at[a] = m_prev[i + a] + (double(m_p[i + a]) - m_prev[i + a]) * m_acc;
        const double sc = shape(at[0], s.ffdParam1);
        at[1] *= sc;
        at[2] *= sc;
        deform(at, lattice, s, to);
        for (std::size_t k = 0; k < 4; ++k) m_control[i + k] = float(m[k] * to[0] + m[4 + k] * to[1] + m[8 + k] * to[2] + m[12 + k]);
    }
}

// ── The sets (scene-themes.js, WAVE_THEMES) ──

Params paramsOf(Set set) {
    Params p;
    const auto day = [&p] { // what the four of the day share
        p.timestep = 2.f; p.pos[0] = -8.2f; p.ffdScale2[0] = 3.2f;
        p.nightBlend = 0.499947f; p.night2dayBegin = 0.f; p.night2dayEnd = 5.16611f; p.day2nightBegin = 18.498f; p.day2nightEnd = 20.3312f;
        p.dayspread = 2.68038f; p.nightWhitBias = 0.486059f;
    };
    const auto radii = [&p](float r, float g, float b) { p.gaussianRad[0] = r; p.gaussianRad[1] = g; p.gaussianRad[2] = b; };
    const auto colour = [&p](int i, float r, float g, float b) { p.colour[i][0] = r; p.colour[i][1] = g; p.colour[i][2] = b; };
    switch (set) {
    case Set::Base: break;
    case Set::Day: day(); p.flakeSize = 0.0464771f; p.flakeFar = 12.2008f; p.flakeFarDist = 4.02735f; p.flakeGlare = 0.201367f; break;
    case Set::Dawn: // yoake
        day();
        p.brightness = 1.12108f; p.mipmapBias = 1.86511f; p.fresnel = 0.463044f; p.perturbation = 0.1f;
        p.ffdScale2[1] = 1.27473f; p.ffdScale2[2] = 2.88939f; p.ffdParam1 = -1.34164f;
        p.exposure = 1.1f; p.whiteLevel = 0.999878f; p.glareLevel = 1.5f; p.glareThresh = 0.8f; radii(1.23638f, 1.43047f, 1.55683f); p.glareSumPow = 0.5f;
        p.flakeFar = 12.0064f; p.flakeFarDist = 4.02735f; p.flakeGlare = 0.180536f;
        break;
    case Set::Dusk: // higure
        day();
        p.brightness = 1.06f; p.mipmapBias = 1.75802f; p.fresnel = 0.501002f; p.perturbation = 0.1f;
        p.ffdScale2[1] = 1.2f; p.ffdScale2[2] = 3.f; p.ffdParam1 = -1.83395f;
        p.exposure = 1.2f; p.whiteLevel = 0.999878f; p.glareLevel = 1.1f; p.glareThresh = 0.8f; radii(1.1f, 1.36f, 1.5f); p.glareSumPow = 0.5f;
        p.flakeSize = 0.0464771f; p.flakeFar = 12.6869f; p.flakeFarDist = 4.02735f; p.flakeGlare = 0.18748f;
        break;
    case Set::Night:
        day();
        p.brightness = 0.9f; p.mipmapBias = 1.75802f; p.fresnel = 0.52f; p.perturbation = 0.1f; p.angRot = 10.f;
        p.ffdScale2[1] = 1.2f; p.ffdScale2[2] = 3.f; p.ffdParam1 = -1.83395f;
        p.exposure = 1.41f; p.whiteLevel = 0.999878f; p.glareLevel = 1.33f; p.glareThresh = 0.699812f; radii(1.1f, 1.36f, 1.5f); p.glareSumPow = 0.5f;
        p.flakeFarDist = 4.09678f;
        break;
    case Set::Music: // music_1
        p.timestep = 3.72102f; p.pos[0] = -7.5f; p.pos[1] = 0.f; p.pos[2] = -5.2f; p.ang[1] = 0.796751f; p.ang[2] = 0.190364f; p.angRot = 13.1208f;
        p.ffdScale1[0] = 5.13725f; p.ffdScale2[0] = 3.2f; p.ffdScale2[1] = 0.99579f; p.ffdScale2[2] = 3.41782f;
        p.exposure = 1.51f; p.whiteLevel = 0.999878f; p.glareLevel = 2.46f; p.glareThresh = 0.260814f; radii(2.f, 2.2f, 2.5f); p.glareSumPow = 0.738001f;
        colour(0, 0.579004f, 0.435001f, 0.472f); colour(1, 0.f, 0.f, 0.f); colour(2, 1.2f, 1.f, 1.1f); colour(3, 0.5f, 0.f, 0.5f);
        p.flakeSize = 0.0464771f; p.flakeFar = 12.0064f; p.flakeGlare = 0.201367f;
        break;
    }
    return p;
}

Params blend(const Params& from, const Params& to, float k) {
    constexpr std::size_t n = sizeof(Params) / sizeof(float);
    float a[n], b[n];
    std::memcpy(a, &from, sizeof(a));
    std::memcpy(b, &to, sizeof(b));
    for (std::size_t i = 0; i < n; ++i) a[i] += (b[i] - a[i]) * k;
    Params out;
    std::memcpy(&out, a, sizeof(a));
    return out;
}

// Four-hour changes that start every six hours, each followed by two hours of one set.
Params paramsAt(float hour) {
    static constexpr struct { Set from, to; float start; } kCycle[4] = {
        {Set::Night, Set::Dawn, 1.f}, {Set::Dawn, Set::Day, 7.f}, {Set::Day, Set::Dusk, 13.f}, {Set::Dusk, Set::Night, 19.f}};
    for (int i = 3; i >= 0; --i)
        if (hour >= kCycle[i].start)
            return blend(paramsOf(kCycle[i].from), paramsOf(kCycle[i].to), float(smooth((hour - kCycle[i].start) / 4.f)));
    return paramsOf(Set::Night);
}

// ── The backdrop's clock (backdrop.js) ──

Backdrop backdropAt(const Params& p, float hour, int month, int day, bool music) {
    static constexpr int kDays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    Backdrop b;
    const double t = hour / 24.0, s = std::clamp(double(p.dayspread), 1.0, 3.0);
    const auto step = [](double a, double z, double x) { return x < a ? 0.0 : x > z ? 1.0 : smooth((x - a) / (z - a)); };
    const double up = step(p.night2dayBegin / 24.0, p.night2dayEnd / 24.0, t), down = step(p.day2nightBegin / 24.0, p.day2nightEnd / 24.0, t);
    b.dayTime = float(music ? t * 1000 / 24 : 2400 * (-2 * t * t * t + 3 * t * t + s * (2 * t * t * t - 3 * t * t + t)));
    b.nightTime = float(2400 * std::fmod(t + 0.5, 1.0));
    b.nightDayBlend = float(1 - p.nightBlend * (1 - up * (1 - down)));
    b.nightBrightness = p.nightWhitBias;
    month = std::clamp(month, 0, 11);
    b.monthTime = 30.f * float(std::clamp(day, 1, kDays[month]) - 1) / float(kDays[month]);
    for (int which = 0; which < 2; ++which)
        for (int k = 0; k < 10; ++k)
            for (int c = 0; c < 3; ++c) {
                b.day[which][k][c] = kDayFit[(month + which) % 12][c][k];
                b.night[which][k][c] = kNightFit[(month + which) % 12][c][k];
            }
    return b;
}

// ── The passes after the wave (postprocess.js) ──

Glare glareOf(const Params& p) {
    Glare g;
    for (int c = 0; c < 3; ++c) {
        const double sigma = p.gaussianRad[c];
        const int reach = sigma > 0 ? std::clamp(int(std::floor(3 * sigma - 1)), 0, 7) : 0;
        double w[8], total = 0;
        for (int k = 0; k < 8; ++k) {
            w[k] = k <= reach && sigma > 0 ? std::exp(-(k * k) / (2 * sigma * sigma)) : k == 0 ? 1 : 0;
            total += k == 0 ? w[k] : 2 * w[k];
        }
        for (int k = 0; k < 8; ++k) g.gauss[k][c] = float(w[k] / total);
    }
    double sum = 0;
    for (int l = 0; l < 6; ++l) sum += std::pow(double(p.glareSumPow), l);
    for (int l = 0; l < 6; ++l) g.levels[l] = float(double(p.glareLevel) * p.glareLevel / sum * std::pow(double(p.glareSumPow), l));
    return g;
}

std::array<float, 128> fresnelTable() {
    static constexpr double k[][2] = {{0, 0}, {14, 0}, {17, 0.031}, {19, 0.133}, {21, 0.349}, {22, 0.486}, {24, 0.753}, {26, 0.922}, {29, 0.988},
        {32, 0.953}, {34, 0.89}, {36, 0.796}, {38, 0.698}, {43, 0.482}, {48, 0.329}, {58, 0.153}, {77, 0.035}, {120, 0}, {511, 0}};
    constexpr int n = int(std::size(k));
    std::array<float, 128> out{};
    for (int i = 0; i < 128; ++i) {
        int j = 0;
        while (j < n - 2 && i > k[j + 1][0]) ++j;
        const double t = (i - k[j][0]) / (k[j + 1][0] - k[j][0]);
        const double p0 = k[std::max(j - 1, 0)][1], p1 = k[j][1], p2 = k[j + 1][1], p3 = k[std::min(j + 2, n - 1)][1];
        const double v = 0.5 * (2 * p1 + (p2 - p0) * t + (2 * p0 - 5 * p1 + 4 * p2 - p3) * t * t + (3 * p1 - p0 - 3 * p2 + p3) * t * t * t);
        out[std::size_t(i)] = float(std::floor(255 * std::clamp(v, 0.0, 1.0) + 0.5) / 255);
    }
    return out;
}

} // namespace ps3
