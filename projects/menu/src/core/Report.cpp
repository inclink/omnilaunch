#include "core/Report.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <sys/stat.h>
#include <system_error>
#include <zlib.h>

namespace report {

namespace fs = std::filesystem;

namespace {
constexpr std::size_t kMostOfOne = 1536 * 1024; // of each log, its end
constexpr int kKeep = 5;                        // reports on the card
constexpr int kDays = 7;                        // older lines are not news

// ── ZIP ─────────────────────────────────────────────────────────────────────
class Zip {
public:
    Zip(const std::string& path, std::time_t now) : m_f(std::fopen(path.c_str(), "wb")) {
        std::tm t{};
        localtime_r(&now, &t);
        m_time = static_cast<std::uint16_t>(t.tm_hour << 11 | t.tm_min << 5 | t.tm_sec / 2);
        m_date = static_cast<std::uint16_t>(std::max(0, t.tm_year - 80) << 9 | (t.tm_mon + 1) << 5 | t.tm_mday);
    }
    ~Zip() { if (m_f) std::fclose(m_f); }
    Zip(const Zip&) = delete;
    Zip& operator=(const Zip&) = delete;

    void add(const std::string& name, const std::string& text) {
        if (!m_f) return;
        Entry e{name, 0, 0, static_cast<std::uint32_t>(text.size()), m_at, 0};
        const auto* data = reinterpret_cast<const Bytef*>(text.data());
        e.crc = static_cast<std::uint32_t>(crc32(0, data, static_cast<uInt>(text.size())));
        std::string packed;
        z_stream z{};
        if (deflateInit2(&z, 6, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY) == Z_OK) {
            packed.resize(deflateBound(&z, static_cast<uLong>(text.size())));
            z.next_in = const_cast<Bytef*>(data);
            z.avail_in = static_cast<uInt>(text.size());
            z.next_out = reinterpret_cast<Bytef*>(packed.data());
            z.avail_out = static_cast<uInt>(packed.size());
            if (deflate(&z, Z_FINISH) == Z_STREAM_END) {
                packed.resize(z.total_out);
                e.method = 8;
            }
            deflateEnd(&z);
        }
        const std::string& body = e.method == 8 ? packed : text;
        e.packed = static_cast<std::uint32_t>(body.size());
        std::string head;
        put(head, 0x04034b50, 4);
        common(head, e);
        head += e.name;
        write(head);
        write(body);
        m_entries.push_back(std::move(e));
    }
    bool finish() {
        if (!m_f) return false;
        const std::uint32_t start = m_at;
        for (const auto& e : m_entries) {
            std::string h;
            put(h, 0x02014b50, 4);
            put(h, 20, 2);
            common(h, e);
            put(h, 0, 2); // comment
            put(h, 0, 2); // disk
            put(h, 0, 2);
            put(h, 0, 4);
            put(h, e.at, 4);
            h += e.name;
            write(h);
        }
        const std::uint32_t size = m_at - start;
        std::string end;
        put(end, 0x06054b50, 4);
        put(end, 0, 4);
        put(end, static_cast<std::uint32_t>(m_entries.size()), 2);
        put(end, static_cast<std::uint32_t>(m_entries.size()), 2);
        put(end, size, 4);
        put(end, start, 4);
        put(end, 0, 2);
        write(end);
        const bool closed = std::fclose(m_f) == 0;
        m_f = nullptr;
        return closed && m_ok;
    }

private:
    struct Entry { std::string name; std::uint32_t crc, packed, size, at; std::uint16_t method; };
    static void put(std::string& s, std::uint32_t v, int bytes) {
        for (int i = 0; i < bytes; ++i) s += static_cast<char>(v >> (8 * i));
    }
    void common(std::string& s, const Entry& e) const {
        put(s, 20, 2);
        put(s, 0x0800, 2); // names in UTF-8
        put(s, e.method, 2);
        put(s, m_time, 2);
        put(s, m_date, 2);
        put(s, e.crc, 4);
        put(s, e.packed, 4);
        put(s, e.size, 4);
        put(s, static_cast<std::uint32_t>(e.name.size()), 2);
        put(s, 0, 2);
    }
    void write(const std::string& s) {
        m_ok = m_ok && std::fwrite(s.data(), 1, s.size(), m_f) == s.size();
        m_at += static_cast<std::uint32_t>(s.size());
    }
    std::FILE* m_f;
    std::vector<Entry> m_entries;
    std::uint32_t m_at = 0;
    std::uint16_t m_time = 0, m_date = 0;
    bool m_ok = true;
};

// ── What goes in ────────────────────────────────────────────────────────────
bool read(const std::string& path, std::string& out) {
    out.clear();
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    std::fseek(f, 0, SEEK_END);
    const long size = std::ftell(f);
    const long from = size > static_cast<long>(kMostOfOne) ? size - static_cast<long>(kMostOfOne) : 0;
    std::fseek(f, from, SEEK_SET);
    if (size > from) {
        out.resize(static_cast<std::size_t>(size - from));
        out.resize(std::fread(out.data(), 1, out.size(), f));
    }
    std::fclose(f);
    if (from > 0) out.erase(0, std::min(out.find('\n'), out.size() - 1) + 1);
    return true;
}

void clean(std::string& text, const std::vector<std::string>& secrets) {
    for (const auto& s : secrets)
        if (s.size() >= 6)
            for (std::size_t at = 0; (at = text.find(s, at)) != std::string::npos; at += 3) text.replace(at, s.size(), "***");
}

// An address on the Internet says where somebody lives: only its first half stays
// (the reports of other people come too, Ronda 141). The ones of a house stay whole.
void hideAddresses(std::string& text) {
    const auto digit = [&](std::size_t i) { return i < text.size() && text[i] >= '0' && text[i] <= '9'; };
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (!digit(i) || (i > 0 && (digit(i - 1) || text[i - 1] == '.'))) continue;
        int part[4] = {}, n = 0;
        std::size_t at = i, half = 0;
        for (; n < 4; ++n) {
            std::size_t from = at;
            while (digit(at) && at - from < 4) part[n] = part[n] * 10 + (text[at++] - '0');
            if (at == from || at - from > 3 || part[n] > 255) break;
            if (n == 1) half = at;
            if (n < 3 && (at >= text.size() || text[at++] != '.')) break;
        }
        if (n < 4 || digit(at) || (at < text.size() && text[at] == '.' && digit(at + 1))) continue;
        const int a = part[0], b = part[1];
        if (a == 0 || a == 10 || a == 127 || a >= 224 || (a == 192 && b == 168) || (a == 172 && b >= 16 && b < 32) || (a == 169 && b == 254)) {
            i = at - 1;
            continue;
        }
        text.replace(half, at - half, ".*.*");
        i = half + 3;
    }
}

// The newest `most` files of a folder that `wanted` accepts, by name (they
// begin with their date).
template <class F> std::vector<std::string> newest(const std::string& dir, std::size_t most, F wanted) {
    std::vector<std::string> names;
    std::error_code ec;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        const std::string n = it->path().filename().string();
        if (wanted(n)) names.push_back(n);
    }
    std::sort(names.rbegin(), names.rend());
    if (names.size() > most) names.resize(most);
    return names;
}
bool begins(const std::string& s, const char* a) { return s.rfind(a, 0) == 0; }
bool ends(const std::string& s, const char* a) {
    const std::size_t n = std::strlen(a);
    return s.size() >= n && s.compare(s.size() - n, n, a) == 0;
}
std::string lower(std::string s) {
    for (char& c : s) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
    return s;
}

