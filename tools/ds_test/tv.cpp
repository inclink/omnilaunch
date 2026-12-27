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
    for (auto& one : memory) one.resize(256*192*4);
    auto start = [&]() { Prisma::Tv::Start([&](const std::string& s) { std::lock_guard<std::mutex> l(m); printf("%s\n", s.c_str()); fflush(stdout); }); };
    start();
    const int frames = atoi(v[1]) * 60;
    int given = 0; bool watched = false;
    auto next = std::chrono::steady_clock::now();
    for (int f = 0; f < frames; f++)
    {
        next += std::chrono::microseconds(16667);
        std::this_thread::sleep_until(next);
        if (!move && f == frames * 3 / 4) { Prisma::Tv::Stop(); printf("-- closed and opened again\n"); start(); } // it has to find it again
        watched |= Prisma::Tv::Watching();
        const int slot = Prisma::Tv::Begin();
        if (slot < 0) continue;
        const bool still = !move && f > frames / 4 && f < frames / 2;
        unsigned char* p = memory[slot].data();
        for (int y = 0; y < 192; y++) for (int x = 0; x < 256; x++, p += 4)
        {
            const int t = still ? 0 : f;
            p[0] = x; p[1] = y; p[2] = ((x + t) / 16 + y / 16) & 1 ? 220 : 40; p[3] = 255;
            if (move && ((x * 7 + y * 13 + t * 3) & 31) < 6) p[0] ^= 90, p[1] ^= 60; // as heavy as a real game
            if (y < 24 && x < 48) p[0] = 255, p[1] = p[2] = 0; // red: the upper left corner
        }
        given++;
        Prisma::Tv::Submitted(slot, memory[slot].data(), []() { std::this_thread::sleep_for(std::chrono::milliseconds(2)); return true; });
    }
    Prisma::Tv::Stop();
    printf("given %d, watched %d\n", given, watched);
}
