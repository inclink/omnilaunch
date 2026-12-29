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
        // 3.4: from any second at once, whatever the file: 1700 Hz up to its second 30, 700 from there on.
        for (const std::string name : {"cbr.mp3", "vbr.mp3", "corte.ogg"}) {
            const int at = int(std::find_if(svc.homeTracks.begin(), svc.homeTracks.end(), [&](const auto& t) { return t.path.ends_with(name); }) - svc.homeTracks.begin());
            CHECK(at < int(svc.homeTracks.size()));
            const std::string path = svc.homeTracks[std::size_t(at)].path;
            for (int i = 0; i < 200 && !svc.audio.prepareTrack(path, 33.0); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
            const auto t0 = std::chrono::steady_clock::now();
            CHECK(svc.playHomeTrack(at, cfg, 33.0));
            std::printf("%s from 33 s: the menu waited %.1f ms\n", name.c_str(), std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
            stay({nullptr, nullptr, nullptr}, 1.0f); CHECK(near(700)); CHECK(std::fabs(svc.audio.trackPositionSeconds() - 34.0) < 0.6);
            CHECK(svc.audio.seekTo(26.0)); stay({nullptr, nullptr, nullptr}, 1.0f); CHECK(near(1700)); // back
            CHECK(svc.audio.seekTo(29.0)); stay({nullptr, nullptr, nullptr}, 0.5f); CHECK(near(1700));
            stay({nullptr, nullptr, nullptr}, 1.5f); CHECK(near(700)); // and the change comes when it should
            svc.audio.pause(); CHECK(svc.audio.seekTo(10.0)); CHECK(svc.audio.isPaused()); CHECK(std::fabs(svc.audio.trackPositionSeconds() - 10.0) < 0.1);
            svc.audio.resume(); stay({nullptr, nullptr, nullptr}, 0.6f); CHECK(near(1700));
            svc.audio.setRepeat(true); CHECK(svc.audio.seekTo(58.0)); stay({nullptr, nullptr, nullptr}, 3.2f); // to its end, and whole again
            CHECK(near(1700)); CHECK(svc.audio.trackPositionSeconds() < 3.0); svc.audio.setRepeat(false);
        }
        // 3.4.2: pausing goes down and then stops, going on comes up; the second it was at is kept.
        CHECK(svc.playHomeTrack(0, cfg)); stay({nullptr, nullptr, nullptr}, 1.5f); CHECK(level > 0.2f);
        const auto run = [&](float seconds) { drop = 0; low = 1; last = level; for (int i = 0; i < seconds * 100; ++i) { svc.audio.update(); std::this_thread::sleep_for(std::chrono::milliseconds(10)); hear(level, hz); drop = std::max(drop, last - level); low = std::min(low, level); last = level; } };
        svc.audio.pause(); CHECK(svc.audio.isPaused()); run(0.2f); CHECK(level > 0.02f); std::printf("pausing: %.2f after 0.2 s, biggest fall %.2f\n", level, drop);
        run(0.7f); CHECK(level < 0.01f); CHECK(drop < 0.12f); const double kept = svc.audio.trackPositionSeconds(); run(0.5f); CHECK(std::fabs(svc.audio.trackPositionSeconds() - kept) < 0.01);
        svc.audio.resume(); CHECK(!svc.audio.isPaused()); run(0.25f); CHECK(level < 0.15f); run(0.9f); CHECK(level > 0.2f); CHECK(near(1500)); CHECK(std::fabs(svc.audio.trackPositionSeconds() - kept - 1.15) < 0.3);
        svc.audio.pause(); run(0.15f); svc.audio.resume(); run(0.8f); CHECK(level > 0.2f); CHECK(low > 0.02f); // changed one's mind: it never went silent
        svc.audio.pause(true); run(0.25f); CHECK(level < 0.01f); svc.audio.resume(); run(0.9f);
        svc.audio.pause(); run(0.1f); svc.audio.stop(); run(0.6f); CHECK(svc.playHomeTrack(0, cfg)); run(0.8f); CHECK(level > 0.2f); // stopped halfway: the next one sounds
        svc.audio.comeIn(1.5f); run(0.4f); CHECK(level < 0.08f); run(1.6f); CHECK(level > 0.2f);
        // Asked for and opened by a worker: the one that sounds goes on until then.
        { const auto at = std::find_if(svc.homeTracks.begin(), svc.homeTracks.end(), [](const auto& t) { return t.path.ends_with("cbr.mp3"); });
          svc.playHomeTrackSoon(int(at - svc.homeTracks.begin())); CHECK(svc.audio.currentTrackPath() != at->path); stay({nullptr, nullptr, nullptr}, 1.5f); CHECK(near(1700)); CHECK(svc.audio.currentTrackPath() == at->path); }
        // Paused and left: the menu's own comes up, and the song waits where it was.
        svc.audio.pause(); for (int i = 0; i < 180; ++i) { svc.update(cfg, {}, true, true); std::this_thread::sleep_for(std::chrono::milliseconds(16)); } hear(level, hz); CHECK(near(450)); CHECK(svc.hasParked()); CHECK(level > 0.2f);
        CHECK(svc.unpark(cfg, true)); stay({nullptr, nullptr, nullptr}, 1.2f); CHECK(near(1700)); CHECK(level > 0.2f);
        // A song copied while the menu is open: found by a worker, the music goes on.
        const std::size_t had = svc.homeTracks.size(); std::filesystem::copy_file("sdmc:/Prisma HOME/Musica/mia.mp3", "sdmc:/Prisma HOME/Musica/nueva.mp3");
        svc.refreshLibrary(pool, cfg); stay({nullptr, nullptr, nullptr}, 0.6f); CHECK(svc.homeTracks.size() == had + 1); CHECK(near(1700)); CHECK(low > 0.05f);
        std::filesystem::remove("sdmc:/Prisma HOME/Musica/nueva.mp3"); svc.refreshLibrary(pool, cfg); stay({nullptr, nullptr, nullptr}, 0.6f); CHECK(svc.homeTracks.size() == had); CHECK(near(1700));
        CHECK(svc.playHomeTrack(int(std::find_if(svc.homeTracks.begin(), svc.homeTracks.end(), [](const auto& t) { return t.path.ends_with("corte.ogg"); }) - svc.homeTracks.begin()), cfg));
        // Left playing when a game opened: the next menu has it back.
        CHECK(svc.audio.seekTo(40.0)); svc.saveUserSession(); svc.finishUserSession(cfg, {});
        for (int i = 0; i < 200 && !svc.userSessionReady(true); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
        CHECK(svc.restoreUserSession(cfg)); stay({nullptr, nullptr, nullptr}, 0.6f); CHECK(near(700)); CHECK(svc.audio.trackPositionSeconds() > 40.0);
        svc.finishUserSession(cfg, {}); stay({nullptr, "Ajustes", nullptr}, 3.0f); CHECK(near(600));
        // 4.5: the owner's song is not muted with the menu's; when it ends, silence.
        CHECK(svc.playHomeTrack(int(std::find_if(svc.homeTracks.begin(), svc.homeTracks.end(), [](const auto& t) { return t.path.ends_with("mia.mp3"); }) - svc.homeTracks.begin()), cfg));
        svc.setMusicEnabled(cfg, false); stay({nullptr, nullptr, nullptr}, 0.6f); CHECK(near(1500)); CHECK(svc.queue == home::HomeAudio::Queue::User);
        svc.finishUserSession(cfg, {}); stay({nullptr, nullptr, nullptr}, 0.8f); CHECK(low < 0.01f); CHECK(!svc.audio.isPlaying());
        // Not a song from another folder, though it was chosen before.
        cfg.menuTracks = {"sdmc:/Prisma HOME/Musica/mia.mp3"}; svc.setMusicEnabled(cfg, true); svc.reloadMusicTracks(cfg, {});
        for (const auto& t : svc.audio.tracks()) CHECK(t.path != cfg.menuTracks.front());
        svc.audio.setExternalSource({});
        svc.shutdown();
    }
    std::printf(fails ? "FAILED: %d\n" : "all good\n", fails);
    return fails ? 1 : 0;
}
