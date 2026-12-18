// Draws the overlay's real frames on the PC (Ronda 80): the volume island and
// the power menu at chosen moments, into the same 16-bit framebuffer the
// console gets. test.sh puts them over a picture and saves PNGs.
#include "ui.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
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
    icon("sun", 30, as.sun);
    icon("bolt", 20, as.bolt);
    icon("pad", 24, as.pad);
    Canvas canvas(512 * 340);
    std::vector<std::uint16_t> fb(1280 * 720);
    int failures = 0;

    // Volume: opening, open, a later change, at the top end, closing.
    {
        VolumeIsland v;
        PowerMenu p;
        HomeMenu h;
        FrameState st;
        v.changed(10.f, 9, 15);
        const float times[] = {10.1f, 10.25f, 10.6f};
        int n = 0;
        for (float t : times) {
            renderFrame(fb.data(), 1280, canvas, as, v, p, h, t, st);
            save(fb, out + "/vol" + std::to_string(n++) + ".raw");
        }
        v.changed(10.7f, 10, 15);
        renderFrame(fb.data(), 1280, canvas, as, v, p, h, 10.78f, st);
        save(fb, out + "/vol3.raw");
        v.changed(11.f, 15, 15);
        v.changed(11.2f, 15, 15); // pressed again at the top: bounces
        renderFrame(fb.data(), 1280, canvas, as, v, p, h, 11.3f, st);
        save(fb, out + "/vol4.raw");
        v.changed(12.f, 0, 15);
        renderFrame(fb.data(), 1280, canvas, as, v, p, h, 12.5f, st);
        save(fb, out + "/vol5.raw");
        // Gone after it closes: nothing left on the layer.
        const bool shown = renderFrame(fb.data(), 1280, canvas, as, v, p, h, 12.f + VolumeIsland::kHold + 0.5f, st);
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
        HomeMenu h;
        FrameState st;
        std::fill(fb.begin(), fb.end(), 0);
        p.open(1.f);
        // Out of the island: pill, wide, growing down, open.
        const float steps[] = {1.06f, 1.14f, 1.24f, 1.36f, 1.46f};
        for (int i = 0; i < 5; ++i) {
            renderFrame(fb.data(), 1280, canvas, as, v, p, h, steps[i], st);
            save(fb, out + "/grow" + std::to_string(i) + ".raw");
        }
        renderFrame(fb.data(), 1280, canvas, as, v, p, h, 1.08f, st);
        save(fb, out + "/pow0.raw");
        renderFrame(fb.data(), 1280, canvas, as, v, p, h, 1.5f, st);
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
        renderFrame(fb.data(), 1280, canvas, as, v, p, h, 2.2f, st);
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
        touch.tx = 640.f - 138.f;
        touch.ty = 12.f + 64.f + 60.f;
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
        renderFrame(fb.data(), 1280, canvas, as, v, q, h, 6.5f, st);
        save(fb, out + "/pow3.raw");
        q.close(7.f);
        const float back[] = {7.08f, 7.2f, 7.32f};
        for (int i = 0; i < 3; ++i) {
            renderFrame(fb.data(), 1280, canvas, as, v, q, h, back[i], st);
            save(fb, out + "/shrink" + std::to_string(i) + ".raw");
        }
        if (q.visible(7.f + PowerMenu::kShrink + 0.01f)) {
            std::puts("FAIL: the menu stays after closing");
            ++failures;
        }
        // Gone: the darkening and every part cleared, only what changed drawn.
        for (int i = 0; i < 3; ++i)
            renderFrame(fb.data(), 1280, canvas, as, v, q, h, 8.5f + i * 0.02f, st);
        bool clear = true;
        for (auto px : fb)
            clear = clear && px == 0;
        if (!clear) {
            std::puts("FAIL: something stays on the layer after the menu closes");
            ++failures;
        }
    }
    // Ronda 81, parte 3: the menu of holding HOME, a panel from the right.
    {
        VolumeIsland v;
        PowerMenu p;
        HomeMenu h;
        FrameState st;
        std::fill(fb.begin(), fb.end(), 0);
        HomeStatus s;
        s.hour = 10; s.minute = 44; s.weekday = 5; s.day = 18; s.month = 11; s.timeKnown = true;
        s.battery = 87; s.charging = true;
        s.brightnessKnown = true; s.brightness = 0.6f; s.autoBrightness = true;
        s.volumeKnown = true; s.volume = 9; s.volumeMax = 15;
        s.pads = {{0, PadKind::Pro, 3, false, false}, {1, PadKind::Pair, 2, true, false},
                  {2, PadKind::Snes, 4, false, true}, {8, PadKind::Pair, 4, false, false},
                  {3, PadKind::Left, 1, false, false}};
        h.open(1.f, s);
        const float steps[] = {1.03f, 1.08f, 1.15f, 1.4f};
        for (int i = 0; i < 4; ++i) {
            renderFrame(fb.data(), 1280, canvas, as, v, p, h, steps[i], st);
            save(fb, out + "/home" + std::to_string(i) + ".raw");
        }
        if (h.panelX(1.4f) != 1280 - HomeMenu::kWidth) {
            std::puts("FAIL: the panel is not in its place");
            ++failures;
        }
        // Standing still: nothing to draw again.
        renderFrame(fb.data(), 1280, canvas, as, v, p, h, 1.5f, st);
        if (!st.dirty.empty()) {
            std::printf("FAIL: still panel wrote %d parts\n", (int)st.dirty.size());
            ++failures;
        }
        PadInput right;
        right.right = true;
        if (h.input(right, 2.f) != HomeAction::Brightness || std::fabs(h.brightness() - 0.7f) > 0.001f) {
            std::puts("FAIL: brightness right");
            ++failures;
        }
        renderFrame(fb.data(), 1280, canvas, as, v, p, h, 2.02f, st);
        int area = 0;
        for (auto& r : st.dirty) area += r.w * r.h;
        if (area <= 0 || area > 420 * 100) {
            std::printf("FAIL: moving brightness wrote %d pixels\n", area);
            ++failures;
        }
        // The same picture as drawing it all again.
        {
            HomeMenu fresh;
            fresh.open(0.f, s);
            PadInput r2 = right;
            fresh.input(r2, 1.f);
            FrameState st2;
            std::vector<std::uint16_t> fb2(1280 * 720, 0);
            renderFrame(fb2.data(), 1280, canvas, as, v, p, fresh, 1.5f, st2);
            int diff = 0;
            for (int y = 0; y < 720; ++y)
                for (int x = 860; x < 1280; ++x)
                    diff += fb[y * 1280 + x] != fb2[y * 1280 + x];
            if (diff > 0) {
                std::printf("FAIL: partial redraw differs in %d pixels\n", diff);
                ++failures;
            }
        }
        PadInput down;
        down.down = true;
        h.input(down, 2.1f);
        if (h.input(right, 2.2f) != HomeAction::Volume || h.volume() != 10) {
            std::puts("FAIL: volume right");
            ++failures;
        }
        h.input(down, 2.5f);
        renderFrame(fb.data(), 1280, canvas, as, v, p, h, 3.f, st);
        save(fb, out + "/home4.raw"); // on Find
        PadInput a;
        a.a = true;
        if (h.input(a, 3.1f) != HomeAction::FindPads) {
            std::puts("FAIL: Find");
            ++failures;
        }
        // Touch: the brightness bar follows the finger.
        PadInput t;
        t.touchDown = t.touching = true;
        t.tx = 860.f + 16.f + 58.f;
        t.ty = 128.f + 30.f;
        if (h.input(t, 3.5f) != HomeAction::Brightness || std::fabs(h.brightness() - 0.05f) > 0.001f) {
            std::printf("FAIL: touching brightness (%.2f)\n", h.brightness());
            ++failures;
        }
        PadInput drag;
        drag.touching = true;
        drag.tx = 1100.f;
        drag.ty = 400.f;
        if (h.input(drag, 3.55f) != HomeAction::Brightness) {
            std::puts("FAIL: dragging brightness");
            ++failures;
        }
        h.input(PadInput{}, 3.6f);
        HomeStatus later = s;
        later.brightness = 0.6f;
        h.update(later, 3.7f);
        if (std::fabs(h.brightness() - 0.6f) < 0.001f) {
            std::puts("FAIL: the old brightness came back right after moving it");
            ++failures;
        }
        h.update(later, 6.f);
        if (std::fabs(h.brightness() - 0.6f) > 0.001f) {
            std::puts("FAIL: the brightness read later is not shown");
            ++failures;
        }
        // No controllers, English, 12-hour clock.
        Assets en = as;
        en.text = textsFor(false);
        HomeStatus none = s;
        none.pads.clear();
        none.use12Hour = true;
        none.hour = 22;
        none.charging = false;
        none.battery = 12;
        none.autoBrightness = false;
        HomeMenu h2;
        FrameState st2;
        std::vector<std::uint16_t> fb2(1280 * 720, 0);
        h2.open(1.f, none);
        renderFrame(fb2.data(), 1280, canvas, en, v, p, h2, 2.f, st2);
        save(fb2, out + "/home5.raw");
        // Outside the panel closes; then it slides out and leaves nothing.
        PadInput outside;
        outside.touchDown = outside.touching = true;
        outside.tx = 400.f;
        outside.ty = 300.f;
        if (h.input(outside, 7.f) != HomeAction::Close) {
            std::puts("FAIL: touching outside the HOME panel");
            ++failures;
        }
        h.close(7.f);
        renderFrame(fb.data(), 1280, canvas, as, v, p, h, 7.1f, st);
        save(fb, out + "/homeout0.raw");
        for (int i = 0; i < 3; ++i)
            renderFrame(fb.data(), 1280, canvas, as, v, p, h, 8.5f + i * 0.02f, st);
        bool clear = true;
        for (auto px : fb)
            clear = clear && px == 0;
        if (!clear || h.visible(8.5f)) {
            std::puts("FAIL: something stays on the layer after the HOME panel closes");
            ++failures;
        }
    }
    // The block order: a few rectangles give the same bytes as libnx's whole
    // conversion (framebuffer.c, _convertToBlocklinear).
    {
        std::vector<std::uint16_t> lin(1280 * 720);
        for (std::size_t i = 0; i < lin.size(); ++i)
            lin[i] = static_cast<std::uint16_t>(i * 2654435761u >> 7);
        const int fbSize = 2560 * 768;
        std::vector<std::uint8_t> ref(fbSize, 0), mine(fbSize, 0);
        {
            const auto* in = reinterpret_cast<const std::uint8_t*>(lin.data());
            std::uint8_t* outgob = ref.data();
            for (int by = 0; by < 6; ++by)
                for (int bx = 0; bx < 40; ++bx)
                    for (int gy = 0; gy < 16; ++gy) {
                        const int x = bx * 64, y = by * 128 + gy * 8;
                        if (y < 720) {
                            const std::uint8_t* ingob = in + y * 2560 + x;
                            for (int i = 0; i < 32; ++i) {
                                const int yy = ((i >> 1) & 0x06) | (i & 0x01);
                                const int xx = ((i << 3) & 0x10) | ((i << 1) & 0x20);
                                std::memcpy(outgob + i * 16, ingob + yy * 2560 + xx, 16);
                            }
                        }
                        outgob += 512;
                    }
        }
        toBlockLinear(lin.data(), 1280, mine.data(), 1280, 720, 0, 0, 640, 300);
        toBlockLinear(lin.data(), 1280, mine.data(), 1280, 720, 630, 290, 700, 500);
        toBlockLinear(lin.data(), 1280, mine.data(), 1280, 720, 0, 280, 700, 440);
        toBlockLinear(lin.data(), 1280, mine.data(), 1280, 720, 600, 0, 680, 300);
        if (ref != mine) {
            std::puts("FAIL: block order differs from libnx");
            ++failures;
        }
        // A small one touches only its own GOBs.
        std::vector<std::uint8_t> one(fbSize, 0);
        toBlockLinear(lin.data(), 1280, one.data(), 1280, 720, 100, 100, 10, 10);
        int touched = 0;
        for (int i = 0; i < fbSize; i += 512)
            touched += std::any_of(one.begin() + i, one.begin() + i + 512, [](std::uint8_t b) { return b != 0; });
        if (touched != 2) {
            std::printf("FAIL: a 10x10 change wrote %d GOBs\n", touched);
            ++failures;
        }
    }
    std::printf("%s\n", failures ? "FAILED" : "ok");
    return failures ? 1 : 0;
}
