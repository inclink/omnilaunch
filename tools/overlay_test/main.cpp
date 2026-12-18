// Draws the overlay's real frames on the PC (Ronda 80): the volume island and
// the power menu at chosen moments, into the same 16-bit framebuffer the
// console gets. test.sh puts them over a picture and saves PNGs.
#include "ui.hpp"

#include <algorithm>
#include <cmath>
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
    // Ronda 81, parte 2: the menu of holding HOME.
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
        const float steps[] = {1.06f, 1.14f, 1.24f, 1.36f, 1.46f, 1.7f};
        for (int i = 0; i < 6; ++i) {
            renderFrame(fb.data(), 1280, canvas, as, v, p, h, steps[i], st);
            save(fb, out + "/home" + std::to_string(i) + ".raw");
        }
        PadInput right;
        right.right = true;
        if (h.input(right, 2.f) != HomeAction::Brightness || std::fabs(h.brightness() - 0.7f) > 0.001f) {
            std::puts("FAIL: brightness right");
            ++failures;
        }
        PadInput down;
        down.down = true;
        h.input(down, 2.1f);
        if (h.input(right, 2.2f) != HomeAction::Volume || h.volume() != 10) {
            std::puts("FAIL: volume right");
            ++failures;
        }
        renderFrame(fb.data(), 1280, canvas, as, v, p, h, 2.25f, st);
        save(fb, out + "/home6.raw"); // the highlight sliding down
        h.input(down, 2.5f);
        renderFrame(fb.data(), 1280, canvas, as, v, p, h, 3.f, st);
        save(fb, out + "/home7.raw"); // on Find
        PadInput a;
        a.a = true;
        if (h.input(a, 3.1f) != HomeAction::FindPads) {
            std::puts("FAIL: Find");
            ++failures;
        }
        // Touch: the brightness bar follows the finger.
        PadInput t;
        t.touchDown = t.touching = true;
        t.tx = 640.f - 300.f + 16.f + 62.f; // the start of the bar
        t.ty = 12.f + 100.f + 27.f;
        if (h.input(t, 3.5f) != HomeAction::Brightness || std::fabs(h.brightness() - 0.05f) > 0.001f) {
            std::printf("FAIL: touching brightness (%.2f)\n", h.brightness());
            ++failures;
        }
        PadInput drag;
        drag.touching = true;
        drag.tx = 640.f;
        drag.ty = 400.f; // dragging keeps the slider even off the row
        if (h.input(drag, 3.55f) != HomeAction::Brightness) {
            std::puts("FAIL: dragging brightness");
            ++failures;
        }
        h.input(PadInput{}, 3.6f); // lifted
        // The status read again does not undo what the owner just moved.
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
        save(fb2, out + "/home8.raw");
        // Outside the card closes; then it shrinks back and leaves nothing.
        PadInput outside;
        outside.touchDown = outside.touching = true;
        outside.tx = 100.f;
        outside.ty = 650.f;
        if (h.input(outside, 7.f) != HomeAction::Close) {
            std::puts("FAIL: touching outside the HOME menu");
            ++failures;
        }
        h.close(7.f);
        const float back[] = {7.08f, 7.2f};
        for (int i = 0; i < 2; ++i) {
            renderFrame(fb.data(), 1280, canvas, as, v, p, h, back[i], st);
            save(fb, out + "/homeout" + std::to_string(i) + ".raw");
        }
        for (int i = 0; i < 3; ++i)
            renderFrame(fb.data(), 1280, canvas, as, v, p, h, 8.5f + i * 0.02f, st);
        bool clear = true;
        for (auto px : fb)
            clear = clear && px == 0;
        if (!clear || h.visible(8.5f)) {
            std::puts("FAIL: something stays on the layer after the HOME menu closes");
            ++failures;
        }
    }
    std::printf("%s\n", failures ? "FAILED" : "ok");
    return failures ? 1 : 0;
}
