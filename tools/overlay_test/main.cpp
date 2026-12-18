// Draws the overlay's real frames on the PC (Ronda 80): the volume island and
// the power menu at chosen moments, into the same 16-bit framebuffer the
// console gets. test.sh puts them over a picture and saves PNGs.
#include "ui.hpp"

#include <cstdio>
#include <string>
#include <vector>

using namespace ovl;

static void save(const std::vector<std::uint16_t>& fb, const std::string& path) {
    std::FILE* f = std::fopen(path.c_str(), "wb");
    std::fwrite(fb.data(), 2, fb.size(), f);
    std::fclose(f);
}

int main(int argc, char** argv) {
    const std::string root = argc > 1 ? argv[1] : ".";
    const std::string out = argc > 2 ? argv[2] : "/tmp";
    Assets as;
    if (!as.font.load(root + "/romfs/fonts/DejaVuSans.ttf")) {
        std::puts("font missing");
        return 1;
    }
    auto icon = [&](const char* name, int size, Image& dst) {
        Image full;
        if (!loadPng(root + "/romfs/icons/cards/" + name + ".png", full))
            std::printf("icon %s missing\n", name);
        dst = full.scaled(size);
    };
    icon("speaker", 22, as.speaker);
    icon("power", 22, as.power);
    icon("moon", 26, as.moon);
    icon("restart", 26, as.restart);
    icon("power", 26, as.powerTile);
    Canvas canvas(512 * 340);
    std::vector<std::uint16_t> fb(1280 * 720);
    int failures = 0;

    // Volume: opening, open, a later change, at the top end, closing.
    {
        VolumeIsland v;
        PowerMenu p;
        v.changed(10.f, 9, 15);
        const float times[] = {10.1f, 10.25f, 10.6f};
        int n = 0;
        for (float t : times) {
            renderFrame(fb.data(), 1280, canvas, as, v, p, t);
            save(fb, out + "/vol" + std::to_string(n++) + ".raw");
        }
        v.changed(10.7f, 10, 15);
        renderFrame(fb.data(), 1280, canvas, as, v, p, 10.78f);
        save(fb, out + "/vol3.raw");
        v.changed(11.f, 15, 15);
        v.changed(11.2f, 15, 15); // pressed again at the top: bounces
        renderFrame(fb.data(), 1280, canvas, as, v, p, 11.3f);
        save(fb, out + "/vol4.raw");
        v.changed(12.f, 0, 15);
        renderFrame(fb.data(), 1280, canvas, as, v, p, 12.5f);
        save(fb, out + "/vol5.raw");
        // Gone after it closes: nothing left on the layer.
        const bool shown = renderFrame(fb.data(), 1280, canvas, as, v, p, 12.f + VolumeIsland::kHold + 0.5f);
        bool clear = true;
        for (auto px : fb)
            clear = clear && px == 0;
        if (shown || !clear) {
            std::puts("FAIL: the island stays after it closes");
            ++failures;
        }
    }
    // Power menu: opening, open, moved, asking, answered.
    {
        VolumeIsland v;
        PowerMenu p;
        p.open(1.f);
        renderFrame(fb.data(), 1280, canvas, as, v, p, 1.08f);
        save(fb, out + "/pow0.raw");
        renderFrame(fb.data(), 1280, canvas, as, v, p, 1.5f);
        save(fb, out + "/pow1.raw");
        PadInput right;
        right.right = true;
        p.input(right, 1.6f);
        p.input(right, 1.7f);
        PadInput a;
        a.a = true;
        if (p.input(a, 1.8f) != PowerAction::None) {
            std::puts("FAIL: turn off went without asking");
            ++failures;
        }
        renderFrame(fb.data(), 1280, canvas, as, v, p, 2.2f);
        save(fb, out + "/pow2.raw");
        // A again answers Cancel (it is first).
        if (p.input(a, 2.3f) != PowerAction::None) {
            std::puts("FAIL: Cancel is not first");
            ++failures;
        }
        p.input(a, 2.6f); // asks again
        p.input(right, 2.9f);
        if (p.input(a, 3.0f) != PowerAction::Off) {
            std::puts("FAIL: turn off not given");
            ++failures;
        }
        // Touch: the first tile sleeps; outside the card closes.
        PowerMenu q;
        q.open(5.f);
        PadInput touch;
        touch.touchDown = true;
        touch.tx = 640.f - 148.f;
        touch.ty = 216.f + 76.f + 60.f;
        if (q.input(touch, 5.5f) != PowerAction::Sleep) {
            std::puts("FAIL: touching Sleep");
            ++failures;
        }
        touch.tx = 100.f;
        touch.ty = 100.f;
        if (q.input(touch, 5.6f) != PowerAction::Close) {
            std::puts("FAIL: touching outside");
            ++failures;
        }
        // While the volume shows over the menu.
        v.changed(6.f, 4, 15);
        renderFrame(fb.data(), 1280, canvas, as, v, q, 6.5f);
        save(fb, out + "/pow3.raw");
        q.close(7.f);
        renderFrame(fb.data(), 1280, canvas, as, v, q, 7.1f);
        save(fb, out + "/pow4.raw");
        if (q.visible(7.3f)) {
            std::puts("FAIL: the menu stays after closing");
            ++failures;
        }
    }
    std::printf("%s\n", failures ? "FAILED" : "ok");
    return failures ? 1 : 0;
}
