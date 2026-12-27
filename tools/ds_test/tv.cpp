// The console's side of the TV (PrismaTv.cpp), with a made up picture: tv.sh.
//   tv <seconds> <move>   prints what happened; keeps still in the middle and
//   closes near the end, unless it is told to move all the time
#include "PrismaTv.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
int main(int c, char** v)
{
    const bool move = c > 2;
    std::mutex m;
    std::vector<unsigned char> memory[Prisma::Tv::Slots];
    for (auto& one : memory) one.resize(2 * Prisma::Tv::Bytes);
    auto start = [&]() { Prisma::Tv::Start([&](const std::string& s) { std::lock_guard<std::mutex> l(m); printf("%s", s.c_str()); fflush(stdout); }); };
    start();
    const int frames = atoi(v[1]) * 60;
    int given = 0; bool watched = false;
    auto next = std::chrono::steady_clock::now();
    for (int f = 0; f < frames; f++)
    {
        next += std::chrono::microseconds(16667);
        std::this_thread::sleep_until(next);
        if (!move && f == frames * 3 / 4) { Prisma::Tv::Stop(); printf("-- closed and opened again\n"); start(); } // it has to find it again
        watched |= Prisma::Tv::Shown() != 0;
        // PAUSE=6,9: its menu is open between those seconds
        static int from = -1, to = -1, open = getenv("PAUSE") ? sscanf(getenv("PAUSE"), "%d,%d", &from, &to) : 0; (void)open;
        const bool paused = f >= from * 60 && f < to * 60 && from >= 0;
        Prisma::Tv::Paused(paused);
        static bool told = false;
        if (paused != told) { told = paused; std::lock_guard<std::mutex> l(m); printf(paused ? "PAUSED\n" : "PLAYING\n"); fflush(stdout); }
        if (paused) continue;
        // What Prisma.cpp does each frame, with the console out of the dock.
        static int shows[2] = {0, 0}, was = -1;
        static bool down = false;
        for (int kind = 0; kind < 2; kind++) { shows[kind] ^= Prisma::Tv::TakeSwap(kind); Prisma::Tv::Show(kind, shows[kind]); }
        if (Prisma::Tv::Shown() != was) { was = Prisma::Tv::Shown(); std::lock_guard<std::mutex> l(m); printf("away: %d (TV %d, phone %d)\n", was, Prisma::Tv::Viewers(0), Prisma::Tv::Viewers(1)); fflush(stdout); }
        int fx, fy;
        const bool now = Prisma::Tv::Finger(fx, fy);
        static int long_ = 0; static int px = -1, py = -1;
        if (now != down || (now && (fx != px || fy != py))) { std::lock_guard<std::mutex> l(m); if (now) printf("finger %d,%d\n", fx, fy); else printf("up after %d frames\n", long_); fflush(stdout); }
        long_ = now ? long_ + 1 : 0; down = now; px = fx; py = fy;
        int screens = 0;
        const int slot = Prisma::Tv::Begin(screens);
        if (slot < 0) continue;
        const bool still = !move && f > frames / 4 && f < frames / 2;
        unsigned char* p = memory[slot].data();
        for (int screen = 0; screen < 2; screen++)
        {
            if (!(screens >> screen & 1)) continue;
            for (int y = 0; y < 192; y++) for (int x = 0; x < 256; x++, p += 4)
            {
                const int t = still ? 0 : f;
                p[0] = x; p[1] = y; p[2] = ((x + t) / 16 + y / 16) & 1 ? 220 : 40; p[3] = 255;
                if (screen) p[0] = 20, p[1] = (x / 32 + y / 32) & 1 ? 200 : 90, p[2] = 60;           // green: the touch one
                if (move && ((x * 7 + y * 13 + t * 3) & 31) < 6) p[0] ^= 90, p[1] ^= 60; // as heavy as a real game
                if (y < 24 && x < 48) p[0] = 255, p[1] = p[2] = 0; // red: the upper left corner
            }
        }
        given++;
        Prisma::Tv::Submitted(slot, memory[slot].data(), []() { std::this_thread::sleep_for(std::chrono::milliseconds(2)); return true; });
    }
    Prisma::Tv::Stop();
    printf("given %d, watched %d\n", given, watched);
}
