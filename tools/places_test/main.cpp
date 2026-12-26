// The real HomeAudio, HomePlaceMusic and AudioManager with SDL_mixer and no
// speaker: goes in and out of the places of the menu and listens to what
// comes out (which tone, how loud), 100 times a second.
#include "home/HomeAudio.hpp"
#include "core/PrismaFolder.hpp"
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <thread>

static int fails = 0;
#define CHECK(x) do { if (!(x)) { std::printf("!! FAIL %s (line %d)\n", #x, __LINE__); ++fails; } } while (0)
struct Ear { std::mutex m; std::vector<Sint16> mono; } ear;

int main() {
    prisma::prepareFolders();
    CHECK(std::filesystem::exists("sdmc:/Prisma HOME/Musica por apartado/LEEME.txt"));
    AppConfig cfg; cfg.menuTracks = {"sdmc:/Prisma HOME/Musica de fondo/menu.mp3", "sdmc:/Prisma HOME/Musica de fondo/otra.mp3"};
    home::HomeAudio svc;
    {
        nxui::ThreadPool pool(2);
        svc.startClassic(pool, cfg, {});
        svc.waitForLoad();
        svc.started = true;
        CHECK(svc.placeSongCount() == 4);
        svc.audio.setExternalSource([](Sint16* s, int n) { std::lock_guard<std::mutex> lk(ear.m); for (int i = 0; i < n; ++i) ear.mono.push_back(s[i * 2]); });
        svc.audio.setVolume(1.f);
        svc.audio.play();
        // Loudness of the last piece heard, and its tone by zero crossings.
        auto hear = [&](float& level, float& hz) {
            std::lock_guard<std::mutex> lk(ear.m);
            const std::size_t n = std::min<std::size_t>(ear.mono.size(), 4096); double sum = 0; int cross = 0;
            for (std::size_t i = ear.mono.size() - n; i < ear.mono.size(); ++i) { sum += double(ear.mono[i]) * ear.mono[i]; if (i > ear.mono.size() - n && (ear.mono[i] >= 0) != (ear.mono[i - 1] >= 0)) ++cross; }
            level = n ? std::sqrt(sum / n) / 32768.f : 0; hz = n ? cross * 44100.f / 2 / n : 0; };
        float drop = 0, last = -1, level = 0, hz = 0, low = 1;
        // Runs the menu for a while in a place; `drop`: the biggest fall between two pieces.
        auto stay = [&](home::HomeAudio::Places at, float seconds) {
            drop = 0; low = 1;
            for (int i = 0; i < seconds * 60; ++i) {
                svc.setPlace(at);
                svc.update(cfg, {}, true, true);
                std::this_thread::sleep_for(std::chrono::microseconds(16600));
                hear(level, hz);
                if (last >= 0) drop = std::max(drop, last - level);
                low = std::min(low, level); last = level;
            }
            std::printf("%-12s %-10s after %.1f s: %4.0f Hz, level %.2f, lowest %.2f, biggest fall %.2f, at %.1f s\n", at[0] ? at[0] : "-", at[1] ? at[1] : "-", seconds, hz, level, low, drop,
                        svc.audio.trackPositionSeconds());
        };
        const auto near = [&](float want) { return std::fabs(hz - want) < 40; };
        stay({nullptr, nullptr, "Juegos"}, 3.0f);         CHECK(near(300)); const double before = svc.audio.trackPositionSeconds();
        stay({nullptr, "Ajustes", "Juegos"}, 3.0f);       CHECK(near(600)); CHECK(drop < 0.09f); CHECK(low < 0.02f);
        stay({"Mandos", "Ajustes", "Juegos"}, 1.0f);      CHECK(near(600)); CHECK(low > 0.05f); // no song of its own: Settings' goes on
        stay({nullptr, nullptr, "Juegos"}, 3.0f);         CHECK(near(300)); CHECK(drop < 0.09f);
        const double after = svc.audio.trackPositionSeconds(); std::printf("menu song left at %.1f s, now at %.1f s\n", before, after); CHECK(after > before + 1.0 && after < before + 4.0);
        stay({nullptr, nullptr, "PlayStation"}, 0.15f); stay({nullptr, nullptr, "Juegos"}, 1.0f); CHECK(near(300)); CHECK(low > 0.05f); // passing through
        stay({nullptr, nullptr, "PlayStation"}, 3.0f);    CHECK(near(900));
        // In and out before it ends fading: still smooth, still the right one.
        stay({nullptr, "Ajustes", "PlayStation"}, 0.6f); stay({nullptr, nullptr, "PlayStation"}, 1.5f); CHECK(near(900)); CHECK(drop < 0.09f);
        // A file that is no music: the menu's own.
        stay({"Galeria", nullptr, nullptr}, 4.5f);        CHECK(near(300));
        // The menu's list changes while Settings has the mixer.
        stay({nullptr, "Ajustes", nullptr}, 3.0f);
        cfg.menuTracks = {"sdmc:/Prisma HOME/Musica de fondo/otra.mp3"}; svc.reloadMusicTracks(cfg, {});
        CHECK(near(600)); stay({nullptr, nullptr, nullptr}, 3.0f); CHECK(near(450)); CHECK(svc.audio.trackCount() == 1);
        // The owner's song: no place takes it out, wherever one goes.
        stay({nullptr, "Ajustes", nullptr}, 3.0f); CHECK(near(600));
        CHECK(svc.playHomeTrack(0, cfg)); stay({nullptr, "Ajustes", nullptr}, 2.0f); CHECK(near(1500));
        stay({nullptr, nullptr, "PlayStation"}, 2.0f); CHECK(near(1500)); CHECK(low > 0.05f);
        svc.finishUserSession(cfg, {}); stay({nullptr, "Ajustes", nullptr}, 3.0f); CHECK(near(600));
        // Switched off: the menu's everywhere.
        cfg.cards.placeMusic = false; stay({nullptr, "Ajustes", nullptr}, 3.0f); CHECK(near(450));
        svc.audio.setExternalSource({});
        svc.shutdown();
    }
    std::printf(fails ? "FAILED: %d\n" : "all good\n", fails);
    return fails ? 1 : 0;
}
