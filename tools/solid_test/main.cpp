// The game's box, the game card all the way round and the notice's drop, as
// the menu draws them. See test.sh.
#include "cards/CardsChrome.hpp"
#include "cards/CardsNoticeBlob.hpp"
#include "cards/CardsSolid.hpp"
#include <cstdio>
using namespace cards;
static void save(const nxui::Renderer& r, const std::string& path) {
    std::FILE* f = std::fopen(path.c_str(), "wb"); std::fprintf(f, "P6 1280 720 255\n");
    for (float v : r.px) std::fputc(static_cast<int>(std::clamp(v, 0.f, 1.f) * 255.f + 0.5f), f); std::fclose(f);
}
static void back(nxui::Renderer& r) { for (int i = 0; i < 1280 * 720; ++i) { const float k = (i / 1280) / 720.f; r.px[i * 3] = .14f + .1f * k; r.px[i * 3 + 1] = .18f + .1f * k; r.px[i * 3 + 2] = .30f + .15f * k; } }
int main(int argc, char** argv) {
    const std::string out = argc > 1 ? argv[1] : "/tmp";
    CardsChrome chrome; nxui::Texture art; art.s = cairo_image_surface_create_from_png((out + "/art.png").c_str());
    int bad = 0;
    { nxui::Renderer r; back(r);
      const float yaw[5] = {-1.25f, -0.70f, -0.30f, 0.f, 0.55f}, pitch[5] = {0.f, 0.05f, 0.05f, 0.05f, -0.40f};
      for (int i = 0; i < 5; ++i) solid::drawCase(chrome, r, &art, {30.f + i * 250.f, 40.f, 180.f, 252.f}, {yaw[i], pitch[i]}, 1.f);
      for (int i = 0; i < 8; ++i) solid::drawGameCard(chrome, r, &art, 85.f + i * 158.f, 520.f, 230.f, {-0.42f + i * 0.7854f, 0.10f}, 1.f);
      save(r, out + "/solid.ppm"); }
    namespace b = switchu::blob;
    for (int size : {b::kSizeMin, b::kDefaultSize, b::kSizeMax}) {
        nxui::Renderer r; back(r);
        for (int i = 0; i < 12; ++i) { // side by side, as if each column had its own edge
            const float t = i < 6 ? 0.06f + i * 0.09f : b::kIn + 1.5f + (i - 6) * 0.09f;
            nxui::Renderer one; back(one);
            const b::Shape s = b::shape(b::motion(t, 1.5f), size, 290.f, size == b::kSizeMin ? 84.f : 56.f);
            if (s.at(s.d1 - 1.f, 0.f) < 0.f && s.d0 > 0.f && s.at(s.d0 * 0.5f, 0.f) >= 0.f) { std::puts("FAIL: it came loose from the edge"); ++bad; }
            drawNoticeBlob(one, s, 120.f, i % 2 == 1 && size == b::kDefaultSize && i > 9, b::homeLight(t, b::kIn + 1.5f));
            const int cx = (i % 3) * 426, cy = (i / 3) * 180;
            for (int y = 0; y < 178; ++y) for (int x = 0; x < 420; ++x) for (int n = 0; n < 3; ++n)
                r.px[((cy + y) * 1280 + cx + x) * 3 + n] = one.px[((y + 30) * 1280 + 860 + x) * 3 + n];
        }
        save(r, out + "/drop" + std::to_string(size) + ".ppm");
        // Nothing on screen before it begins nor after it ends.
        for (float t : {0.f, b::kIn + 1.5f + b::kOut}) if (b::shape(b::motion(t, 1.5f), size, 290.f, 56.f).reach() > 0.6f) { std::puts("FAIL: a drop left on the edge"); ++bad; }
    }
    std::puts(bad ? "FAILED" : "ALL OK");
    return bad ? 1 : 0;
}
