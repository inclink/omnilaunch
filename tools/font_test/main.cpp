// The real Font.cpp with the console's image memory (stubs): a long copy on the
// TV with the pictures of the games loaded. See test.sh.
#include <nxui/core/Font.hpp>
#include <nxui/core/Renderer.hpp>
#include <chrono>
#include <cstdio>
#include <memory>
#include <thread>
using namespace nxui;
int main(int, char** v) {
    TTF_Init(); int bad = 0; GpuDevice gpu; Renderer ren; GpuDevice::scale = 1.5f;
    auto pill = std::make_unique<Font>(), small = std::make_unique<Font>(), label = std::make_unique<Font>();
    for (auto* f : {pill.get(), small.get(), label.get()}) if (!f->load(gpu, ren, v[1], f == label.get() ? 24 : 20)) return 1;
    // Covers and icons that stay.
    const std::size_t pictures = std::size_t(std::atoi(v[2])) << 20; GpuDevice::take(pictures);
    const bool words = v[3][0] == 'w'; int missing = 0, slow = 0; std::size_t most = 0;
    // Each step: half a second of a copy, a few frames of it.
    for (int i = 0; i < 1500; ++i) {
        const int pct = i / 15; char speed[32]; std::snprintf(speed, sizeof speed, "%.1f", 20 + (i * 37 % 190) / 10.0);
        const std::string whole = "Copiando " + std::to_string(pct) + "%  ·  " + speed + " MB/s";
        auto show = [&](Font& f) { if (!words) { f.draw(ren, whole, {}, {}); return; } for (std::string w : {std::string("Copiando"), std::to_string(pct) + "%", std::string("·"), std::string(speed), std::string("MB/s")}) f.draw(ren, w, {}, {}); };
        for (int k = 0; k < 6; ++k) { show(*pill); show(*small); label->draw(ren, "Ajustes", {}, {}); GpuDevice::next(); std::this_thread::sleep_for(std::chrono::milliseconds(1)); }
        most = std::max(most, GpuDevice::used);
        // Now and then the owner opens a window with new texts, for half a second.
        if (i % 100 == 99) { int left = 0; for (int k = 0; k < 30; ++k) { left = 0; for (int n = 0; n < 12; ++n) { const std::string t = "Texto nuevo " + std::to_string(i) + " fila " + std::to_string(n); label->draw(ren, t, {}, {}); left += !label->cached(t); } GpuDevice::next(); std::this_thread::sleep_for(std::chrono::milliseconds(17)); if (!left) break; } missing += left; slow += left > 0; }
    }
    std::printf("pictures %zu MB, %s: most %zu MB of 112, refused %d times, windows with texts missing %d, texts missing %d\n", pictures >> 20, words ? "by words" : "whole texts", most >> 20, GpuDevice::refused, slow, missing);
    bad = missing != 0; pill.reset(); small.reset(); label.reset(); TTF_Quit(); return bad;
}
