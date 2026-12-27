// The flakes on the PC (3.4), for flakes.py: set, frames. Prints a line of numbers, then the spots of the last frame.
#include "cards/Ps3Wave.hpp"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
int main(int, char** v) {
    using S = ps3::Set; const std::string s = v[1];
    const ps3::Params p = ps3::paramsOf(s == "yoake" ? S::Dawn : s == "day" ? S::Day : s == "higure" ? S::Dusk : s == "night" ? S::Night : s == "music" ? S::Music : S::Base);
    ps3::Wave w; ps3::Flakes f; const std::vector<ps3::Flakes::Spot>* all = nullptr;
    std::size_t most = 0; const auto t0 = std::chrono::steady_clock::now(); const int n = std::atoi(v[2]);
    for (int i = 0; i < n; ++i) {
        const auto before = w.control(); w.update(p, 1 / 60.f, 16 / 9.f);
        f.update(p, w.control().data(), before.data(), 1 / 60.f, 16 / 9.f);
        all = &f.spots(p, 16 / 9.f); most = std::max(most, all->size());
    }
    std::fprintf(stderr, "%s: alive %d, seen %zu, most %zu, %.2f ms a frame\n", v[1], f.alive(), all->size(), most, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / n);
    std::fwrite(all->data(), sizeof((*all)[0]), all->size(), stdout);
}
