// The PlayStation 3's flakes (3.4): see Ps3Wave.hpp for where they come from and
// their licence. particles-reverse.js moves them; particles.js's two programs
// give each its place, its light and its colour, here once for the whole flake.
#include "cards/Ps3Wave.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace ps3 {
namespace {
constexpr int M = Wave::kMesh, N = Wave::kSide;
constexpr float kFovy = 0.925025f, kPi = 3.14159265f, kFreeLife = -666.f;
// PARTICLES.mnu's, the same in every set.
constexpr float kVelMin = 0.15064f, kVelMul = 0.19f, kVelVar = 0.282567f, kCone = 51.8695f * 0.0174533f, kNegative = 0.173899f;
constexpr int kBurst = 16;
constexpr float kBurstChance = 0.479115f, kAging = 0.00285223f, kAgingVar = 0.493003f, kFriction = 0.030551f, kSpin = 2.74f, kTime = 0.0088883f;
constexpr float kGravity = -6.8e-05f, kDrift = 0.225311f;
constexpr float kSpot[3] = {4.16f, 2.63f, -7.6f}, kEye[3] = {0.f, 0.f, 2.f};
constexpr float kPower = 35.2904f, kSpecular = 74.74f, kLambert = 8.f, kExposure = 0.0390458f, kFresnel = 1.33319f;
constexpr float kSizeNear = 0.0772033f, kSizeFar = 0.874062f, kNear = 6.12435f, kNearDist = 1.3193f, kNearPow = 2.47206f, kFarPow = 1.83324f;
constexpr float kNearDark = 6.24028f, kFarDark = 13.9f, kFuzz = 3.79f, kNearAlign = 0.722f, kSizeAlign = 13.19f, kGlareScale = 5.44386f;
// PARTICLES_SPE.mnu's, for a picture of 720 lines: half of what one of 480 gets.
constexpr float kBigger = 0.5f * 0.0218883f, kAlpha = 1.f - 0.5f * 0.555603f;
constexpr float kLow[3] = {-10.f, -10.f, -12.f}, kHigh[3] = {10.f, 10.f, 7.f};

// The sixteen colours that a glint runs through.
constexpr std::uint32_t kPalette[16] = {0xf7f9bd, 0xf3dc60, 0xdc993c, 0xc06a49, 0xd4488a, 0xce34be, 0x964cde, 0x638af4,
                                        0x357ce9, 0x496de7, 0x6d84ec, 0xa482f5, 0xda85d8, 0xc58b73, 0xb6a856, 0xb3bba0};

float clamp01(float v) { return std::clamp(v, 0.f, 1.f); }
float dot(const float* a, const float* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

// proc_iridescent.tga at a normal's x and y: a spiral of the palette (iridescentTexels).
void iridescence(float nx, float ny, float out[3]) {
    const float dx = nx * 64.f, dy = -ny * 64.f, r = std::sqrt(dx * dx + dy * dy);
    const float phase = (std::atan2(dy, dx) - 0.025f * r - 0.00006f * r * r) / (2.f * kPi);
    const float u = (phase - std::floor(phase)) * 16.f - 0.5f, k = std::floor(u), f = u - k;
    const int at = static_cast<int>(k) + 16;
    for (int c = 0; c < 3; ++c) {
        const auto of = [&](int i) { return float((kPalette[(at + i) & 15] >> (16 - 8 * c)) & 255u) / 255.f; };
        const float a = of(-1), b = of(0), d = of(1), e = of(2);
        out[c] = clamp01(0.5f * (2.f * b + (d - a) * f + (2.f * a - 5.f * b + 4.f * d - e) * f * f + (3.f * b - a - 3.f * d + e) * f * f * f));
    }
}

// Where a vertex of the cloth is in the world: the shader's own sum over the control points, taken back through the camera.
void vertexAt(const float* control, int column, int line, float aspect, float out[3]) {
    const auto weights = [](int cell, float w[4]) {
        const float t = float(cell & 7) * (16.f / 127.f), u = 1.f - t;
        w[0] = u * u * u / 6.f;
        w[1] = (3.f * t * t * t - 6.f * t * t + 4.f) / 6.f;
        w[2] = (-3.f * t * t * t + 3.f * t * t + 3.f * t + 1.f) / 6.f;
        w[3] = t * t * t / 6.f;
    };
    float wx[4], wy[4], x = 0, y = 0, w = 0;
    weights(column, wx);
    weights(line, wy);
    for (int b = 0; b < 4; ++b)
        for (int a = 0; a < 4; ++a) {
            const float* c = control + 4 * (N * ((line >> 3) + b) + (column >> 3) + a);
            const float k = wx[a] * wy[b];
            x += c[0] * k;
            y += c[1] * k;
            w += c[3] * k;
        }
    const float f = 1.f / std::tan(kFovy / 2.f);
    out[0] = x * aspect / f;
    out[1] = y / f;
    out[2] = kEye[2] - w;
}
} // namespace

Flakes::Flakes() : m_all(kMost) {
    m_free.reserve(kMost);
    for (int i = kMost - 1; i >= 0; --i) {
        One& o = m_all[static_cast<std::size_t>(i)];
        o = {};
        o.life = kFreeLife;
        const float u = float(share()), a = std::sqrt(std::max(0.f, 1.f - u)), b = std::sqrt(u);
        const float s = float(share()) * 2.f * kPi, t = float(share()) * 2.f * kPi;
        o.q[0] = a * std::sin(s); o.q[1] = a * std::cos(s); o.q[2] = b * std::sin(t); o.q[3] = b * std::cos(t);
        m_free.push_back(static_cast<std::uint16_t>(i));
    }
    m_spots.reserve(kMost);
}

// qglbase's: the integer hash of a counter, in (-1, 1].
double Flakes::draw() {
    ++m_seed;
    const std::uint32_t x = m_seed ^ (m_seed << 13), t = (x * (x * x * 15731u + 789221u) + 1376312589u) & 0x7fffffffu;
    return 1.0 - double(float(t)) / 1073741824.0;
}

// A vertex picked the frame before: a flake leaves it in a cone around the way it moves.
void Flakes::born(int cell, const float* now, const float* before, float dt, float aspect) {
    if (m_free.empty()) return;
    float at[3], was[3], d[3];
    vertexAt(now, cell % M, cell / M, aspect, at);
    vertexAt(before, cell % M, cell / M, aspect, was);
    const float k = 1.f / (dt * 60.f * kTime);
    for (int i = 0; i < 3; ++i) d[i] = (at[i] - was[i]) * k;
    const float v = std::sqrt(dot(d, d));
    if (!(v >= 0.0001f)) return;
    const float turn = share() < kNegative ? -1.f / v : 1.f / v;
    for (float& c : d) c *= turn;
    // Two ways across it.
    float a[3], b[3];
    const float x = d[2] * d[2] + d[1] * d[1], y = d[2] * d[2] + d[0] * d[0], z = d[1] * d[1] + d[0] * d[0];
    if (x > y && x > z) { a[0] = 0; a[1] = d[2]; a[2] = -d[1]; }
    else if (x > y || !(y > z)) { a[0] = d[1]; a[1] = -d[0]; a[2] = 0; }
    else { a[0] = -d[2]; a[1] = 0; a[2] = d[0]; }
    const float al = 1.f / std::sqrt(dot(a, a));
    for (float& c : a) c *= al;
    b[0] = d[1] * a[2] - d[2] * a[1]; b[1] = d[2] * a[0] - d[0] * a[2]; b[2] = d[0] * a[1] - d[1] * a[0];
    const float theta = float(share()) * kCone, phi = float(share()) * 2.f * kPi;
    const float st = std::sin(theta), ct = std::cos(theta), sp = std::sin(phi), cp = std::cos(phi);
    const float speed = std::max(std::sqrt(v * kVelMul * (1.f + kVelVar * float(draw()))), kVelMin);
    One& o = m_all[m_free.back()];
    m_free.pop_back();
    std::copy(at, at + 3, o.p);
    o.life = 0.f;
    for (int i = 0; i < 2; ++i) o.v[i] = (d[i] * ct + (a[i] * cp + b[i] * sp) * st) * speed;
    o.v[2] = 0.f; // `emit vel zscale` is 0
    o.aging = std::max(0.001f, kAging * (1.f + kAgingVar * float(draw())));
}

void Flakes::step(const Params&, const float* now, const float* before, float dt, float aspect) {
    // Which vertices let one go: a burst about every other frame, and now and then a whole line, one after the other.
    m_picked.clear();
    const auto any = [this] { return static_cast<int>(share() * (M - 1)); };
    if (share() < kBurstChance)
        for (int i = 0; i < kBurst; ++i) {
            const int column = any();
            m_picked.push_back(M * any() + column);
        }
    if (m_sweep == 0) {
        if (share() < 0.06) {
            m_column = any();
            m_line = any();
            m_sweep = static_cast<int>(draw() * 80) + 100;
        }
    } else if (!(m_frame & 1)) {
        if (m_column < M) {
            m_picked.push_back(M * m_line + m_column++);
            --m_sweep;
        } else {
            m_sweep = 0;
        }
    }
    for (const int cell : m_due) born(cell, now, before, dt, aspect);
    std::swap(m_due, m_picked);
    ++m_frame;

    // Their own move: the drift's generators start over every frame.
    std::uint32_t noise[3] = {0x98756161u, 0x21324889u, 0x82181158u};
    const auto next = [&noise](int i) {
        noise[i] *= 16807u;
        const std::uint32_t bits = 0x40000000u | (noise[i] >> 9);
        float f;
        std::memcpy(&f, &bits, sizeof(f));
        return (f - 3.f) * kDrift;
    };
    for (std::size_t i = 0; i < m_all.size(); ++i) {
        One& o = m_all[i];
        if (o.life == kFreeLife) continue;
        const float force[3] = {next(0), next(1) + kGravity, next(2)};
        bool out = false;
        for (int k = 0; k < 3; ++k) {
            o.v[k] += (force[k] - kFriction * o.v[k]) * kTime;
            o.p[k] += o.v[k] * kTime;
            out |= o.p[k] < kLow[k] || o.p[k] > kHigh[k];
        }
        o.life += o.aging;
        if (out || o.life >= 0.99999f) {
            o.life = kFreeLife;
            m_free.push_back(static_cast<std::uint16_t>(i));
            continue;
        }
        const float t = 2.f * kPi * o.life, x = std::sin(t * 0.37f), y = std::cos(t * 0.17f), z = std::cos(t * 0.31f), k = 0.5f * kSpin / 60.f;
        const float q[4] = {o.q[0], o.q[1], o.q[2], o.q[3]};
        o.q[0] += (x * q[3] + (y * q[2] - z * q[1])) * k;
        o.q[1] += (y * q[3] + (z * q[0] - x * q[2])) * k;
        o.q[2] += (z * q[3] + (x * q[1] - y * q[0])) * k;
        o.q[3] -= (x * q[0] + y * q[1] + z * q[2]) * k;
        const float n = 1.f / std::sqrt(o.q[0] * o.q[0] + o.q[1] * o.q[1] + o.q[2] * o.q[2] + o.q[3] * o.q[3]);
        for (float& c : o.q) c *= n;
    }
}

void Flakes::update(const Params& p, const float* now, const float* before, float dt, float aspect) {
    if (dt <= 1e-4f) return;
    // It starts empty and fills up in the first second, a little in each frame: all at once would be seen as a stop.
    for (int i = 0; i < 4 && m_warm > 0; ++i, --m_warm) step(p, now, before, dt, aspect);
    for (m_carry = std::min(m_carry + dt * 60.f, 4.f); m_carry >= 1.f; m_carry -= 1.f) step(p, now, before, dt, aspect);
}

// All of them, and where its draws are; the vertices that were picked are not worth keeping.
void Flakes::keep(std::vector<unsigned char>& out) const {
    const auto put = [&out](const void* p, std::size_t n) {
        const auto* b = static_cast<const unsigned char*>(p);
        out.insert(out.end(), b, b + n);
    };
    const std::int32_t whole[4] = {m_sweep, m_column, m_line, m_warm};
    const std::uint32_t draws[2] = {m_frame, m_seed};
    put(whole, sizeof(whole));
    put(draws, sizeof(draws));
    put(&m_carry, sizeof(m_carry));
    put(m_all.data(), m_all.size() * sizeof(One));
}

bool Flakes::take(const unsigned char*& at, const unsigned char* end) {
    std::int32_t whole[4];
    std::uint32_t draws[2];
    float carry = 0.f;
    std::vector<One> all(kMost);
    const std::size_t bytes = all.size() * sizeof(One);
    if (static_cast<std::size_t>(end - at) < sizeof(whole) + sizeof(draws) + sizeof(carry) + bytes) return false;
    const unsigned char* from = at;
    const auto get = [&from](void* p, std::size_t n) { std::memcpy(p, from, n); from += n; };
    get(whole, sizeof(whole));
    get(draws, sizeof(draws));
    get(&carry, sizeof(carry));
    get(all.data(), bytes);
    if (whole[1] < 0 || whole[1] > M || whole[2] < 0 || whole[2] >= M || !(carry >= 0.f && carry <= 4.f)) return false;
    for (const One& o : all) {
        const float sum = o.p[0] + o.p[1] + o.p[2] + o.life + o.v[0] + o.v[1] + o.v[2] + o.aging + o.q[0] + o.q[1] + o.q[2] + o.q[3];
        if (!std::isfinite(sum)) return false;
    }
    at = from;
    m_all = std::move(all);
    m_free.clear();
    for (int i = kMost - 1; i >= 0; --i)
        if (m_all[static_cast<std::size_t>(i)].life == kFreeLife) m_free.push_back(static_cast<std::uint16_t>(i));
    m_picked.clear();
    m_due.clear();
    m_sweep = whole[0]; m_column = whole[1]; m_line = whole[2]; m_warm = whole[3];
    m_frame = draws[0]; m_seed = draws[1];
    m_carry = carry;
    return true;
}

const std::vector<Flakes::Spot>& Flakes::spots(const Params& set, float aspect) {
    m_spots.clear();
    const float f = 1.f / std::tan(kFovy / 2.f), middle = set.flakeSize + kBigger;
    const auto ramp = [](float x, float a, float b) { return clamp01((x - a) / (b - a)); };
    for (const One& o : m_all) {
        if (o.life == kFreeLife) continue;
        // The lens: what is close and what is far, out of focus.
        const float deep = kEye[2] - o.p[2];
        if (deep < 0.2f) continue;
        const float view[3] = {-o.p[0], -o.p[1], deep}, dist = std::sqrt(dot(view, view));
        const float eye[3] = {view[0] / dist, view[1] / dist, view[2] / dist};
        const float nearBlur = 1.f - ramp(dist, kNear, kNear + kNearDist), farBlur = ramp(dist, set.flakeFar, set.flakeFar + set.flakeFarDist);
        const float nearCurve = nearBlur > 0.f ? std::pow(nearBlur, kNearPow) : 0.f, farCurve = farBlur > 0.f ? std::pow(farBlur, kFarPow) : 0.f;
        float size = middle + (kSizeNear - middle) * nearCurve;
        size += (kSizeFar - size) * farCurve;
        const float reach = size * f, x = o.p[0] * f / aspect, y = o.p[1] * f;
        if (std::fabs(x) > deep + reach || std::fabs(y) > deep + reach) continue; // out of the screen
        const float apparent = 2.f * std::atan(size / dist) / kFovy, ff = set.flakeFar;
        const float band = 1.f + ramp(dist, ff - 0.2f, ff) - ramp(dist, ff - 0.6f, ff - 0.4f);

        // How much of it is seen, but for the way it faces.
        float wall = 1e9f;
        for (int k = 0; k < 3; ++k) wall = std::min({wall, o.p[k] - kLow[k], kHigh[k] - o.p[k]});
        wall = clamp01(5.f * wall);
        const float life = std::min(o.life, 0.02f) * 50.f * (1.f - std::max(o.life - 0.94f, 0.f) * 16.6667f);
        const float seen = kAlpha * life * band * (1.f - clamp01(farBlur * apparent * kFarDark)) * (1.f - clamp01(nearBlur * apparent * kNearDark)) *
                           wall * wall * (3.f - 2.f * wall);
        if (seen < 0.004f) continue;
        const auto facing = [&](const float* n) {
            const float edge = 1.f - std::fabs(dot(eye, n));
            return edge > 0.f ? 1.f - std::pow(edge, kFresnel) : 1.f;
        };

        // The light: white from the side, and the glint, of the colour that its face has.
        const float* q = o.q;
        const float face[3] = {2.f * (q[0] * q[2] + q[3] * q[1]), 2.f * (q[1] * q[2] - q[3] * q[0]), 1.f - 2.f * (q[0] * q[0] + q[1] * q[1])};
        float light[3] = {kSpot[0] - o.p[0], kSpot[1] - o.p[1], kSpot[2] - o.p[2]};
        const float ll = 1.f / std::sqrt(dot(light, light));
        float half[3];
        for (int k = 0; k < 3; ++k) {
            light[k] *= ll;
            half[k] = light[k] + eye[k];
        }
        const float glint = std::fabs(dot(face, half)) / std::sqrt(std::max(dot(half, half), 1e-10f));
        const float shine = glint > 0.8f ? std::pow(std::min(glint, 1.f), kPower) : 0.f, white = std::fabs(dot(face, light)) * kLambert;
        float tint[3] = {0.f, 0.f, 0.f};
        if (shine > 0.f) iridescence(face[0], face[1], tint);

        const float align = clamp01(apparent * kSizeAlign + nearCurve * kNearAlign + ramp(dist, ff - 0.4f, ff - 0.2f));
        float t[4] = {q[0] * (1.f - align), q[1] * (1.f - align), q[2] * (1.f - align), q[3] + align * (1.f - q[3])};
        const float tl = 1.f / std::sqrt(std::max(t[0] * t[0] + t[1] * t[1] + t[2] * t[2] + t[3] * t[3], 1e-10f));
        for (float& c : t) c *= tl;
        const float turned[3] = {2.f * (t[0] * t[2] + t[3] * t[1]), 2.f * (t[1] * t[2] - t[3] * t[0]), 1.f - 2.f * (t[0] * t[0] + t[1] * t[1])};
        Spot s{{o.p[0], o.p[1], -deep}, clamp01(nearCurve + farCurve),
               {(1.f - 2.f * (t[1] * t[1] + t[2] * t[2])) * size, 2.f * (t[0] * t[1] + t[3] * t[2]) * size, 2.f * (t[0] * t[2] - t[3] * t[1]) * size},
               0.85f + (kFuzz - 0.85f) * nearCurve,
               {2.f * (t[0] * t[1] - t[3] * t[2]) * size, (1.f - 2.f * (t[0] * t[0] + t[2] * t[2])) * size, 2.f * (t[1] * t[2] + t[3] * t[0]) * size},
               {}};
        const float body = seen * facing(turned);
        float most = 0.f;
        for (int k = 0; k < 3; ++k) {
            s.colour[k] = (1.f - std::exp(-kExposure * (white + shine * kSpecular * tint[k]))) * body;
            most = std::max(most, s.colour[k]);
        }
        if (most > 0.004f) m_spots.push_back(s);

        // Its glare, only while it sends the light to the eye.
        const float wide = size * kGlareScale * shine;
        if (wide < 0.004f) continue;
        static constexpr float front[3] = {0.f, 0.f, 1.f};
        const float glare = seen * facing(front) * set.flakeGlare;
        Spot g{{o.p[0], o.p[1], -deep}, -1.f, {wide, 0.f, 0.f}, 0.f, {0.f, wide, 0.f}, {}};
        for (int k = 0; k < 3; ++k) g.colour[k] = (1.f - std::exp(-kExposure * shine * kSpecular * tint[k])) * glare;
        if (std::max({g.colour[0], g.colour[1], g.colour[2]}) > 0.004f) m_spots.push_back(g);
    }
    return m_spots;
}

} // namespace ps3
