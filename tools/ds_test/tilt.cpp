// The rules that turn the picture (projects/ds/src/PrismaTilt.h), with a sensor made up here.
#include "PrismaTilt.h"
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
using Prisma::Tilt;
static int bad = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++bad; } } while (0)
struct Rig {
    Tilt t; double now = 1; int s, turns = 0; float noise = 0.f;
    explicit Rig(int sign) : s(sign) {}
    // up: which edge is up, in degrees clockwise from the top one (0 top, 90 right, 270 left); lean 1 upright, 0 flat
    void hold(float up, float lean, double seconds) {
        for (int i = 0; i < seconds * 60; ++i, now += 1 / 60.0) {
            const float a = up * 3.14159f / 180.f, n = noise * ((std::rand() % 200) / 100.f - 1.f);
            turns += t.Step(s * (std::sin(a) * lean + n), s * (std::cos(a) * lean - n), now);
        }
    }
};
int main() {
    for (int s : {1, -1}) {
        Rig r(s); r.noise = 0.15f;
        r.hold(0, 0.8f, 2); CHECK(r.t.Rotation == 0 && r.t.Sign == s && r.turns == 0);
        r.hold(90, 0.8f, 1); CHECK(r.t.Rotation == 1 && r.turns == 1);
        r.hold(90, 0.05f, 5); CHECK(r.t.Rotation == 1);              // put on the table: stays
        r.hold(0, 0.7f, 1); CHECK(r.t.Rotation == 0 && r.turns == 2);
        r.hold(270, 0.7f, 1); CHECK(r.t.Rotation == 3 && r.turns == 3);
        r.hold(315, 0.9f, 5); CHECK(r.t.Rotation == 3 && r.turns == 3); // at an angle: does not dance
        r.hold(0, 0.9f, 0.2); r.hold(270, 0.9f, 1); CHECK(r.turns == 3); // a jolt
        r.hold(180, 0.9f, 1); CHECK(r.t.Sign == s);                   // passing upside down teaches nothing
        Rig known(s); known.t.Sign = s; known.hold(90, 0.9f, 1); CHECK(known.t.Rotation == 1); // starts upright
    }
    for (int rot : {0, 1, 2, 3}) for (int i = 0; i < 4; ++i) { int seen = 0; for (int j = 0; j < 4; ++j) seen += Prisma::TurnedFrom(j, rot) == i; CHECK(seen == 1); }
    CHECK(Prisma::TurnedFrom(0, 1) == 1 && Prisma::TurnedFrom(0, 3) == 3 && Prisma::TurnedFrom(1, 1) == 2);
    std::printf(bad ? "%d failed\n" : "tilt: OK\n", bad);
    return bad != 0;
}
