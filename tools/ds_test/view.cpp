// See view.sh. The includes are cut out of deko3d and melonDS.
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <utility>
#include "mm_vec.h"
using u32 = uint32_t;
struct Device { bool isYAxisPointsDown() { return false; } bool isOriginLowerLeft() { return false; } // melonDS asks for nothing else
#include "flip.inc"
};
#include "turn.inc"
int main() {
    int bad = 0;
    // The rasterizer's +Y points down; what the shaders give points up.
    const float up = Device{}.viewportFlipY() ? -1.f : 1.f;
    for (int rotation = 0; rotation < 4; ++rotation) {
        struct { float Projection[16]; } transformation;
#include "matrix.inc"
        for (float fx : {0.1f, 0.5f, 0.8f}) for (float fy : {0.1f, 0.6f, 0.9f}) {
            const float x = fx * screenWidth, y = fy * screenHeight;
            const float* m = transformation.Projection;
            const float cx = m[0] * x + m[4] * y + m[12], cy = m[1] * x + m[5] * y + m[13];
            const float px = 640 + 640 * cx, py = 360 + up * 360 * cy; // the pixel it is seen at
            u32 tx, ty, sx, sy;
            Rotate90Deg(tx, ty, (u32)std::lround(px), (u32)std::lround(py), rotation);      // a finger on it
            Rotate90DegInv(sx, sy, (u32)std::lround(x), (u32)std::lround(y), rotation);     // where drawing is allowed
            const bool ok = std::fabs((float)tx - x) < 2 && std::fabs((float)ty - y) < 2 && std::fabs((float)sx - px) < 2 && std::fabs((float)sy - py) < 2;
            if (!ok) { ++bad; std::printf("turn %d: (%.0f %.0f) seen at (%.0f %.0f), a finger there touches (%u %u)\n", rotation, x, y, px, py, tx, ty); }
        }
    }
    std::printf(bad ? "view: %d failed\n" : "view: OK\n", bad);
    return bad != 0;
}
