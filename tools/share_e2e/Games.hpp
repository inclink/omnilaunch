#pragma once
// A game made of two files, for tools/share_e2e/test.sh: the real module with
// this in place of ncm. "game0" and "game1" in the console's folder.
#include "Files.hpp"
#include <switch.h>
namespace share {
class GameSource : public Source {
public:
    Result rc = 0;
    Reason look(std::uint64_t t, Parts& p) { p = {}; title = t; p.here = p.can = unsigned(access("solo", F_OK) == 0 ? 1 : 3); p.bytes[0] = 5; p.bytes[1] = 6; return nullptr; }
    std::uint64_t title = 0;
    Reason build(unsigned mask, Manifest& m) {
        m.type = JobType::Game; m.title = title; MetaItem i; i.blob = {1, 2, 3};
        for (int n = 0; n < int(mask == 1 ? 1 : 2); ++n) { FILE* f = fopen(name(n).c_str(), "rb"); if (!f) return "nogame"; fseek(f, 0, SEEK_END); Stream s; s.size = std::uint64_t(ftell(f)); fclose(f); m.streams.push_back(s); i.streams.push_back(std::uint32_t(n)); }
        m.metas.push_back(i); return nullptr;
    }
    static std::string name(int n) { return "game" + std::to_string(n); }
    Reason read(std::uint32_t s, std::uint64_t off, std::uint8_t* b, std::size_t n) override { FILE* f = fopen(name(int(s)).c_str(), "rb"); fseek(f, long(off), SEEK_SET); bool ok = fread(b, 1, n, f) == n; fclose(f); plat::sleepMs(4); return ok ? nullptr : "read"; }
};
class GameSink : public Sink {
public:
    Result rc = 0; Manifest m; FILE* f = nullptr;
    explicit GameSink(Journal&) {}
    ~GameSink() override { if (f) fclose(f); }
    Reason look(const Manifest& x, std::uint64_t need[2], std::uint64_t room[2]) { m = x; need[0] = need[1] = x.bytes(); room[0] = room[1] = 1ull << 40; return nullptr; }
    void begin(int) {}
    Reason open(std::uint32_t s, bool&) override { f = fopen(("part" + std::to_string(s)).c_str(), "wb"); return nullptr; }
    Reason write(std::uint32_t, std::uint64_t, const std::uint8_t* b, std::size_t n) override { return fwrite(b, 1, n, f) == n ? nullptr : "write"; }
    Reason close(std::uint32_t) override { fclose(f); f = nullptr; return nullptr; }
    Reason finish() { for (int n = 0; n < int(m.firstPicture()); ++n) rename(("part" + std::to_string(n)).c_str(), GameSource::name(n).c_str()); return nullptr; }
};
inline Parts partsOf(const Manifest& m) { Parts p; p.here = p.can = m.firstPicture() == 1 ? 1 : 3; return p; }
inline void dropPlaceholder(int, const std::uint8_t*) {}
}
