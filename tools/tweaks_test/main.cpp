// core/Tweaks with the whole list, and with Atmosphère's own reader of these files.
#include "core/Tweaks.hpp"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <set>
namespace fs = std::filesystem;
static int g_bad = 0;
#define CHECK(x) do { if (!(x)) { ++g_bad; std::printf("!! line %d %s  (%s)\n", __LINE__, #x, g_at.c_str()); } } while (0)
static std::string g_at;
static std::string slurp(const fs::path& p) { std::ifstream f(p, std::ios::binary); return {std::istreambuf_iterator<char>(f), {}}; }

// As ParseCheats does it (dmnt_cheat_api.cpp): how many entries, or -1 if it refuses the file.
static int atmosphere(const std::string& s) {
    int entries = 0, words = 0, now = 0; bool open = false, master = false;
    for (std::size_t i = 0; i < s.size();) {
        if (std::isspace(static_cast<unsigned char>(s[i]))) ++i;
        else if (s[i] == '[' || s[i] == '{') {
            const auto j = s.find(s[i] == '[' ? ']' : '}', i);
            if (j == std::string::npos || (open && now == 0) || j - i - 1 >= 64) return -1;
            if (s[i] == '{') { if (master) return -1; master = true; } else if (++entries > 127) return -1;
            open = true; now = 0; i = j + 1;
        } else if (std::isxdigit(static_cast<unsigned char>(s[i]))) {
            if (!open || ++now > 0x100) return -1;
            for (int k = 0; k < 8; ++k) if (i + k >= s.size() || !std::isxdigit(static_cast<unsigned char>(s[i + k]))) return -1;
            ++words; i += 8;
        } else return -1;
    }
    return words > 0x400 ? -1 : entries;
}