// ── What is wrong ───────────────────────────────────────────────────────────
struct Sign {
    const char* text;    // in a line of a log
    const char* without; // and not this one, or null
    const char *es, *en;
};
const Sign kSigns[] = {
    {"[gpu-diag] image budget full", nullptr, "La memoria de imágenes se llenó", "The image memory filled up"},
    {"[gpu-diag] image memory refused", nullptr, "Faltó memoria para las imágenes", "Not enough memory for images"},
    {"[gpu-diag] no picture slots", nullptr, "Demasiadas imágenes a la vez", "Too many images at once"},
    {"GPU memory pinned", nullptr, "La gráfica dejó de responder", "The graphics stopped answering"},
    {"[share] ended halfway", nullptr, "Un envío se cerró a la mitad", "A transfer stopped halfway"},
    {"[share] start rc=0x", "rc=0x0 ", "El envío entre consolas no pudo iniciar", "Sending between consoles could not start"},
    {" was left out: ", "was left out: have", "Un archivo no se pudo enviar (ver share/log.txt)", "A file could not be sent (see share/log.txt)"},
    {"] file '", nullptr, "Un archivo no se pudo leer o guardar (ver share/log.txt)", "A file could not be read or saved (see share/log.txt)"},
    {"[overlay] 120 s: process NOT running", "not in place", "Los menús de Prisma no están funcionando", "The Prisma menus are not running"},
    {"[sysupd] failed", nullptr, "Una actualización no se pudo descargar", "An update could not be downloaded"},
    {"[cards] config save failed", nullptr, "No se pudo guardar la configuración", "The settings could not be saved"},
    {"[main] menu fast-exit guard", nullptr, "El menú se cerró varias veces seguidas", "The menu closed several times in a row"},
    {"[usbmod] failed", nullptr, "Falló el módulo USB", "The USB module failed"},
};
struct Seen { int times = 0; std::string last; };

