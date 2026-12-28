// core/VitaGames.cpp against a made-up SD card (tools/vita_test/test.sh writes it).
#include "core/VitaGames.hpp"
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++bad; } } while (0)
static std::string read(const std::string& p) { std::ifstream f(p, std::ios::binary); std::stringstream s; s << f.rdbuf(); return s.str(); }
int main(int, char** v) {
    int bad = 0;
    const std::string root = v[1], icons = root + "/icons";
    const auto all = vita::scan(root, icons);
    const auto of = [&](const std::string& t) -> const vita::Game* { for (auto& g : all) if (g.title == t) return &g; return nullptr; };
    for (auto& g : all) std::printf("  %-26s %-10s %s licence=%d %s | %s\n", g.title.c_str(), g.titleId.c_str(), g.installed ? "installed" : "waiting  ", g.licence, vita::sizeText(g.bytes).c_str(), g.file.substr(g.file.find("vista") == std::string::npos ? 0 : 0).c_str());
    CHECK(all.size() == 8);
    const auto* port = of("Puerto Homebrew");
    CHECK(port && port->titleId == "PORT00001" && !port->installed && !port->icon.empty() && read(port->icon).substr(1, 3) == "PNG");
    const auto* stored = of("Sin comprimir");
    CHECK(stored && stored->titleId == "STOR00001" && !stored->icon.empty());
    const auto* pkg = of("Juego Pkg"), *alone = of("Juego Solo");
    CHECK(pkg && pkg->licence && pkg->titleId == "PCSE00111");
    CHECK(alone && !alone->licence);
    const auto* dump = of("Copia NoNpDrm");
    CHECK(dump && dump->titleId == "PCSA00022" && !dump->installed && std::filesystem::is_directory(dump->file));
    const auto* done = of("Ya Instalado");
    CHECK(done && done->installed && done->file.find("ya.vpk") != std::string::npos && !done->icon.empty());
    CHECK(of("Clásico") && of("Clásico")->installed && of("Clásico")->file.empty());
    CHECK(of("cartucho") && of("cartucho")->titleId.empty() && vita::isId(of("cartucho")->id()));
    CHECK(!of("Actualización") && !of("A medias") && !of("Sistema"));
    vita::Game same; same.titleId = "PORT00001";
    CHECK(port && same.id() == port->id());
    // What Vista reads, as its own launcher and core do.
    const std::uint64_t icon = vita::kVistaTitle;
    CHECK(vita::aim(icon, "PCSE00111", false, root));
    const std::string cfg = root + "/forwarders/055043a4e7895000.cfg", nro = "sdmc:/switch/vista/vista.nro";
    CHECK(read(cfg) == nro + '\0' + nro + " -r PCSE00111" + '\0' && vita::aimedAt(root) == "PCSE00111");
    CHECK(vita::aim(icon, "", true, root) && read(cfg) == nro + '\0' + nro + '\0' && vita::aimedAt(root).empty() && std::filesystem::exists(root + "/home_library.txt"));
    CHECK(vita::aim(icon, "", false, root) && !std::filesystem::exists(root + "/home_library.txt"));
    CHECK(!vita::aim(icon, "../x", false, root) && !vita::aim(0, "PCSE00111", false, root));
    const auto s = vita::shortcuts(icon, root);
    CHECK(s.size() == 1 && s[0].icon == 0x0512345678901000ULL && s[0].game == "PCSB00033");
    CHECK(vita::scan(root + "/nada", icons).empty());
    std::puts(bad ? "FAILED" : "ALL OK");
    return bad;
}
