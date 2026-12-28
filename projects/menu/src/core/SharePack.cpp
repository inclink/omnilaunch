#include "core/SharePack.hpp"

#include <nlohmann/json.hpp>
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <zlib.h>

namespace sharepack {

namespace {
// What is copied to another console, by name: whatever is not here stays.
const char* const kTop[] = {"clockUse12Hour", "waveEnabled", "waveOpacity", "waveColor", "waveHeight", "waveStyle",
                            "musicVolume", "sfxVolume", "playerVolume", "rumbleNotify", "receiveLed", "batteryNumber",
                            "batteryChargeColor", "steamGridDbEnabled"};
const char* const kCards[] = {"pageOrder", "hiddenPages", "launchStyle", "panelButtonEnabled", "showNextendo", "showFree",
                              "showTemp", "lockScreen", "lockBoot", "lockMusic", "sounds", "ps3Shape", "ps3Colour", "ps3Flakes",
                              "settingsOrder", "noticeLed", "noticesTop", "noticeSound", "musicScreen", "musicScene", "galleryCols", "placeMusic",
                              "accent", "glass", "haze", "lockDim", "runGlowWhite", "rowView", "bgMotion", "motion", "boxArt", "titlePics"};

struct Directory { std::uint32_t at = 0; std::string bytes; unsigned count = 0; };

std::uint32_t number(const std::string& s, std::size_t at, int bytes) {
    std::uint32_t v = 0;
    for (int i = bytes - 1; i >= 0; --i) v = v << 8 | static_cast<unsigned char>(s[at + static_cast<std::size_t>(i)]);
    return v;
}
void put(std::string& s, std::uint32_t v, int bytes) {
    for (int i = 0; i < bytes; ++i) s += static_cast<char>(v >> (8 * i));
}

bool readDirectory(std::FILE* f, Directory& d) {
    if (std::fseek(f, 0, SEEK_END) != 0) return false;
    const long size = std::ftell(f), tail = std::min(size, 66000L);
    if (size < 22 || std::fseek(f, size - tail, SEEK_SET) != 0) return false;
    std::string end(static_cast<std::size_t>(tail), '\0');
    if (std::fread(end.data(), 1, end.size(), f) != end.size()) return false;
    const std::size_t e = end.rfind("PK\x05\x06");
    if (e == std::string::npos || e + 22 > end.size()) return false;
    const std::uint32_t bytes = number(end, e + 12, 4);
    d.count = number(end, e + 10, 2);
    d.at = number(end, e + 16, 4);
    // The directory ends where that begins: anything else is cut or not a ZIP of ours.
    if (static_cast<long>(d.at) + static_cast<long>(bytes) != size - tail + static_cast<long>(e)) return false;
    d.bytes.resize(bytes);
    return std::fseek(f, static_cast<long>(d.at), SEEK_SET) == 0 && std::fread(d.bytes.data(), 1, bytes, f) == bytes;
}

std::vector<std::string> namesOf(const Directory& d) {
    std::vector<std::string> out;
    for (std::size_t at = 0; at + 46 <= d.bytes.size() && d.bytes.compare(at, 4, "PK\x01\x02") == 0;) {
        const std::size_t n = number(d.bytes, at + 28, 2);
        if (at + 46 + n > d.bytes.size()) break;
        out.push_back(d.bytes.substr(at + 46, n));
        at += 46 + n + number(d.bytes, at + 30, 2) + number(d.bytes, at + 32, 2);
    }
    return out;
}
} // namespace

std::string lookOf(const std::string& configJson) {
    const auto j = nlohmann::json::parse(configJson, nullptr, false);
    if (!j.is_object()) return {};
    nlohmann::json out = nlohmann::json::object(), cards = nlohmann::json::object();
    for (const char* k : kTop)
        if (j.contains(k)) out[k] = j[k];
    out["audioPolicyVersion"] = 2;
    out["audioSourcePreference"] = "theme_only";
    if (j.contains("cards") && j["cards"].is_object()) {
        const auto& c = j["cards"];
        for (const char* k : kCards)
            if (c.contains(k)) cards[k] = c[k];
        // The drawn backgrounds go by a name; a picture of the owner is a path and stays.
        if (c.contains("wallpaper") && c["wallpaper"].is_string() && c["wallpaper"].get<std::string>().find_first_of("/:") == std::string::npos)
            cards["wallpaper"] = c["wallpaper"];
        if (c.contains("sort") && c["sort"].is_number_integer() && c["sort"].get<int>() < 3) cards["sort"] = c["sort"]; // 3: by hand, his games
    }
    out["cards"] = std::move(cards);
    return out.dump(2);
}

std::string readMe(const std::string& version) {
    return "PRISMA HOME " + version + "\r\n\r\n"
           "ESPAÑOL\r\n"
           "Necesitas una Nintendo Switch que ya use Atmosphere. Este paquete no lo trae.\r\n"
           "1. Haz una copia de tu micro SD, por si acaso.\r\n"
           "2. Apaga la consola y pon la micro SD en tu PC.\r\n"
           "3. Extrae este ZIP en la raíz de la micro SD. Si pregunta, junta las carpetas y reemplaza.\r\n"
           "4. Pon la micro SD en la consola y enciéndela con Atmosphere.\r\n"
           "5. La bienvenida te guía con el Wi-Fi y con lo que falte por descargar.\r\n"
           "Si usas otro menú HOME o un tema instalado, quítalo antes.\r\n"
           "Para volver al menú de Nintendo, borra las carpetas 0100000000001000 y 010000000000100C (si está) de atmosphere/contents.\r\n\r\n"
           "ENGLISH\r\n"
           "You need a Nintendo Switch that already runs Atmosphere. It is not in this package.\r\n"
           "1. Make a copy of your micro SD card, just in case.\r\n"
           "2. Turn the console off and put the card in your PC.\r\n"
           "3. Extract this ZIP to the root of the card. If asked, merge the folders and replace.\r\n"
           "4. Put the card back and start the console with Atmosphere.\r\n"
           "5. The welcome guides you with the Wi-Fi and with anything left to download.\r\n"
           "If you use another HOME menu or an installed theme, remove it first.\r\n"
           "To go back to Nintendo's menu, delete the folders 0100000000001000 and 010000000000100C (if there) in atmosphere/contents.\r\n\r\n"
           "https://github.com/inclink/omnilaunch  (GPL-3.0)\r\n";
}

bool append(const std::string& zip, const std::vector<std::pair<std::string, std::string>>& files, std::string& error) {
    std::FILE* f = std::fopen(zip.c_str(), "r+b");
    if (!f) { error = "open"; return false; }
    Directory d;
    if (!readDirectory(f, d)) { std::fclose(f); error = "not a zip"; return false; }
    // Over the old directory go the new files, and after them a directory of all.
    std::string body;
    for (const auto& [name, text] : files) {
        const auto crc = static_cast<std::uint32_t>(crc32(0, reinterpret_cast<const Bytef*>(text.data()), static_cast<uInt>(text.size())));
        const std::uint32_t at = d.at + static_cast<std::uint32_t>(body.size());
        std::string common;
        put(common, 20, 2);
        put(common, 0x0800, 2); // names in UTF-8
        put(common, 0, 2);      // stored
        put(common, 0, 2);
        put(common, 0x5C21, 2); // 2026-01-01
        put(common, crc, 4);
        put(common, static_cast<std::uint32_t>(text.size()), 4);
        put(common, static_cast<std::uint32_t>(text.size()), 4);
        put(common, static_cast<std::uint32_t>(name.size()), 2);
        put(common, 0, 2);
        body += "PK\x03\x04" + common + name + text;
        std::string central = "PK\x01\x02";
        put(central, 20, 2);
        central += common;
        put(central, 0, 2);
        put(central, 0, 2);
        put(central, 0, 2);
        put(central, 0, 4);
        put(central, at, 4);
        d.bytes += central + name;
        ++d.count;
    }
    std::string end = "PK\x05\x06";
    put(end, 0, 4);
    put(end, d.count, 2);
    put(end, d.count, 2);
    put(end, static_cast<std::uint32_t>(d.bytes.size()), 4);
    put(end, d.at + static_cast<std::uint32_t>(body.size()), 4);
    put(end, 0, 2);
    bool ok = std::fseek(f, static_cast<long>(d.at), SEEK_SET) == 0;
    for (const std::string* part : {&body, &d.bytes, &end}) ok = ok && std::fwrite(part->data(), 1, part->size(), f) == part->size();
    ok = std::fclose(f) == 0 && ok;
    if (!ok) error = "write";
    return ok;
}

std::string missing(const std::vector<std::string>& have) {
    for (const char* need : {"atmosphere/contents/0100000000001000/exefs.nsp", "atmosphere/contents/0100000000001E00/exefs.nsp",
                             "atmosphere/contents/0100000000001E01/exefs.nsp", "switch/OmniLaunch/bin/menu/main",
                             "switch/OmniLaunch/bin/menu/main.npdm", "switch/OmniLaunch/bin/loader.nro", "switch/OmniLaunch/bin/prisma-ds.nro",
                             "switch/OmniLaunch/bin/overlay/main", "switch/OmniLaunch/bin/overlay/main.npdm", "switch/OmniLaunch/build.txt",
                             "switch/OmniLaunch/version.txt", "switch/OmniLaunch/i18n/es-ES.json", "switch/OmniLaunch/i18n/en-US.json",
                             "switch/PrismaTV/PrismaTV.nro"})
        if (std::find(have.begin(), have.end(), need) == have.end()) return need;
    return {};
}

std::vector<std::string> names(const std::string& zip) {
    std::FILE* f = std::fopen(zip.c_str(), "rb");
    Directory d;
    const bool ok = f && readDirectory(f, d);
    if (f) std::fclose(f);
    return ok ? namesOf(d) : std::vector<std::string>{};
}

} // namespace sharepack
