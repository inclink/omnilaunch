// Draws the overlay's real frames on the PC (Ronda 80): the volume island and
// the power menu at chosen moments, into the same 16-bit framebuffer the
// console gets. test.sh puts them over a picture and saves PNGs.
#include "notice_logic.hpp"
#include "ui.hpp"
#include "volume_logic.hpp"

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
    icon("airplane", 30, as.airplane);
    icon("gauge", 30, as.gauge);
    icon("download", 28, as.download);
    icon("music", 28, as.music);
    icon("bell_off", 30, as.bellOff);
    icon("gear", 28, as.gear);
    icon("moon", 28, as.moonTile);
    icon("pad", 32, as.padTile);
    for (int i = 0; i < 4; ++i) icon((std::string("wifi") + char('0' + i)).c_str(), 30, as.wifi[i]);
    icon("wifi_off", 30, as.wifiOff);
    icon("drive", 28, as.drive);
    for (int i = 0; i < 7; ++i) {
        icon((std::string("pads/") + kPadArt[i] + "_body").c_str(), padArtSize(i), as.padBody[i]);
        icon((std::string("pads/") + kPadArt[i] + "_top").c_str(), padArtSize(i), as.padTop[i]);
    }
    Canvas canvas(512 * 340);
    std::vector<std::uint16_t> fb(1280 * 720);
    int failures = 0;
    // Ronda 82: one click is one step, whoever moves the volume.
    {
        // before: ms the console answers before the overlay sees the button;
        // never: the console does not answer at all. Returns the final level.
        auto play = [](int clicks, int answerMs, bool console, int start, int gapMs, int* bounces = nullptr) {
            VolumeButtons b;
            int real = start, known = start;
            for (int ms = 0; ms < clicks * gapMs + 900; ms += 16) {
                bool up = false;
                for (int k = 0; k < clicks; ++k) {
                    const int at = 96 + k * gapMs; // when the overlay first reads it down
                    if (ms >= at && ms < at + 80) up = true;
                    if (console && ms >= at + answerMs && ms < at + answerMs + 16) real = std::min(15, real + 1);
                }
                const bool changed = real != known;
                known = real;
                const auto st = b.step(ms / 1000.f, known, changed, up, false, 15);
                if (st.set >= 0) real = known = st.set;
                if (bounces && st.show && !changed && st.set < 0) ++*bounces;
            }
            return real;
        };
        for (int answer : {-64, -32, -16, 0, 16, 48, 160})
            for (int gap : {160, 400, 900})
                for (int clicks : {1, 2, 5})
                    if (play(clicks, answer, true, 4, gap) != 4 + clicks) {
                        std::printf("FAIL: volume, %d clicks (answer %d ms, every %d ms) -> %d\n", clicks, answer, gap,
                                    play(clicks, answer, true, 4, gap));
                        ++failures;
                    }
        if (play(3, 0, false, 4, 500) != 7) {
            std::puts("FAIL: volume, nobody answers: the overlay has to");
            ++failures;
        }
        int bounces = 0;
        if (play(1, 0, true, 15, 500, &bounces) != 15 || bounces != 1) {
            std::puts("FAIL: volume, at the top the island bounces once");
            ++failures;
        }
    }

    // Ronda 83: when a notice comes.
    {
        BatteryWatch b;
        int said = 0;
        for (int p = 40; p >= 1; --p) said += b.step(p, false) >= 0 ? 1 : 0;
        const bool twice = b.step(1, false) >= 0;
        b.step(2, true);
        const int again = b.step(14, false);
        if (said != 2 || twice || again != 14) { std::puts("FAIL: battery notices"); ++failures; }
        auto pad = [](int slot, PadKind k, int bars = 4) { PadInfo p; p.slot = slot; p.kind = k; p.bars = bars; return p; };
        using E = PadWatch::Event;
        PadWatch w;
        float t = 0.f;
        std::vector<int> got;
        auto play = [&](const std::vector<PadInfo>& l, float secs) {
            for (float end = t + secs; t < end; t += 0.5f)
                if (const auto e = w.step(t, l); e.kind != E::None) got.push_back(static_cast<int>(e.kind) * 10 + e.pad.slot);
        };
        const auto pro = pad(0, PadKind::Pro), joy = pad(1, PadKind::Pair);
        play({pro}, 5.f);                               // there from the start
        play({}, 1.f); play({pro}, 5.f);                // gone for a moment
        play({pad(2, PadKind::Pro)}, 5.f); play({pro}, 5.f); // the game moved it
        const bool silent = got.empty();
        play({pro, joy}, 5.f); play({pro}, 5.f);        // came, left
        play({pad(0, PadKind::Pro, 1)}, 5.f);           // low, once
        play({pad(0, PadKind::Pro, 0)}, 5.f);
        play({pro, pad(8, PadKind::Pair)}, 5.f); play({pro}, 5.f); // on the console
        const bool right = got == std::vector<int>{E::Arrived * 10 + 1, E::Left * 10 + 1, E::Low * 10 + 0};
        got.clear();
        w.forget(); play({}, 1.f); play({pro, joy}, 5.f); // woke up: not news
        if (!silent || !right || !got.empty()) { std::puts("FAIL: controller notices"); ++failures; }
    }
    // A download that ends, one that is cancelled and one between two parts.
    {
        constexpr std::uint64_t G = 1ull << 30;
        // stops at `at` of 10; over a game or in the HOME; still installed?
        auto play = [&](int at, bool inGame, bool installed, bool pause) {
            DownloadWatch w;
            float t = 0.f;
            int said = 0;
            for (int i = 0; i <= at; ++i, t += 1.f) {
                said += w.step(t, 7, true, false, G * i / 10, G, inGame);
                if (pause && i == 5) said += w.step(t += 1.f, 7, false, true, 0, 0, inGame);
            }
            for (int i = 0; i < 6; ++i, t += 1.f) said += w.step(t, 7, false, installed, 0, 0, inGame);
            return said;
        };
        if (play(10, true, true, false) != 1 || play(10, false, true, true) != 1 || play(3, true, true, false) != 1 ||
            play(3, false, true, false) != 0 || play(10, true, false, false) != 0) {
            std::puts("FAIL: download notices");
            ++failures;
        }
        DownloadWatch w; // installed from before: nothing to say
        for (int i = 0; i < 9; ++i) if (w.step(float(i), 7, false, true, 0, 0, true)) { std::puts("FAIL: download, none"); ++failures; }
    }
    // And how they look.
    {
        VolumeIsland v; PowerMenu p; HomeMenu h; FrameState st; NoticeIsland n;
        Notice a; a.icon = Notice::Icon::Battery; a.percent = 15; a.text = as.text.noticeBattery + "  ·  15 %";
        Notice b; b.icon = Notice::Icon::Picture; b.text = as.text.noticeShot; b.picture.w = 96; b.picture.h = 54;
        for (int i = 0; i < 96 * 54; ++i) { const std::uint8_t c[4] = {std::uint8_t(i % 96 * 2), std::uint8_t(i / 96 * 4), 160, 255}; b.picture.px.insert(b.picture.px.end(), c, c + 4); }
        Notice c = b; c.picture = {}; c.text = as.text.noticeVideo;
        Notice d; d.pad = PadKind::Pair; d.body = {0.f, 0.7f, 0.9f, 1.f}; d.bodyR = {1.f, 0.3f, 0.3f, 1.f};
        d.text = as.text.padNames[1] + " " + as.text.noticeArrived + "  ·  J2";
        Notice e; e.text = "Un texto demasiado largo para caber en la isla de los avisos de una sola vez  ·  J1";
        Notice g; g.icon = Notice::Icon::Download; g.text = as.text.noticeDownload + "  ·  Mario Kart 8 Deluxe";
        int k = 0;
        float t = 1.f;
        for (auto* x : {&a, &b, &c, &d, &e, &g}) {
            n.push(*x);
            n.step(t, as, false);
            if (n.visible(t)) { std::puts("FAIL: a notice over something else"); ++failures; }
            n.step(t, as, true);
            // Coming in and going back: the capture button's and HOME's. It is
            // never loose: every frame has it on the edge of the screen.
            if (k == 1 || k == 3)
                for (int i = 0; i < 14; ++i) {
                    namespace bl = switchu::blob;
                    const float at = i < 7 ? 0.05f + i * 0.075f : bl::kIn + NoticeIsland::kHold + (i - 7) * 0.075f;
                    renderFrame(fb.data(), 1280, canvas, as, v, p, h, t + at, st, &n);
                    const int col = k == 1 ? 0 : 1279, in = k == 1 ? 12 : 1267, y = bl::kHeight;
                    const auto black = [&](int x) { return fb[static_cast<std::size_t>(y) * 1280 + x] >> 12 == 15; };
                    if (black(in) && !black(col)) { std::puts("FAIL: a notice came loose from the edge"); ++failures; }
                    save(fb, out + "/drop" + std::to_string(k) + "_" + char('a' + i) + ".raw");
                }
            renderFrame(fb.data(), 1280, canvas, as, v, p, h, t + 1.f, st, &n);
            save(fb, out + "/notice" + std::to_string(k++) + ".raw");
            t += 4.f;
            const bool shown = renderFrame(fb.data(), 1280, canvas, as, v, p, h, t, st, &n);
            if (shown || std::any_of(fb.begin(), fb.end(), [](auto px) { return px != 0; })) { std::puts("FAIL: a notice stays"); ++failures; }
        }
    }

    // 4.1: the same ones from the island at the top, the captures too.
    {
        VolumeIsland v; PowerMenu p; HomeMenu h; FrameState st; NoticeIsland n;
        n.fromTop(true);
        Notice shot; shot.icon = Notice::Icon::Picture; shot.text = as.text.noticeShot; shot.picture.w = 96; shot.picture.h = 54;
        shot.picture.px.assign(96 * 54 * 4, 200);
        Notice pad; pad.pad = PadKind::Pair; pad.body = {0.f, 0.7f, 0.9f, 1.f}; pad.bodyR = {1.f, 0.3f, 0.3f, 1.f}; pad.text = as.text.padNames[1] + " " + as.text.noticeArrived;
        int k = 0;
        float t = 1.f;
        for (auto* x : {&shot, &pad}) {
            std::fill(fb.begin(), fb.end(), 0);
            st.cleared();
            n.push(*x);
            n.step(t, as, true);
            for (const float at : {0.12f, 0.4f, 1.2f, 3.5f}) renderFrame(fb.data(), 1280, canvas, as, v, p, h, t + at, st, &n), at == 1.2f ? save(fb, out + "/top" + std::to_string(k++) + ".raw") : void();
            renderFrame(fb.data(), 1280, canvas, as, v, p, h, t + 1.2f, st, &n);
            for (int y = 100; y < 720; ++y) for (int px = 0; px < 1280; ++px) if (fb[static_cast<std::size_t>(y) * 1280 + px]) { std::puts("FAIL: a top notice is drawn elsewhere"); ++failures; y = 720; break; }
            t += 5.f;
            if (renderFrame(fb.data(), 1280, canvas, as, v, p, h, t, st, &n) || std::any_of(fb.begin(), fb.end(), [](auto c) { return c != 0; })) { std::puts("FAIL: a top notice stays"); ++failures; }
        }
    }
    if (bandOf(1) != "2.4 GHz" || bandOf(14) != "2.4 GHz" || bandOf(36) != "5 GHz" || bandOf(165) != "5 GHz" || !bandOf(0).empty()) { std::puts("FAIL: bands"); ++failures; }

    // 2.5: captures one after another. Each is shown at once, in the same drop.
    {
        ShotWatch w;
        std::vector<int> got;
        const auto at = [&](float now, bool isNew) { if (const int s = w.step(0, isNew, now)) got.push_back(s); };
        at(0.f, false); w.message(0, 1.f); at(1.05f, false); at(1.10f, true); // its picture a moment later
        at(2.f, true); w.message(0, 2.1f); at(3.f, false);                    // and before the message
        at(3.1f, true); at(3.6f, true); w.message(0, 3.7f); at(5.f, false);   // two in a row
        w.message(0, 6.f); at(6.5f, false); at(6.75f, false); at(8.f, false); // it never comes
        if (got != std::vector<int>{1, 1, 1, 1, 2}) { std::puts("FAIL: captures said"); ++failures; }

        VolumeIsland v; PowerMenu p; HomeMenu h; FrameState st; NoticeIsland n;
        const auto shot = [&](std::uint8_t r) {
            Notice b; b.icon = Notice::Icon::Picture; b.text = as.text.noticeShot; b.picture.w = 96; b.picture.h = 54;
            for (int i = 0; i < 96 * 54; ++i) { const std::uint8_t c[4] = {r, 40, 200, 255}; b.picture.px.insert(b.picture.px.end(), c, c + 4); }
            return b;
        };
        const auto red = [&] { // of the middle of the picture shown
            const int x = int(switchu::blob::gapOf(switchu::blob::kSize)) + 22 + 39;
            return int(fb[std::size_t(switchu::blob::kHeight) * 1280 + x] & 15);
        };
        namespace bl = switchu::blob;
        for (const float when : {0.3f, 1.5f, bl::kIn + NoticeIsland::kHold + 0.2f}) {
            n.drop();
            n.push(shot(0)); n.step(10.f, as, true);
            n.push(shot(120)); n.push(shot(255)); n.step(10.f + when, as, true); // the last one
            if (n.waiting() || !n.visible(10.f + when)) { std::puts("FAIL: a capture waits"); ++failures; }
            renderFrame(fb.data(), 1280, canvas, as, v, p, h, 10.f + when + 0.1f, st, &n);
            save(fb, out + "/capture_again" + std::to_string(int(when * 10)) + ".raw");
            renderFrame(fb.data(), 1280, canvas, as, v, p, h, 10.f + when + 1.f, st, &n);
            if (red() != 15 || !n.visible(10.f + when + NoticeIsland::kHold)) { std::printf("FAIL: the new capture (%d)\n", red()); ++failures; }
            if (n.visible(10.f + when + 5.f)) { std::puts("FAIL: a capture stays"); ++failures; }
        }
        // Another notice makes way for it, and one that waits does not come first.
        n.drop();
        Notice a; a.icon = Notice::Icon::Battery; a.percent = 15; a.text = "15 %";
        n.push(a); n.step(20.f, as, true);
        n.push(a); n.push(shot(255));
        float t = 21.f;
        for (; t < 25.f && n.visible(t); t += 0.016f) n.step(t, as, true);
        n.step(t, as, true);
        renderFrame(fb.data(), 1280, canvas, as, v, p, h, t + 1.f, st, &n);
        if (t > 21.8f || red() != 15 || !n.waiting()) { std::printf("FAIL: a notice did not make way (%.2f %d)\n", t, red()); ++failures; }
        n.drop();
        renderFrame(fb.data(), 1280, canvas, as, v, p, h, 40.f, st, &n);
    }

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
        s.net = {NetInfo::Kind::Wifi, 3, "Casa", "5 GHz"};
        const Color black{0.18f, 0.18f, 0.18f, 1.f}, blue{0.04f, 0.71f, 0.90f, 1.f}, red{1.f, 0.24f, 0.16f, 1.f}, grey{0.78f, 0.78f, 0.78f, 1.f};
        s.pads = {{0, PadKind::Pro, 3, false, false, black, black}, {1, PadKind::Pair, 2, true, false, blue, red},
                  {2, PadKind::Snes, 4, false, true, grey, grey}, {8, PadKind::Pair, 4, false, false, black, black},
                  {3, PadKind::Left, 1, false, false, blue, blue}};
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
        // 2.6: the tiles are over the sliders. Down from the last one stays.
        PadInput up;
        up.up = true;
        h.input(down, 2.25f);
        if (h.selected() != HomeMenu::kVolume) { std::puts("FAIL: under volume there is nothing"); ++failures; }
        h.input(up, 2.26f); h.input(up, 2.27f);
        if (h.selected() != HomeMenu::kTile0 + 4) { std::puts("FAIL: up from brightness is not the last row"); ++failures; }
        h.input(up, 2.3f);
        if (h.selected() != HomeMenu::kTile0) {
            std::puts("FAIL: the first row of tiles");
            ++failures;
        }
        PadInput a0;
        a0.a = true;
        if (h.input(a0, 2.32f) != HomeAction::Tile || h.lastTile() != HomeTile::Airplane || !h.tileOn(HomeTile::Airplane)) {
            std::puts("FAIL: A on the airplane tile");
            ++failures;
        }
        // main.cpp puts back what the console says.
        h.setTileOn(HomeTile::Airplane, false);
        h.setTileOn(HomeTile::Airplane, true);
        if (!h.tileOn(HomeTile::Airplane) || !homeTileSwitch(HomeTile::Receive)) {
            std::puts("FAIL: setTileOn, or Recibir is not a switch");
            ++failures;
        }
        h.input(right, 2.34f);
        h.input(down, 2.36f); // second column, second row = Música
        h.input(PadInput{.left = true}, 2.37f);
        if (h.selectedTile() != HomeTile::Receive || h.input(a0, 2.38f) != HomeAction::Tile || !h.tileOn(HomeTile::Receive) || !h.isOpen()) {
            std::puts("FAIL: Recibir turns on and the panel stays");
            ++failures;
        }
        renderFrame(fb.data(), 1280, canvas, as, v, p, h, 2.4f, st);
        save(fb, out + "/home6.raw"); // tiles, two on, focus on Vibración
        {
            // Drawn only in parts: the same as drawing it all again.
            HomeMenu whole = h;
            FrameState fresh;
            std::vector<std::uint16_t> fbw(1280 * 720, 0);
            renderFrame(fbw.data(), 1280, canvas, as, v, p, whole, 2.4f, fresh);
            int diff = 0;
            for (int y = 0; y < 720; ++y)
                for (int x = 860; x < 1280; ++x)
                    diff += fb[y * 1280 + x] != fbw[y * 1280 + x];
            if (diff > 0) {
                std::printf("FAIL: tiles drawn in parts differ in %d pixels\n", diff);
                ++failures;
            }
        }
        h.input(down, 2.5f);
        if (h.selected() != HomeMenu::kBright) {
            std::puts("FAIL: down from the last row is not brightness");
            ++failures;
        }
        // The first row is the same in a game and in the HOME.
        for (int i = 0; i < kTilesAcross; ++i)
            if (homeTiles(true)[static_cast<std::size_t>(i)] != homeTiles(false)[static_cast<std::size_t>(i)]) {
                std::puts("FAIL: the first row differs in a game");
                ++failures;
            }
        // Touch: the brightness bar follows the finger.
        PadInput t;
        t.touchDown = t.touching = true;
        t.tx = 860.f + 16.f + 58.f;
        t.ty = 300.f + 25.f;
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
        // Touching a tile: Sleep (first row, last column) is not a switch.
        {
            HomeMenu tm;
            tm.open(0.f, s);
            PadInput tt;
            tt.touchDown = tt.touching = true;
            tt.tx = 1280.f - 16.f - 40.f; // the fourth
            tt.ty = 110.f + 30.f;
            // 4.2: the first time only darkens the screen; the second one sleeps.
            const auto expect = [&](bool ok, const char* what) { if (!ok) { std::printf("FAIL: sleep: %s\n", what); ++failures; } };
            FrameState ss;
            std::vector<std::uint16_t> fs(1280 * 720, 0);
            expect(tm.input(tt, 1.f) == HomeAction::None && tm.asksSleep() && tm.isOpen(), "the first touch asks");
            expect(tm.dim(1.5f) > 0.8f && tm.dim(1.02f) < 0.6f, "it darkens little by little");
            renderFrame(fs.data(), 1280, canvas, as, v, p, tm, 1.5f, ss);
            save(fs, out + "/sleep.raw");
            expect(tm.input(tt, 1.6f) == HomeAction::Tile && tm.lastTile() == HomeTile::Sleep && !tm.tileOn(HomeTile::Sleep), "the second one sleeps");
            const PadInput a{.a = true}, b{.b = true}, left{.left = true};
            HomeMenu q;
            q.open(0.f, s);
            q.input(PadInput{.up = true}, 1.f);
            q.input(PadInput{.up = true}, 1.1f);
            for (int i = 0; i < 3; ++i) q.input(PadInput{.right = true}, 1.2f);
            expect(q.selectedTile() == HomeTile::Sleep && q.input(a, 2.f) == HomeAction::None && q.asksSleep(), "A asks");
            expect(q.input(b, 2.2f) == HomeAction::None && !q.asksSleep() && q.isOpen(), "B only takes it back");
            q.input(a, 3.f);
            expect(q.input(left, 3.1f) == HomeAction::None && !q.asksSleep() && q.selectedTile() == HomeTile::Sleep, "moving takes it back");
            q.input(a, 4.f);
            q.input(PadInput{}, 4.f + HomeMenu::kSleepWait + 0.1f);
            expect(!q.asksSleep() && q.input(a, 9.f) == HomeAction::None, "it forgets by itself");
            expect(q.input(a, 9.2f) == HomeAction::Tile, "A again sleeps");
            HomeMenu w;
            w.open(0.f, s);
            FrameState sw;
            w.input(tt, 1.f); renderFrame(fs.data(), 1280, canvas, as, v, p, w, 1.5f, sw);
            w.input(b, 1.6f); renderFrame(fs.data(), 1280, canvas, as, v, p, w, 1.7f, sw); renderFrame(fs.data(), 1280, canvas, as, v, p, w, 2.1f, sw);
            HomeMenu clean = w;
            FrameState sc;
            std::vector<std::uint16_t> fc(1280 * 720, 0);
            renderFrame(fc.data(), 1280, canvas, as, v, p, clean, 2.1f, sc);
            expect(fs == fc, "nothing of it is left on the screen");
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
        none.net = {NetInfo::Kind::None, 0, "", ""};
        none.autoBrightness = false;
        HomeMenu h2;
        FrameState st2;
        std::vector<std::uint16_t> fb2(1280 * 720, 0);
        h2.open(1.f, none);
        renderFrame(fb2.data(), 1280, canvas, en, v, p, h2, 2.f, st2);
        save(fb2, out + "/home5.raw");
        // Seven controllers in the HOME: five and "+2".
        {
            HomeStatus many = s;
            many.pads = {{0, PadKind::Pro, 3, false, false}, {1, PadKind::Pair, 2, true, false}, {2, PadKind::Snes, 4, false, true},
                         {3, PadKind::Left, 1, false, false}, {4, PadKind::Right, 2, false, false}, {5, PadKind::N64, 4, false, true},
                         {8, PadKind::Pair, 4, false, false}};
            HomeMenu h3;
            FrameState st3;
            std::vector<std::uint16_t> fb3(1280 * 720, 0);
            h3.open(1.f, many);
            renderFrame(fb3.data(), 1280, canvas, as, v, p, h3, 2.f, st3);
            save(fb3, out + "/home7.raw");
        }
        // 4.6: with an external storage, Eject has a row under the tiles.
        for (int game = 0; game < 2; ++game) {
            HomeStatus d = s;
            HomeMenu e;
            FrameState se;
            std::vector<std::uint16_t> fe(1280 * 720, 0), whole(1280 * 720, 0);
            const auto expect = [&](bool ok, const char* what) { if (!ok) { std::printf("FAIL: eject: %s\n", what); ++failures; } };
            const PadInput up{.up = true}, dn{.down = true}, a{.a = true}, side{.right = true};
            e.open(0.f, d, game == 1);
            renderFrame(fe.data(), 1280, canvas, as, v, p, e, 1.f, se);
            d.drive = Drive::Here; // plugged in with the panel open
            e.update(d, 1.1f);
            e.input(up, 1.2f);
            expect(e.selectedTile() == HomeTile::Eject, "up from the brightness");
            e.input(side, 1.3f);
            expect(e.selectedTile() == HomeTile::Eject, "it is alone in its row");
            expect(e.input(a, 1.4f) == HomeAction::Tile && e.lastTile() == HomeTile::Eject && e.isOpen(), "A ejects and the panel stays");
            renderFrame(fe.data(), 1280, canvas, as, v, p, e, 1.5f, se);
            save(fe, out + "/eject" + std::to_string(game) + ".raw");
            e.input(up, 1.6f);
            expect(e.selected() == HomeMenu::kTile0 + (game ? 0 : 4), "up goes to the last row");
            e.input(dn, 1.7f);
            expect(e.selectedTile() == HomeTile::Eject, "and down comes back");
            d.drive = Drive::Ejected;
            e.update(d, 1.8f);
            renderFrame(fe.data(), 1280, canvas, as, v, p, e, 1.9f, se);
            save(fe, out + "/ejected" + std::to_string(game) + ".raw");
            d.drive = Drive::None;
            e.update(d, 2.f);
            expect(e.selected() == HomeMenu::kTile0 + (game ? 0 : 4), "without it, the focus is on a tile that is there");
            renderFrame(fe.data(), 1280, canvas, as, v, p, e, 2.1f, se);
            HomeMenu f2;
            FrameState sf;
            f2.open(0.f, d, game == 1);
            f2.input(up, 1.f);
            renderFrame(whole.data(), 1280, canvas, as, v, p, f2, 1.1f, sf);
            expect(fe == whole, "it leaves nothing behind");
        }
        // 2.9: one controller alone, both sliders full, in the HOME and in a game.
        for (int game = 0; game < 2; ++game) {
            HomeStatus one = s;
            one.pads = {{0, PadKind::Pro, 3, false, false}, {8, PadKind::Pair, 4, false, false}};
            one.brightness = 1.f;
            one.net = {NetInfo::Kind::Wifi, game + 1, "Una red con el nombre muy largo", "2.4 GHz"};
            one.volume = one.volumeMax;
            HomeMenu h4;
            FrameState st4;
            std::vector<std::uint16_t> fb4(1280 * 720, 0);
            h4.open(1.f, one, game == 1);
            renderFrame(fb4.data(), 1280, canvas, as, v, p, h4, 2.f, st4);
            save(fb4, out + "/one" + std::to_string(game) + ".raw");
        }
        // Ronda 82: over a game nothing leaves it, and Boost has its page.
        {
            for (HomeTile k : homeTiles(true))
                if (k == HomeTile::Receive || k == HomeTile::Music || k == HomeTile::Settings || k == HomeTile::Pads) {
                    std::puts("FAIL: a tile that leaves the game");
                    ++failures;
                }
            HomeMenu g;
            FrameState sg;
            std::vector<std::uint16_t> fg(1280 * 720, 0);
            g.open(1.f, s, true);
            BoostState b;
            b.gpuMax = boostGpuLimit(false, false, true);
            g.setBoost(b);
            renderFrame(fg.data(), 1280, canvas, as, v, p, g, 2.f, sg);
            save(fg, out + "/game0.raw");
            PadInput no, x;
            x.x = true;
            float at = 2.f;
            auto press = [&](const PadInput& in) { at += 0.1f; return g.input(in, at); };
            press(PadInput{.up = true}); press(right);
            if (g.selectedTile() != HomeTile::Boost) { std::puts("FAIL: Boost is not second"); ++failures; }
            const std::uint32_t cpu[5] = {1224000000u, 1581000000u, 1785000000u, 1020000000u, 1224000000u};
            const std::uint32_t gpu[5] = {460800000u, 537600000u, 614400000u, 307200000u, 460800000u};
            for (int i = 0; i < 5; ++i) {
                const bool ok = press(a0) == HomeAction::Boost && g.boost().level == (i + 1) % 4 &&
                                kCpuHz[boostCpuStep(g.boost())] == cpu[i] && kGpuHz[boostGpuStep(g.boost())] == gpu[i];
                if (!ok) { std::printf("FAIL: Boost press %d\n", i + 1); ++failures; }
                if (i == 1) {
                    renderFrame(fg.data(), 1280, canvas, as, v, p, g, at + 1.f, sg);
                    save(fg, out + "/game1.raw");
                }
            }
            // Its page: from Suave, the graphics up to the limit and no more.
            press(x);
            if (!g.boostPage()) { std::puts("FAIL: X on Boost"); ++failures; }
            press(down);
            for (int i = 0; i < 9; ++i) press(right);
            if (g.boost().level != 4 || kGpuHz[boostGpuStep(g.boost())] != 614400000u || kCpuHz[boostCpuStep(g.boost())] != 1224000000u) {
                std::puts("FAIL: graphics by hand on battery");
                ++failures;
            }
            renderFrame(fg.data(), 1280, canvas, as, v, p, g, at + 1.f, sg);
            save(fg, out + "/boost0.raw");
            // RAM, and the button: off, then back to what it was.
            press(down); press(right); press(PadInput{.left = true});
            if (kMemHz[boostMemStep(g.boost())] != 1331200000u) { std::puts("FAIL: RAM"); ++failures; }
            press(right);
            const BoostState had = g.boost();
            press(down);
            if (press(a0) != HomeAction::Boost || g.boost().on()) { std::puts("FAIL: Boost off from its page"); ++failures; }
            renderFrame(fg.data(), 1280, canvas, as, v, p, g, at + 1.f, sg);
            save(fg, out + "/boost2.raw");
            if (press(a0) != HomeAction::Boost || !(g.boost() == had)) { std::puts("FAIL: Boost does not come back"); ++failures; }
            press(PadInput{.up = true}); press(PadInput{.up = true});
            // The first model, on battery: never over 460, whatever was chosen.
            for (int level = 1; level <= 4; ++level) {
                BoostState old;
                old.level = level; old.cpu = 7; old.gpu = 6; old.gpuMax = boostGpuLimit(false, false, false);
                if (kGpuHz[boostGpuStep(old)] > 460800000u) { std::puts("FAIL: first model over 460"); ++failures; }
                old.gpuMax = boostGpuLimit(false, false, true);
                if (kGpuHz[boostGpuStep(old)] > 614400000u) { std::puts("FAIL: battery over 614"); ++failures; }
            }
            // The dock: the graphics slider rests, and by hand stays by hand.
            BoostState d = g.boost();
            d.docked = d.charging = true; d.gpuMax = kGpu768;
            g.setBoost(d);
            if (press(right) != HomeAction::None) { std::puts("FAIL: graphics moved in the dock"); ++failures; }
            renderFrame(fg.data(), 1280, canvas, as, v, p, g, at + 1.f, sg);
            save(fg, out + "/boost1.raw");
            PadInput bb;
            bb.b = true;
            if (press(bb) != HomeAction::None || g.boostPage()) { std::puts("FAIL: B leaves Boost's page"); ++failures; }
            // A finger: a tap is the next level, holding opens the page.
            PadInput f;
            f.touchDown = f.touching = true;
            f.tx = 1020.f; f.ty = 150.f;
            press(f);
            if (press(no) != HomeAction::Boost || g.boost().level != 0) { std::puts("FAIL: tapping Boost"); ++failures; }
            press(f);
            f.touchDown = false;
            at += 0.6f;
            press(f);
            if (!g.boostPage()) { std::puts("FAIL: holding Boost"); ++failures; }
            press(no);
            // Closing: the darkening goes down one step at a time, never up.
            g.close(at + 1.f);
            int last = 6, seen = 1;
            for (int i = 0; i <= 16; ++i) {
                renderFrame(fg.data(), 1280, canvas, as, v, p, g, at + 1.f + i / 60.f, sg);
                const int d4 = fg[0] >> 12;
                if (d4 > last || last - d4 > 1) { std::printf("FAIL: the darkening jumps %d -> %d\n", last, d4); ++failures; }
                seen += d4 != last;
                last = d4;
            }
            if (last != 0 || seen != 7) { std::printf("FAIL: darkening ends at %d in %d steps\n", last, seen); ++failures; }
        }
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
