#include "core/Xenosphere.hpp"
#include "core/DebugLog.hpp"
#include <switchu/hekate_entries.hpp>
#include <switchu/hekate_rtc_reason.hpp>
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <system_error>
#include <vector>
#include <sys/stat.h>
#ifdef __SWITCH__
#include <switch.h>
#include <switchu/sd_commit.hpp>
#else
#include <openssl/sha.h>
#endif

namespace xeno {
namespace fs = std::filesystem;
namespace hk = switchu::hekate_entries;

namespace {
// The standard one of each release (its author's page has others, for packs and
// overclocking), read from both releases on 2026-12-30. 1.12.3 is not here: its
// author had not tried it on a console, and Vista asks for 1.12.2 at most.
// One that its author builds again in the same place no longer matches: then it
// is not used until the new numbers are here (tools/xenosphere_test/numbers.py).
constexpr Build kBuilds[] = {
    {{1, 12, 2}, "1.12.2", "946bb5a85c35b1204dfeae230ad3415803e0848745bb41f8e0ccee4ff27a96f9",
     "42e2a87df4f12bd9c2e14a9d5ff5780c87479e222c63d5eb87164d1d40ef59ac"},
    {{1, 12, 1}, "1.12.1", "94c2e6f7e438571c51964b2d730c6cc7ab5557e19b2fd0315878c004dd8d56a6",
     "8cb17370386f5424bb218be1a604ee3531dfbe9632f441ae6ac339367734e222"},
    {{1, 12, 0}, "1.12.0", "3cc9d6ca5688e403c36974bced1089397ef8b36a4252f720207ae3d41a6eb557",
     "fc2740932a5590eebf1cf10c94b48744ef18bf67bfe22a952c653b31a67b897d"},
    {{1, 11, 2}, "1.11.2", "f162a419887374028103e097dc5679f97b3b22501fee667405a3bc965eeaa3f2",
     "db26013bf50d03eec491bb1c06ec3aefb150817e3228eb36cd45a40933e805a5"},
    {{1, 11, 1}, "1.11.1", "c7826c9e82a30a88330bd93d7ab4f2b0d12a4b3248f6a8d2a972058c5661aec5",
     "64f71c9fd8229f665eaa301be0244426ce8daa6f37b3f2b28b284f093e404bf3"},
    {{1, 11, 0}, "1.11.0", "8b388d6c4fce91e42223aa4a507875d53a8c85a2cbe6f444b6456b01baddaa8e",
     "34de1c4f1a56135372cc4ea5097afc5a77645bb2e4d8457c14c994c9df01ba33"},
    {{1, 10, 2}, "1.10.2", "7cb4e7ca53afd17b08f44617a64888e2c05b06fd0421dc31ecb233c9e55f7a59",
     "7eca1f0a553264ef96d45b8a91e47756c2e1a7c848ab99a0261bb6f1e4c14207"},
    {{1, 10, 1}, "1.10.1", "a6d37f1eabdc2964e2dba0984af17ebeea6de1167391118faed205d9d631d39a",
     "f7448fc8d43600434ecda87d6f3b85f7508f77ca5d4af3186dd2eb8b6fa2e660"},
    {{1, 10, 0}, "1.10.0-prerelease", "5dfe5db9cea0f08d5477ec4699358f31d3bd3b26eff2e66fe9ed3a499409132a",
     "6f3e694917dbae72faf943cd1ba9ee5dbd72955b51dfe01591cf0034773b30f2"},
    {{1, 9, 5}, "1.9.5", "b7d595469a681218c34adde1c355253babf86b34d29e2f411d2235f690f65076",
     "eab4306d1307d4a3f74d98c116b9530edb443c8fe2a029e39509e38ab834824c"},
    {{1, 9, 4}, "1.9.4", "c5bb19936d3175fad961ab7fd060b6dd24cbfb6337bd50184b7eb296999b8ca3",
     "ec6a93a21c2620f9a54ef56a85d1d8d652fc4833528de8452972d93b2720e0cb"},
    {{1, 9, 3}, "1.9.3", "a10deb046e16773c445ad752ad186eb4d99e475dcd3ad0e2d128ee3eb966e7d7",
     "3d299dac7075d549da74bc0a6106006eec35caed55d82921848301e2aedbf80b"},
    {{1, 9, 2}, "1.9.2", "ca06b5069c1fd3db5fdb56fce3773abaa22a8be95fd416b9bb687e7757cf29ab",
     "d9a093ec3825ce14c384bfd7c3d7c27a86d8e3c4e4820605c5ad11bdffa68bca"},
    {{1, 9, 1}, "1.9.1", "513a280005d182d37df9a4e82ac2c0c3868552934cd509a689ac24bb8d89f4ee",
     "6ff4fc5a2ce652e26eaab67536c054c2fa363b0525414bc18fd7876c36be13ef"},
};
// The kernels of all the Xenosphere packages there are, for the ones that somebody
// put by hand: the first 16 digits of each SHA-256.
constexpr const char* kKernels[] = {
    "0233bd70c86ece39", "02e0f27f1abe73da", "06f6f2fe617322df", "14a1b0e9559ba100", "19019c573ed905d7",
    "1c431812bd3b784d", "2332df6483881824", "23fe59087d139eec", "2fc5796a0f0bdd58", "38954f25d8bf9b33",
    "4319077538479298", "439df64dcc439891", "46741186449330cf", "4fddff0bdd54596c", "5fa60631267559fe",
    "6d1c4e0f128b8a76", "71de31a2572d03fb", "837030f2376853e2", "89558f2b5168c810", "926f67f2746be972",
    "97a4982e84e6b96d", "9a189704557275af", "9f6b61b84a959521", "a3f11c6cc3576883", "a912ce3081529e1a",
    "a9b877bfbbabe36e", "b7df0e5fb1d07681", "c30a37404f888b96", "cbfa1a6278629c4a", "ef2a003c9d14aa1b",
};

constexpr std::size_t kPackageSize = 0x800000;
constexpr const char* kOwn = "atmosphere/package3";
constexpr const char* kPrefix = "atmosphere/package3-prisma-vita-"; // and the start of its SHA-256
constexpr const char* kTrialEntry = "PRISMA PS VITA";
constexpr const char* kBackEntry = "ATMOSPHERE ORIGINAL (RESPALDO)";

struct Places {
    std::string root, ipl, iplBackup, iniFolder, ini, folder, state, seen, own;
    explicit Places(const std::string& r)
        : root(r + "/"), ipl(root + "bootloader/hekate_ipl.ini"), iplBackup(root + "bootloader/hekate_ipl.ini.prisma-vita-respaldo"),
          iniFolder(root + "bootloader/ini"), ini(iniFolder + "/zz-prisma-vita.ini"), folder(root + "config/OmniLaunch/xenosphere"),
          state(folder + "/state.txt"), seen(folder + "/seen.txt"), own(root + kOwn) {}
};
std::string nameOf(const Build& b) { return kPrefix + std::string(b.package, 8); }

std::string hexOf(const std::uint8_t* digest) {
    std::string out;
    char two[3];
    for (int i = 0; i < 32; ++i) {
        std::snprintf(two, sizeof(two), "%02x", digest[i]);
        out += two;
    }
    return out;
}
struct Hash {
#ifdef __SWITCH__
    Sha256Context ctx;
    Hash() { sha256ContextCreate(&ctx); }
    void add(const void* data, std::size_t n) { sha256ContextUpdate(&ctx, data, n); }
    std::string hex() { std::uint8_t d[32]; sha256ContextGetHash(&ctx, d); return hexOf(d); }
#else
    SHA256_CTX ctx;
    Hash() { SHA256_Init(&ctx); }
    void add(const void* data, std::size_t n) { SHA256_Update(&ctx, data, n); }
    std::string hex() { std::uint8_t d[32]; SHA256_Final(d, &ctx); return hexOf(d); }
#endif
};

bool commit() {
#ifdef __SWITCH__
    return switchu::commitSdCard("xenosphere");
#else
    return true;
#endif
}

bool readText(const std::string& path, std::string& out) {
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    const auto size = f ? static_cast<std::streamoff>(f.tellg()) : std::streamoff(-1);
    if (size < 0 || size > 1024 * 1024) return false;
    out.resize(static_cast<std::size_t>(size));
    f.seekg(0);
    return size == 0 || static_cast<bool>(f.read(out.data(), size));
}
// Whole and read back before it takes the name.
bool writeText(const std::string& path, const std::string& text) {
    const std::string fresh = path + ".nuevo";
    {
        std::ofstream f(fresh, std::ios::binary | std::ios::trunc);
        f.write(text.data(), static_cast<std::streamsize>(text.size()));
        f.close();
        if (f.fail()) { std::remove(fresh.c_str()); return false; }
    }
    std::string back;
    if (!commit() || !readText(fresh, back) || back != text) { std::remove(fresh.c_str()); return false; }
    std::remove(path.c_str());
    return std::rename(fresh.c_str(), path.c_str()) == 0 && commit();
}

/// "<size> <time>": whether a file is the one that was read before.
std::string stampOf(const std::string& path) {
    struct stat st{};
    if (::stat(path.c_str(), &st) != 0) return {};
    return std::to_string(static_cast<long long>(st.st_size)) + "-" + std::to_string(static_cast<long long>(st.st_mtime));
}

// Whether that package3 has it, whoever put it there: its kernel is one of the
// known ones, or its Loader knows the programs of Vista by name (since 1.12.1;
// that is how the ones with the USB module are known).
bool hasIt(const std::string& path) {
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    std::uint8_t head[0x400];
    bool yes = false;
    const auto word = [&](std::size_t at) { std::uint32_t v; std::memcpy(&v, head + at, 4); return v; };
    if (std::fread(head, 1, sizeof(head), f) == sizeof(head) && !std::memcmp(head, "PK31", 4)) {
        const std::uint32_t table = word(0x2C), count = word(0x30);
        std::vector<std::uint8_t> part;
        for (std::uint32_t i = 0; !yes && count <= 32 && table <= 0x400 && table + count * 32 <= 0x400 && i < count; ++i) {
            const std::size_t e = table + i * 32;
            const std::uint32_t off = word(e), size = word(e + 4);
            const char* name = reinterpret_cast<const char*>(head + e + 16);
            const bool kernel = !std::strncmp(name, "mesosphere", 16), loader = !std::strncmp(name, "Loader", 16);
            if ((!kernel && !loader) || off > kPackageSize || size > kPackageSize - off) continue;
            part.resize(size);
            if (std::fseek(f, static_cast<long>(off), SEEK_SET) != 0 || std::fread(part.data(), 1, size, f) != size) break;
            if (kernel) {
                Hash h;
                h.add(part.data(), size);
                const std::string hex = h.hex();
                yes = std::any_of(std::begin(kKernels), std::end(kKernels), [&](const char* k) { return hex.compare(0, 16, k) == 0; });
            } else {
                static constexpr char kMark[] = "vita32";
                yes = std::search(part.begin(), part.end(), kMark, kMark + 6) != part.end();
            }
        }
    }
    std::fclose(f);
    return yes;
}

struct State {
    std::string package; // which one
    Stage stage = Stage::None;
    int marker = 0;      // the trial starts with USB 3.0 the other way round: how this start knows that it is the one
    std::string own;     // Atmosphère's own package3 when it was kept (stampOf)
};
constexpr const char* kStages[] = {"none", "trial", "tried", "kept", "failed"};
State readState(const Places& p) {
    State s;
    std::string text;
    if (!readText(p.state, text)) return s;
    char package[80] = {}, stage[16] = {}, own[64] = {};
    if (std::sscanf(text.c_str(), "%79s %15s %d %63s", package, stage, &s.marker, own) < 3) return s;
    for (int i = 0; i < 5; ++i)
        if (!std::strcmp(stage, kStages[i])) s.stage = static_cast<Stage>(i);
    s.package = package;
    s.own = own;
    return s;
}
bool writeState(const Places& p, const State& s) {
    std::error_code ec;
    fs::create_directories(p.folder, ec);
    DebugLog::log("[xeno] %s: %s", s.package.substr(0, 8).c_str(), kStages[static_cast<int>(s.stage)]);
    return writeText(p.state, s.package + " " + kStages[static_cast<int>(s.stage)] + " " + std::to_string(s.marker) + " " + (s.own.empty() ? "-" : s.own) + "\n");
}

bool iniFiles(const Places& p, std::vector<hk::File>& out) {
    std::error_code ec;
    for (auto it = fs::directory_iterator(p.iniFolder, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
        const std::string name = it->path().filename().string();
        std::string ext = it->path().extension().string();
        for (auto& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (name.empty() || name[0] == '.' || ext != ".ini" || it->is_directory(ec)) continue;
        std::string text;
        if (!readText(it->path().string(), text)) return false;
        out.push_back({name, std::move(text)});
    }
    return !ec;
}

// A power cut between the two steps of replacing hekate_ipl.ini: the original back.
void heal(const Places& p) {
    std::error_code ec;
    if (fs::exists(p.ipl, ec) || ec) return;
    std::string text;
    if ((readText(p.ipl + ".nuevo", text) || readText(p.iplBackup, text)) && !text.empty())
        DebugLog::log("[xeno] hekate_ipl.ini was missing, put back: %d", writeText(p.ipl, text) ? 1 : 0);
}

struct Now {
    std::string ipl;
    hk::Usual use;
    std::vector<std::string> body;
    bool found = false;
};
Now entryNow(const Places& p, bool emummc) {
    Now n;
    n.found = readText(p.ipl, n.ipl) && hk::entryInUse(n.ipl, emummc, n.use, n.body);
    if (n.found && !n.use.path.empty() && n.use.path[0] == '/') n.use.path.erase(0, 1), ++n.use.at;
    return n;
}
// The entry in use names another package3. One line changes.
bool pointTo(const Places& p, const Console& c, const Now& n, const std::string& package) {
    if (n.use.path == package) return true;
    std::string back;
    if (n.use.path == kOwn && (!writeText(p.iplBackup, n.ipl) || !readText(p.iplBackup, back) || back != n.ipl)) return false; // as it was
    std::string changed = n.ipl;
    changed.replace(n.use.at, n.use.path.size(), package);
    hk::Usual now;
    std::vector<std::string> body;
    if (!hk::entryInUse(changed, c.emummc, now, body) || now.path.size() < package.size() ||
        now.path.compare(now.path.size() - package.size(), package.size(), package) != 0)
        return false;
    if (writeText(p.ipl, changed) && entryNow(p, c.emummc).use.path == package) return true;
    const bool undone = writeText(p.ipl, n.ipl);
    DebugLog::log("[xeno] hekate_ipl.ini could not be changed, as before=%d", undone ? 1 : 0);
    heal(p);
    return false;
}

const Build* buildNamed(const std::string& path) {
    for (const auto& b : kBuilds)
        if (path == nameOf(b)) return &b;
    return nullptr;
}

// "" when this console can take it.
std::string whyNot(const Places& p, const Console& c, const Now& n, const Build*& build) {
    build = buildFor(c.atmosphere);
    if (!c.known) return "read";
    if (!build) return "version";
    if (syscheck::firmwareTooNew(c.atmosphere, c.firmware)) return "firmware";
    if (!n.found || (n.use.path != kOwn && n.use.path != nameOf(*build))) return "hekate";
    if (const std::string hash = hashOfFile(p.own); hash != build->official) return hash.empty() ? "read" : "changed";
    return "";
}
} // namespace

const Build* buildFor(const syscheck::Version& atmosphere) {
    for (const auto& b : kBuilds)
        if (syscheck::compare(b.atmosphere, atmosphere) == 0) return &b;
    return nullptr;
}
std::string url(const Build& b) {
    return "https://github.com/aks796/xenosphere/releases/download/" + std::string(b.tag) + "/xenosphere-" + b.atmosphere.text() + ".zip";
}

std::string hashOfFile(const std::string& path) {
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return {};
    Hash h;
    std::vector<std::uint8_t> piece(256 * 1024);
    for (std::size_t n; (n = std::fread(piece.data(), 1, piece.size(), f)) > 0;) h.add(piece.data(), n);
    const bool bad = std::ferror(f) != 0;
    std::fclose(f);
    return bad ? std::string() : h.hex();
}

Status look(const Console& c, const std::string& root) {
    const Places p(root);
    heal(p);
    Status out;
    Now n = entryNow(p, c.emummc);
    State s = readState(p);
    // Kept, and Atmosphère's own is another one now: it was updated on a computer,
    // and the rest of it no longer goes with this package3.
    if (const Build* mine = n.found ? buildNamed(n.use.path) : nullptr; mine && stampOf(p.own) != s.own) {
        const std::string hash = hashOfFile(p.own);
        if (hash == mine->official) {
            s.package = mine->package;
            s.stage = Stage::Kept;
            s.own = stampOf(p.own);
            writeState(p, s);
        } else if (!hash.empty()) {
            out.undone = pointTo(p, c, n, kOwn);
            DebugLog::log("[xeno] Atmosphere's package3 is another one (%s): its own again=%d", hash.substr(0, 8).c_str(), out.undone ? 1 : 0);
            std::remove(p.ini.c_str());
            s.stage = Stage::None;
            writeState(p, s);
            n = entryNow(p, c.emummc);
        }
    }
    const std::string starts = p.root + (n.found ? n.use.path : std::string(kOwn));
    // Read once: the answer stays while the file is the same.
    const std::string key = starts + " " + stampOf(starts);
    std::string seen;
    if (readText(p.seen, seen) && seen.size() > 2 && seen.compare(2, std::string::npos, key) == 0) {
        out.ready = seen[0] == '1';
    } else {
        out.ready = hasIt(starts);
        std::error_code ec;
        fs::create_directories(p.folder, ec);
        writeText(p.seen, (out.ready ? "1 " : "0 ") + key);
    }
    out.ours = out.ready && n.found && buildNamed(n.use.path);
    const Build* build = nullptr;
    if (!out.ready) out.why = whyNot(p, c, n, build);
    if (!out.ready && (s.stage == Stage::Trial || s.stage == Stage::Tried)) {
        const bool same = build && s.package == build->package;
        out.trying = same && s.stage == Stage::Trial && c.known && static_cast<int>(c.usb3) == s.marker;
        out.tried = same && (out.trying || s.stage == Stage::Tried);
        if (!out.tried) out.failed = s.stage == Stage::Trial && same;
        if (const Stage now = out.tried ? Stage::Tried : Stage::Failed; now != s.stage) {
            s.stage = now;
            writeState(p, s);
        }
    }
    DebugLog::log("[xeno] ams=%s fw=%s emummc=%d starts=%s ready=%d ours=%d trying=%d tried=%d failed=%d why=%s", c.atmosphere.text().c_str(), c.firmware.text().c_str(),
                  c.emummc ? 1 : 0, starts.c_str(), out.ready ? 1 : 0, out.ours ? 1 : 0, out.trying ? 1 : 0, out.tried ? 1 : 0, out.failed ? 1 : 0, out.why.c_str());
    return out;
}

std::string prepare(const Console& c, const std::string& fresh, int& entry, const std::string& root) {
    const Places p(root);
    const Now n = entryNow(p, c.emummc);
    const Build* build = nullptr;
    if (const std::string why = whyNot(p, c, n, build); !why.empty()) return why;
    if (n.use.path != kOwn) return "hekate";
    const std::string file = p.root + nameOf(*build);
    if (hashOfFile(file) != build->package) {
        if (fresh.empty()) return "missing";
        if (hashOfFile(fresh) != build->package) return "wrong";
        std::remove(file.c_str());
        if (std::rename(fresh.c_str(), file.c_str()) != 0 || !commit() || hashOfFile(file) != build->package) return "write";
    }
    std::error_code ec;
    fs::create_directories(p.iniFolder, ec);
    State s;
    s.package = build->package;
    s.stage = Stage::Trial;
    s.marker = c.usb3 ? 0 : 1;
    if (!writeText(p.ini, hk::entryLike(kTrialEntry, n.body, nameOf(*build), s.marker) + hk::entryLike(kBackEntry, n.body, kOwn, -1))) return "write";
    std::vector<hk::File> files;
    if (!iniFiles(p, files)) return "hekate";
    entry = hk::numberOf(std::move(files), kTrialEntry);
    if (entry < 1 || entry > switchu::hekate_rtc::kMaxEntry) {
        std::remove(p.ini.c_str());
        return "hekate";
    }
    return writeState(p, s) ? "" : "write";
}

void forgetTrial(const std::string& root) {
    const Places p(root);
    State s = readState(p);
    if (s.stage != Stage::Trial) return;
    s.stage = Stage::None;
    writeState(p, s);
}

std::string keep(const Console& c, const std::string& root) {
    const Places p(root);
    const Now n = entryNow(p, c.emummc);
    const Build* build = nullptr;
    if (const std::string why = whyNot(p, c, n, build); !why.empty()) return why;
    State s = readState(p);
    if (s.stage != Stage::Tried || s.package != build->package) return "wrong"; // never one that has not started once
    if (hashOfFile(p.root + nameOf(*build)) != build->package) return "wrong";
    // Written first: if the power goes, the console still starts as before.
    s.stage = Stage::Kept;
    s.own = stampOf(p.own);
    if (!writeText(p.ini, hk::entryLike(kBackEntry, n.body, kOwn, -1))) return "write";
    if (!pointTo(p, c, n, nameOf(*build))) return "write";
    writeState(p, s);
    return "";
}

std::string remove(const Console& c, const std::string& root) {
    const Places p(root);
    const Now n = entryNow(p, c.emummc);
    if (!n.found) return "hekate";
    if (!buildNamed(n.use.path)) return ""; // not ours: nothing to take out
    if (!pointTo(p, c, n, kOwn)) return "write";
    std::remove(p.ini.c_str());
    State s = readState(p);
    s.stage = Stage::None;
    writeState(p, s);
    return "";
}

} // namespace xeno