int main(int argc, char** argv) {
    const fs::path list = argv[1];
    const bool tell = argc > 2;
    const auto index = tweaks::readIndex(slurp(list / "GAMES.md"));
    std::size_t builds = 0, known = 0, missing = 0;
    for (const auto& [id, t] : index)
        for (const auto& b : t.builds) {
            ++builds; known += !b.versions.empty();
            missing += !fs::exists(list / "titles" / t.id / "cheats" / (b.id + ".txt"));
            for (auto v : b.versions) { g_at = t.id; CHECK(!tweaks::buildFor(t, v).empty()); }
        }
    std::printf("%zu games, %zu builds, %zu with their version, %zu links to nothing\n", index.size(), builds, known, missing);
    CHECK(index.size() > 500 && missing == 0 && tweaks::readIndex("nothing").empty());

    // The graphics packs that travel with Prisma HOME: each one reads, says the same in
    // its file as in the table, goes next to the codes and lets go of what undoes it.
    std::size_t packs = 0, held = 0;
    {
        const std::string table = slurp("romfs/data/patches.tsv");
        std::set<std::uint64_t> titles;
        std::size_t lines = 0;
        for (std::size_t at = 0; (at = table.find('\n', at)) != std::string::npos && at + 17 < table.size(); ++at)
            if (table[at + 17] == '\t') { ++lines; titles.insert(std::strtoull(table.substr(at + 1, 16).c_str(), nullptr, 16)); }
        for (const auto id : titles)
            for (const auto& p : tweaks::readPacks(table, id)) {
                ++packs; g_at = p.build;
                const std::string ips = tweaks::ipsOf(p);
                CHECK(ips.rfind("IPS32", 0) == 0 && ips.substr(ips.size() - 4) == "EEOF");
                std::size_t at = 5; // as Atmosphère reads it (utils ips patcher)
                std::map<std::uint32_t, std::string> back;
                while (ips.compare(at, 4, "EEOF") != 0 && at + 6 < ips.size()) {
                    std::uint32_t where = 0; for (int i = 0; i < 4; ++i) where = where << 8 | static_cast<unsigned char>(ips[at++]);
                    std::size_t n = static_cast<unsigned char>(ips[at]) << 8 | static_cast<unsigned char>(ips[at + 1]); at += 2;
                    CHECK(n > 0); back[where] = ips.substr(at, n); at += n;
                }
                CHECK(back == p.bytes && at + 4 == ips.size());
                // A code that writes something else in the same place.
                char code[80]; std::snprintf(code, sizeof(code), "[60 FPS]\n04000000 %08X 12345678\n", (p.bytes.begin()->first - 0x100) & ~3u);
                auto t = tweaks::arrange(tweaks::readOptions(code), &p);
                CHECK(t.groups.size() == 2 && t.groups[0].key == "pack" && t.groups[1].key == "fps");
                CHECK(t.choose(0, t.groups[0].choices[0].option) && t.packChosen() && tweaks::compose({}, t).empty() && tweaks::composeToggles({}, t, true).empty());
                CHECK(t.choose(1, t.groups[1].choices[0].option) && !t.packChosen());
            }
        CHECK(packs == lines && packs > 150);
    }
    CHECK(tweaks::buildIn("{ \"0\": \"3CA12DFAAF9C82DA\", \"65536\": \"b424be150a8e7d78\", \"latest\": 65536 }", 65536) == "B424BE150A8E7D78");
    CHECK(tweaks::buildIn("{ \"0\": \"3CA12DFAAF9C82DA\", \"latest\": 65536 }", 65536).empty());

    const std::string mine = "{Master}\n04000000 00000001 00000002\n\n[Infinite money]\n04000000 00ABCDEF 0000270F\n";
    std::map<std::string, int> loose; std::map<std::string, std::set<std::string>> labels;
    std::size_t files = 0, empty = 0, lone = 0, apart = 0, choices = 0, most = 0;
    for (const auto& e : fs::recursive_directory_iterator(list / "titles")) {
        if (!e.is_regular_file() || e.path().parent_path().filename() != "cheats") continue;
        ++files; g_at = e.path().string();
        auto t = tweaks::arrange(tweaks::readOptions(slurp(e.path())));
        if (t.groups.empty()) { ++empty; if (tell) std::printf("empty %s\n", g_at.c_str()); continue; }
        most = std::max(most, t.groups.size());
        for (std::size_t g = 0; g < t.groups.size(); ++g) {
            const auto& gr = t.groups[g];
            CHECK(!gr.choices.empty() && (!gr.key.empty() || !gr.label.empty()));
            std::set<std::string> seen;
            for (const auto& c : gr.choices) {
                ++choices; held += c.native;
                CHECK(!c.native || gr.key.rfind("res", 0) == 0);
                CHECK(seen.insert(c.word.empty() ? c.label : "~" + c.word).second);
                if (!gr.key.empty()) labels[gr.key].insert(c.word.empty() ? c.label : "~" + c.word);
                // Each one by itself: a file Atmosphère takes, next to the owner's own.
                t.clear();
                CHECK(t.choose(g, c.option) && t.any());
                CHECK(atmosphere(tweaks::compose({}, t)) == 1);
                const std::string both = tweaks::compose(mine, t);
                CHECK(atmosphere(both) == 2 && both.rfind(mine, 0) == 0);
                auto again = t; again.clear(); tweaks::recall(both, again);
                CHECK(again.chosen == t.chosen);
                CHECK(tweaks::compose(both, t) == both);
                again.clear(); CHECK(tweaks::compose(both, again) == mine && !tweaks::hasOurs(mine) && tweaks::hasOurs(both));
            }
            if (gr.key.empty()) { ++loose[gr.label]; lone += gr.choices.size() == 1; }
            // In one kind, two that write apart would have to be two kinds.
            if (!gr.key.empty() && gr.choices.size() > 1) {
                bool touch = true;
                for (std::size_t i = 1; i < gr.choices.size(); ++i) {
                    const auto& a = t.options[gr.choices[0].option].writes; const auto& b = t.options[gr.choices[i].option].writes;
                    bool any = a.empty() || b.empty();
                    for (const auto& w : a) any |= b.count(w.first) > 0;
                    touch &= any;
                }
                if (!touch) { ++apart; if (tell) { std::printf("apart %s %s:", g_at.c_str() + list.string().size(), gr.key.c_str()); for (auto& c : gr.choices) std::printf(" |%s", t.options[c.option].name.c_str()); std::puts(""); } }
            }
        }
        // Everything at once: never two that contradict each other.
        t.clear();
        for (std::size_t g = 0; g < t.groups.size(); ++g) t.choose(g, t.groups[g].choices.back().option);
        for (int a : t.chosen) for (int b : t.chosen) if (a >= 0 && b >= 0 && a != b) CHECK(!tweaks::conflict(t.options[a], t.options[b]));
        CHECK(atmosphere(tweaks::compose({}, t)) > 0);
    }
    std::printf("%zu files, %zu with nothing to choose, %zu choices, %zu kinds at most, %zu loose names (%zu alone), %zu kinds that write apart\n", files, empty, choices, most, loose.size(), lone, apart);
    if (tell) { for (auto& [k, v] : labels) { std::printf("== %s:", k.c_str()); int n = 0; for (auto& s : v) if (n++ < 60) std::printf(" %s |", s.c_str()); std::puts(""); }
        std::vector<std::pair<int, std::string>> v; for (auto& [n, c] : loose) v.push_back({c, n}); std::sort(v.rbegin(), v.rend()); for (std::size_t i = 0; i < v.size() && i < 120; ++i) std::printf("%d %s | ", v[i].first, v[i].second.c_str()); std::puts(""); }

    { g_at = "toggles"; auto t = tweaks::arrange(tweaks::readOptions("[60 FPS]\n04000000 00000001 00000002\n[30 FPS (Default)]\n04000000 00000001 00000001\n[Bad]\nzz\n[Half]\n0400"));
      CHECK(t.groups.size() == 1 && t.groups[0].choices.size() == 1 && t.groups[0].choices[0].label == "60 FPS");
      t.choose(0, 0);
      CHECK(tweaks::composeToggles({}, t, false).empty() && tweaks::composeToggles({}, t, true) == "[Prisma: 60 FPS]\ntrue\n");
      const std::string on = tweaks::composeToggles("[Infinite money]\nfalse\n", t, false);
      CHECK(on == "[Infinite money]\nfalse\n[Prisma: 60 FPS]\ntrue\n");
      t.clear(); CHECK(tweaks::composeToggles(on, t, false) == "[Infinite money]\nfalse\n"); }
    std::puts(g_bad ? "FAILED" : "tweaks: all well");
    return g_bad ? 1 : 0;
}