const char* programName(const std::string& id, bool es) {
    if (id == "0100000000001000") return "Prisma";
    if (id == "010000000000100d") return es ? "Prisma (menú)" : "Prisma (menu)";
    if (id == "010000000000100c") return es ? "Prisma (menús sobre los juegos)" : "Prisma (menus over games)";
    if (id == "0100000000001e01") return es ? "Prisma (envío entre consolas)" : "Prisma (sending between consoles)";
    if (id == "0100000000001e00") return es ? "Prisma (notificaciones)" : "Prisma (notifications)";
    return nullptr;
}

std::string stamp(std::time_t t, const char* how) {
    std::tm tm{};
    localtime_r(&t, &tm);
    char b[40];
    std::strftime(b, sizeof(b), how, &tm);
    return b;
}
std::string times(int n, bool es) { return " (" + std::to_string(n) + (es ? n == 1 ? " vez" : " veces" : n == 1 ? " time" : " times") + ")"; }
} // namespace

Output make(const Input& in) {
    Output out;
    const bool es = in.spanish;
    const std::string config = in.root + "config/OmniLaunch/";
    std::error_code ec;
    fs::create_directories(in.folder, ec);

    // Each log with its name in the ZIP.
    std::vector<std::pair<std::string, std::string>> files; // on the card, in the ZIP
    const auto one = [&](const std::string& from, const std::string& to) { files.emplace_back(from, to); };
    for (const char* kind : {"menu", "daemon"}) {
        const std::string dash = std::string(kind) + "-";
        for (const auto& n : newest(config, 3, [&](const std::string& s) { return begins(s, dash.c_str()) && ends(s, ".log"); }))
            one(config + n, n);
        one(config + kind + ".log", std::string(kind) + ".log");
    }
    for (const char* n : {"overlay-reporte.log", "overlay.log", "overlay-anterior.log", "perf.log", "loader.log", "notifier.log",
                          "cart_install/log.txt", "share/log.txt", "share/start_error.txt", "usb_module/state.txt", "xenosphere/state.txt",
                          "update/log.txt", "retroarch/retroarch.log", "ds/log.txt", "ds/log-anterior.txt", "ds/tv.txt", "ds/tv-anterior.txt", "hekate_log.txt"})
        one(config + n, n);
    one(in.root + "usbloadernx/logs/usbloadernx.log", "usbloadernx.log");
    for (const char* n : {"vista.log", "boot.log", "vita3k.log"}) // Vista, for PS Vita games
        one(in.root + "switch/vista/" + n, std::string("vista/") + n);

    for (const char* n : {"log.txt", "log-1.txt", "wiiu/log.txt"}) // Cachalote, for GameCube, Wii and Wii U
        one(in.root + "cachalote/" + n, std::string("cachalote/") + n);

    one(in.root + "3ds-nx/boot.txt", "3ds/boot.txt"); // Toronja Loader, and the log of the last game it opened
    {
        std::string last;
        fs::file_time_type when{};
        std::error_code lec;
        for (fs::directory_iterator it(in.root + "3ds-nx/saves", lec), end; !lec && it != end; it.increment(lec)) {
            const std::string log = it->path().string() + "/log.txt";
            std::error_code tec;
            const auto t = fs::last_write_time(log, tec);
            if (!tec && (last.empty() || t > when)) { last = log; when = t; }
        }
        if (!last.empty()) one(last, "3ds/log.txt");
    }

    const std::string cutoff = stamp(in.now - kDays * 86400, "%Y-%m-%d");
    std::map<const Sign*, Seen> seen;
    std::map<std::string, Seen> crashes;
    for (const char* kind : {"crash_reports", "fatal_reports"}) {
        const std::string dir = in.root + "atmosphere/" + kind + "/";
        for (const auto& n : newest(dir, 40, [](const std::string& s) { return ends(s, ".log") && s.size() > 28 && s.find('_') != std::string::npos; })) {
            const std::time_t at = static_cast<std::time_t>(std::strtoll(n.c_str(), nullptr, 10));
            if (at < in.now - kDays * 86400 || at > in.now + 86400) continue;
            const std::size_t dash = n.find('_');
            Seen& s = crashes[lower(n.substr(dash + 1, 16))];
            if (s.times++ == 0) s.last = stamp(at, "%Y-%m-%d %H:%M");
            if (files.size() < 45) one(dir + n, std::string(kind) + "/" + n);
        }
    }

    // The whole console stopped ("A fatal error occurred when running
    // Atmosphere"): one binary file each, named by a random number. What failed
    // and where, as text; its last part is memory of that program: left out.
    std::vector<std::pair<std::time_t, std::string>> stops;
    {
        const std::string dir = in.root + "atmosphere/fatal_errors/";
        std::error_code sec;
        for (fs::directory_iterator it(dir, sec), end; !sec && it != end; it.increment(sec)) {
            const std::string n = it->path().filename().string();
            struct stat st{};
            if (begins(n, "report_") && ends(n, ".bin") && ::stat((dir + n).c_str(), &st) == 0 && st.st_mtime >= in.now - kDays * 86400)
                stops.emplace_back(st.st_mtime, n);
        }
        std::sort(stops.rbegin(), stops.rend());
        if (stops.size() > 5) stops.resize(5);
    }

    const std::string name = "Reporte Prisma " + stamp(in.now, "%Y-%m-%d %H-%M-%S") + ".zip";
    out.path = in.folder + "/" + name;
    const std::string part = out.path + ".part";
    std::vector<std::string> has;
    bool written = false;
    {
        Zip zip(part, in.now);
        std::string text;
        for (const auto& [from, to] : files) {
            if (!read(from, text) || text.empty()) continue;
            clean(text, in.secrets);
            hideAddresses(text);
            if (to.find("_reports/") == std::string::npos)
                for (std::size_t at = 0; at < text.size();) {
                    const std::size_t end = std::min(text.find('\n', at), text.size());
                    const std::string_view line(text.data() + at, end - at);
                    at = end + 1;
                    // "[2026-12-23 14:50:00.1] ...": when it says when, only the last days.
                    const bool dated = line.size() > 21 && line[0] == '[' && line[5] == '-';
                    if (dated && line.substr(1, 10) < cutoff) continue;
                    for (const Sign& s : kSigns)
                        if (line.find(s.text) != line.npos && (!s.without || line.find(s.without) == line.npos)) {
                            Seen& w = seen[&s];
                            ++w.times;
                            if (dated) w.last = std::max(w.last, std::string(line.substr(1, 16)));
                        }
                }
            zip.add(to, text);
            char size[32];
            std::snprintf(size, sizeof(size), "  (%zu KB)", (text.size() + 1023) / 1024);
            has.push_back(to + size);
        }

        for (const auto& [when, n] : stops) {
            std::string raw;
            if (!read(in.root + "atmosphere/fatal_errors/" + n, raw) || raw.size() < 16) continue;
            std::string lines = stamp(when, "%Y-%m-%d %H:%M") + "\n";
            for (std::size_t at = 0; at + 8 <= std::min<std::size_t>(raw.size(), 592); at += 8) {
                std::uint32_t w[2];
                std::memcpy(w, raw.data() + at, 8);
                char line[48];
                std::snprintf(line, sizeof(line), "%03zx  %08x %08x\n", at, static_cast<unsigned>(w[1]), static_cast<unsigned>(w[0]));
                lines += line;
            }
            const std::string to = "fatal_errors/" + n.substr(0, n.size() - 4) + ".txt";
            zip.add(to, lines);
            has.push_back(to);
        }

        for (const auto& p : in.problems) out.problems.push_back(p);
        std::string found;
        if (!stops.empty()) {
            const std::string what = (es ? "La consola entera se detuvo (error de Atmosphère)" : "The whole console stopped (Atmosphère error)") +
                                     times(static_cast<int>(stops.size()), es);
            out.problems.push_back(what);
            found += "- " + what + (es ? ", última: " : ", last: ") + stamp(stops.front().first, "%Y-%m-%d %H:%M") + "\n";
        }
        for (const auto& p : in.problems) found += "- " + p + "\n";
        for (const Sign& s : kSigns)
            if (const auto it = seen.find(&s); it != seen.end()) {
                const std::string what = (es ? s.es : s.en) + times(it->second.times, es);
                out.problems.push_back(what);
                found += "- " + what + (it->second.last.empty() ? "" : (es ? ", última: " : ", last: ") + it->second.last) + "\n    " + s.text + "\n";
            }
        for (const bool own : {true, false})
            for (const auto& [id, s] : crashes) {
                const char* known = programName(id, es);
                if ((known != nullptr) != own) continue;
                const std::string what = (es ? "Se cerró con error: " : "Closed with an error: ") +
                                         (known ? std::string(known) : (es ? "juego o app " : "game or app ") + id) + times(s.times, es);
                out.problems.push_back(what);
                found += "- " + what + (es ? ", última: " : ", last: ") + s.last + "\n";
            }

        std::string summary = es ? "REPORTE DE PRISMA HOME\n" : "PRISMA HOME REPORT\n";
        summary += stamp(in.now, "%Y-%m-%d %H:%M") + "\n\n";
        summary += es ? "== Problemas de los últimos 7 días ==\n" : "== Problems in the last 7 days ==\n";
        summary += found.empty() ? (es ? "Ninguno conocido.\n" : "None known.\n") : found;
        summary += es ? "\n== La consola ==\n" : "\n== The console ==\n";
        for (const auto& [k, v] : in.facts) summary += k + ": " + v + "\n";
        summary += es ? "\n== Archivos ==\n" : "\n== Files ==\n";
        for (const auto& h : has) summary += h + "\n";
        summary += es ? "\nNo incluye claves, contraseñas, PIN ni capturas. Los registros sí nombran juegos instalados.\n"
                      : "\nNo keys, passwords, PIN or captures. The logs do name installed games.\n";
        clean(summary, in.secrets);
        zip.add(es ? "RESUMEN.txt" : "SUMMARY.txt", summary);
        written = zip.finish();
    }
    fs::remove(config + "overlay-reporte.log", ec);
    ec.clear();
    if (written) fs::rename(part, out.path, ec);
    if (!written || ec) {
        fs::remove(part, ec);
        out.error = "write";
        return out;
    }
    out.size = fs::file_size(out.path, ec);
    // Only the last ones stay.
    auto old = newest(in.folder, 1000, [](const std::string& s) { return begins(s, "Reporte Prisma ") && ends(s, ".zip"); });
    for (std::size_t i = kKeep; i < old.size(); ++i) fs::remove(in.folder + "/" + old[i], ec);
    out.ok = true;
    return out;
}

} // namespace report
