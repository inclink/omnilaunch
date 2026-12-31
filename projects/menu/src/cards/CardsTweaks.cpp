// CardsHomeActivity, graphics tweaks of a Switch game (5.1): FPS, resolution,
// shadows... from the + menu. Which ones there are for the installed version is
// looked for on their author's page, each kind is one row, and what is chosen is
// written where Atmosphère reads it when the game starts. What they are and how
// they are written: core/Tweaks. Nothing is installed, and nothing of the owner's
// own cheats is touched.
#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsPages.hpp"
#include "core/DebugLog.hpp"
#include "core/NsService.hpp"
#include "core/Tweaks.hpp"
#include "home/HomeCore.hpp"
#include "launcher/AppletLauncher.hpp"
#include "net/NetService.hpp"
#include "widgets/OverlayDialog.hpp"
#include <nxui/core/I18n.hpp>
#include <nxui/core/ThreadPool.hpp>
#include <switchu/sd_commit.hpp>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sys/stat.h>
#include <switch.h>
#include <utility>

namespace cards {

#ifdef SWITCHU_MENU
namespace {
namespace fs = std::filesystem;
constexpr const char* kFolder = "sdmc:/config/OmniLaunch/tweaks";
constexpr const char* kIndex = "sdmc:/config/OmniLaunch/tweaks/list.md";
constexpr const char* kLearned = "sdmc:/config/OmniLaunch/tweaks/versions.txt"; // "<title> <version> <build>"
constexpr std::time_t kFresh = 24 * 3600;

bool readFile(const std::string& path, std::string& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    out.assign(std::istreambuf_iterator<char>(f), {});
    return !f.bad();
}

// Beside it first: a file cut in half would leave the game without any of them.
bool writeFile(const std::string& path, const std::string& text) {
    std::error_code ec;
    if (text.empty()) {
        fs::remove(path, ec);
        return !ec;
    }
    const std::string fresh = path + ".new";
    {
        std::ofstream f(fresh, std::ios::binary | std::ios::trunc);
        f.write(text.data(), static_cast<std::streamsize>(text.size()));
        f.close();
        if (!f) { fs::remove(fresh, ec); return false; }
    }
    std::remove(path.c_str());
    return std::rename(fresh.c_str(), path.c_str()) == 0;
}

std::string hexOf(std::uint64_t id) {
    char b[24];
    std::snprintf(b, sizeof(b), "%016llX", static_cast<unsigned long long>(id));
    return b;
}
/// Where the graphics pack of a game goes: a folder of ours, so that taking it out is easy.
constexpr const char* kPatches = "sdmc:/atmosphere/exefs_patches";
std::string patchesOf(std::uint64_t id) { return std::string(kPatches) + "/prisma-" + hexOf(id); }
std::string cheatsOf(std::uint64_t id) { return "sdmc:/atmosphere/contents/" + hexOf(id) + "/cheats"; }

/// The version that opens: its update, or the game itself. -1: not said.
std::int64_t installedVersion(std::uint64_t id) {
    if (R_FAILED(switchu::menu::ensureNsService("cards-tweaks"))) return -1;
    NsApplicationContentMetaStatus st[32] = {};
    s32 n = 0;
    if (R_FAILED(nsListApplicationContentMetaStatus(id, 0, st, 32, &n))) return -1;
    std::int64_t version = -1;
    for (s32 i = 0; i < n; ++i)
        if (st[i].meta_type == NcmContentMetaType_Patch || st[i].meta_type == NcmContentMetaType_Application)
            version = std::max<std::int64_t>(version, st[i].version);
    return version;
}

/// The build of the game that is open, as Atmosphère itself asks for it: the
/// loader knows it. Only asked, the game does not notice.
std::string openBuild(std::uint64_t id) {
    std::string out;
    if (R_FAILED(pmdmntInitialize())) return out;
    u64 pid = 0;
    const bool open = R_SUCCEEDED(pmdmntGetProcessId(&pid, id));
    pmdmntExit();
    if (!open || R_FAILED(ldrDmntInitialize())) return out;
    LoaderModuleInfo m[2] = {};
    s32 n = 0;
    if (R_SUCCEEDED(ldrDmntGetProcessModuleInfo(pid, m, 2, &n)) && n == 2) { // rtld, and the game
        std::uint8_t b[8];
        std::memcpy(b, &m[1], sizeof(b)); // its first 32 bytes
        char s[24];
        std::snprintf(s, sizeof(s), "%02X%02X%02X%02X%02X%02X%02X%02X", b[0], b[1], b[2], b[3], b[4], b[5], b[6], b[7]);
        out = s;
    }
    ldrDmntExit();
    return out;
}

std::string learned(std::uint64_t id, std::int64_t version) {
    std::string all;
    if (version < 0 || !readFile(kLearned, all)) return {};
    const std::string key = hexOf(id) + " " + std::to_string(version) + " ";
    const auto at = all.find(key);
    return at == std::string::npos || at + key.size() + 16 > all.size() ? std::string() : all.substr(at + key.size(), 16);
}

void learn(std::uint64_t id, std::int64_t version, const std::string& build) {
    if (version < 0 || build.empty() || learned(id, version) == build) return;
    std::string all, out;
    readFile(kLearned, all);
    const std::string key = hexOf(id) + " "; // only the version it has now
    for (std::size_t at = 0; at < all.size();) {
        auto end = all.find('\n', at);
        if (end == std::string::npos) end = all.size();
        if (all.compare(at, key.size(), key) != 0) out += all.substr(at, end - at) + "\n";
        at = end + 1;
    }
    std::error_code ec;
    fs::create_directories(kFolder, ec);
    writeFile(kLearned, out + key + std::to_string(version) + " " + build + "\n");
    DebugLog::log("[tweaks] %s version %lld is %s", hexOf(id).c_str(), static_cast<long long>(version), build.c_str());
}

/// `path` as it was today, or downloaded again. False: there is none.
bool fetch(net::NetService& net, const std::string& url, const std::string& path, const std::atomic<bool>& stop) {
    struct stat st{};
    const bool have = ::stat(path.c_str(), &st) == 0 && st.st_size > 0;
    const std::time_t age = std::time(nullptr) - st.st_mtime;
    if (have && age >= 0 && age < kFresh) return true;
    if (!net.online()) return have;
    net::Download dl;
    dl.url = url;
    dl.path = path + ".new";
    dl.maxBytes = 4u << 20;
    dl.timeoutMs = 30000;
    dl.cancel = &stop;
    const auto res = net.download(dl);
    if (!res.ok()) {
        DebugLog::log("[tweaks] %s: status=%ld %s", url.c_str(), res.status, res.error.c_str());
        std::remove(dl.path.c_str());
        return have;
    }
    std::remove(path.c_str());
    return std::rename(dl.path.c_str(), path.c_str()) == 0;
}

std::string kindName(const tweaks::Group& g) {
    auto& t = nxui::I18n::instance();
    static const std::pair<const char*, const char*> kNames[] = {
        {"pack", "Graphics pack"}, {"fps", "Frames per second"}, {"res", "Resolution"}, {"res_hand", "Resolution, handheld"}, {"res_dock", "Resolution, docked"},
        {"drs", "Dynamic resolution"}, {"drs_goal", "Dynamic resolution goal"}, {"vsync", "Vertical sync"}, {"preset", "Overall quality"},
        {"shadow_far", "Shadow distance"}, {"shadow_res", "Shadow resolution"}, {"shadow", "Shadows"}, {"view", "Draw distance"},
        {"ssao", "Ambient occlusion"}, {"ssr", "Reflections"}, {"aniso", "Texture filtering"}, {"msaa", "Smooth edges (MSAA)"},
        {"aa", "Smooth edges"}, {"bloom", "Glow"}, {"dof", "Depth of field"}, {"blur", "Motion blur"}, {"vignette", "Dark corners"},
        {"sharp", "Sharpness"}, {"grain", "Film grain"}, {"flare", "Lens flares"}, {"chroma", "Chromatic aberration"}, {"exposure", "Automatic exposure"},
        {"sky", "Sky lighting"}, {"distort", "Distortion"}, {"fog_scene", "Scene fog"}, {"fog_vol", "Volumetric fog"}, {"fog", "Fog"},
        {"foliage", "Vegetation"}, {"detail", "Detail"}, {"upscale", "Upscaling quality"}, {"filter", "Upscaling filter"}};
    for (const auto& [key, name] : kNames)
        if (g.key == key) return t.tr(std::string("cards.tweak_") + key, name);
    return g.label;
}

std::string choiceName(const tweaks::Tweaks& t, std::size_t group, int option) {
    auto& i18n = nxui::I18n::instance();
    if (option < 0) return i18n.tr("cards.tweak_original", "Original");
    for (const auto& c : t.groups[group].choices) {
        if (c.option != option) continue;
        static const std::pair<const char*, const char*> kWords[] = {{"off", "Off"}, {"on", "On"}, {"very_low", "Very low"}, {"low", "Low"},
            {"medium", "Medium"}, {"high", "High"}, {"very_high", "Very high"}, {"max", "Maximum"}};
        for (const auto& [key, name] : kWords)
            if (c.word == key) return i18n.tr(std::string("cards.tweak_v_") + key, name);
        // One of several without a kind: without what they all say.
        const std::string& common = t.groups[group].label;
        if (!common.empty() && c.label.size() > common.size() + 1 && c.label.compare(0, common.size(), common) == 0) return c.label.substr(common.size() + 1);
        return c.label;
    }
    return {};
}
/// What a pack does, in a line.
std::string packDoes(const tweaks::Pack& p) {
    auto& t = nxui::I18n::instance();
    std::string out;
    const auto add = [&out](const std::string& s) { out += (out.empty() ? "" : " · ") + s; };
    for (const auto& d : p.does) {
        if (d.rfind("hand", 0) == 0) add(d.substr(4) + "p " + t.tr("cards.pack_hand", "handheld"));
        else if (d.rfind("dock", 0) == 0) add(d.substr(4) + "p " + t.tr("cards.pack_dock", "on the dock"));
        else if (d == "fps60") add("60 FPS");
        else if (d == "fps30") add(t.tr("cards.pack_fps30", "Steady 30 FPS"));
        else if (d == "fixed") add(t.tr("cards.pack_fixed", "Resolution that does not go down"));
        else if (d == "aniso" || d == "sharp") {
            const std::string s = t.tr("cards.pack_sharp", "Sharper textures");
            if (out.find(s) == std::string::npos) add(s);
        } else if (d == "far") add(t.tr("cards.pack_far", "More detail far away"));
        else if (d == "shadow") add(t.tr("cards.pack_shadow", "Better shadows"));
    }
    return out.empty() ? t.tr("cards.pack_other", "Several graphics changes") : out;
}
} // namespace

struct CardsHomeActivity::TweakSheet {
    enum class State { Looking, Ready, NoGame, NoVersion, Unknown, Offline };
    std::uint64_t id = 0;
    std::atomic<bool> stop{false};
    State state = State::Looking;
    std::string build;
    tweaks::Tweaks all;
    tweaks::Pack pack;         // of this build; without bytes: there is none
    bool listed = true;        // the list could be read
    bool offByDefault = false; // this Atmosphère starts cheats turned off
    bool foreign = false;      // the owner's own file changes the same things
    bool moved = false;        // chosen for the version before
    bool shown = false;        // what was found is on the sheet
    bool dirty = false;
    float saveAt = 0.f;
};

bool CardsHomeActivity::canTweak(const CardEntry& card) {
    return !card.system && !card.isHomebrew && !card.isRom && !card.isVita && !card.needsDownload && (card.app.titleId >> 56) == 0x01;
}

void CardsHomeActivity::openTweaks(std::uint64_t titleId) {
    finishTweaks();
    if (!m_core.threadPool().acceptingTasks()) return;
    m_tweaks = std::make_shared<TweakSheet>();
    m_tweaks->id = titleId;
    net::NetService* net = &m_core.net();
    const bool open = isRunningCard(titleId);
    try {
        m_tweakJob = m_core.threadPool().submit([m = m_tweaks, net, open]() {
            using State = TweakSheet::State;
            State state = State::Offline;
            try {
                std::error_code ec;
                fs::create_directories(kFolder, ec);
                const std::int64_t version = installedVersion(m->id);
                std::string build = open ? openBuild(m->id) : std::string();
                learn(m->id, version, build);
                if (build.empty()) build = learned(m->id, version);
                std::string text;
                std::vector<tweaks::Pack> packs;
                if (readFile("romfs:/data/patches.tsv", text)) packs = tweaks::readPacks(text, m->id);
                tweaks::Index index;
                if (fetch(*net, std::string(tweaks::kList) + "GAMES.md", kIndex, m->stop) && readFile(kIndex, text)) {
                    index = tweaks::readIndex(text);
                    if (index.empty()) fs::remove(kIndex, ec); // not the list: a page of the network, perhaps
                }
                const auto game = index.find(m->id);
                m->listed = !index.empty();
                // Neither of them has to know the version: there is a list of only that.
                if (build.empty() && version >= 0 && game != index.end()) build = tweaks::buildFor(game->second, static_cast<std::uint32_t>(version));
                if (build.empty() && version >= 0)
                    for (const auto& p : packs)
                        if (p.version == version) build = p.build.substr(0, 16);
                if (build.empty() && version >= 0 && (game != index.end() || !packs.empty()))
                    if (const std::string path = std::string(kFolder) + "/" + hexOf(m->id) + "-versions.json";
                        fetch(*net, std::string(tweaks::kVersions) + hexOf(m->id) + ".json", path, m->stop) && readFile(path, text))
                        build = tweaks::buildIn(text, static_cast<std::uint32_t>(version));
                for (const auto& p : packs)
                    if (!build.empty() && p.build.compare(0, 16, build) == 0) m->pack = p;
                const tweaks::Pack* pack = m->pack.bytes.empty() ? nullptr : &m->pack;
                if (game == index.end() && build.empty() && !packs.empty() && !index.empty()) {
                    state = State::Unknown;
                } else if (game == index.end() && !packs.empty() && !index.empty()) {
                    state = State::NoVersion;
                } else if (!index.empty() && game == index.end()) {
                    state = State::NoGame;
                } else if (!index.empty()) {
                    const tweaks::Title& title = game->second;
                    const bool there = std::any_of(title.builds.begin(), title.builds.end(), [&](const tweaks::Build& b) { return b.id == build; });
                    if (build.empty() && !(version >= 0 && tweaks::allKnown(title))) {
                        state = State::Unknown;
                    } else if (!there) {
                        state = State::NoVersion;
                    } else if (const std::string path = std::string(kFolder) + "/" + title.id + "-" + build + ".txt";
                               fetch(*net, tweaks::url(title, build), path, m->stop) && readFile(path, text)) {
                        m->all = tweaks::arrange(tweaks::readOptions(text), pack);
                        state = m->all.groups.empty() ? State::NoVersion : State::Ready;
                    }
                }
                if (state != State::Ready && pack) { // the pack alone
                    m->all = tweaks::arrange({}, pack);
                    state = State::Ready;
                }
                m->build = build;
                if (state == State::Ready) {
                    std::uint8_t on = 1;
                    u64 size = 0;
                    if (R_SUCCEEDED(setsysGetSettingsItemValue("atmosphere", "dmnt_cheats_enabled_by_default", &on, sizeof(on), &size)) && size == 1) m->offByDefault = on == 0;
                    std::string mine;
                    readFile(cheatsOf(m->id) + "/" + build + ".txt", mine);
                    tweaks::recall(mine, m->all);
                    for (const auto& own : tweaks::readOptions(mine))
                        if (own.name.rfind(tweaks::kMark, 0) != 0)
                            m->foreign |= std::any_of(m->all.options.begin(), m->all.options.end(), [&](const tweaks::Option& o) { return tweaks::conflict(own, o); });
                    if (pack) {
                        const std::string folder = patchesOf(m->id);
                        if (fs::exists(folder, ec) && !fs::is_empty(folder, ec)) { // of this version, or of the one before
                            m->all.chosen[0] = m->all.groups[0].choices[0].option;
                            m->moved = !fs::exists(folder + "/" + pack->build + ".ips", ec);
                        }
                    }
                    for (const auto& d : fs::directory_iterator(kPatches, ec)) { // another mod of the same game
                        if (d.path() == fs::path(patchesOf(m->id)) || !d.is_directory(ec)) continue;
                        for (const auto& f : fs::directory_iterator(d.path(), ec)) {
                            std::string name = f.path().filename().string();
                            for (char& c : name) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
                            m->foreign |= name.compare(0, 16, build) == 0;
                        }
                    }
                    // Updated since: the same ones, with the codes of this version.
                    if (!tweaks::hasOurs(mine))
                        for (const auto& e : fs::directory_iterator(cheatsOf(m->id), ec))
                            if (std::string before; e.path().extension() == ".txt" && readFile(e.path().string(), before) && tweaks::hasOurs(before) && !m->moved) {
                                const auto was = m->all.chosen;
                                tweaks::recall(before, m->all);
                                m->moved = m->all.any();
                                if (pack && !was.empty() && was[0] >= 0) m->all.choose(0, was[0]);
                            }
                }
                DebugLog::log("[tweaks] %s version=%lld build=%s state=%d kinds=%d off=%d foreign=%d moved=%d", hexOf(m->id).c_str(), static_cast<long long>(version), build.c_str(),
                              static_cast<int>(state), static_cast<int>(m->all.groups.size()), m->offByDefault ? 1 : 0, m->foreign ? 1 : 0, m->moved ? 1 : 0);
            } catch (...) {
                state = State::Offline;
            }
            m->state = state;
        });
    } catch (...) {
        m_tweaks.reset();
        return;
    }
    // Said while it is looked for; what was found is read only when the job is over.
    auto& t = nxui::I18n::instance();
    CardsSheet::Row wait;
    wait.label = t.tr("cards.tweaks_looking", "Looking for tweaks for this game");
    wait.busy = []() { return true; };
    m_sheet.open(t.tr("cards.tweaks", "Graphics tweaks"), {{std::string(), {std::move(wait)}}});
}

void CardsHomeActivity::showTweaks(int row) {
    using Row = CardsSheet::Row;
    using State = TweakSheet::State;
    auto& t = nxui::I18n::instance();
    const auto m = m_tweaks;
    const std::string title = t.tr("cards.tweaks", "Graphics tweaks");
    if (m->state != State::Ready) {
        Row r;
        switch (m->state) {
        case State::NoGame:
            r.label = t.tr("cards.tweaks_none", "There are none for this game yet");
            r.detail = t.tr("cards.tweaks_none_desc", "The community adds games often.");
            break;
        case State::NoVersion:
            r.label = t.tr("cards.tweaks_version", "There are none for the installed version");
            r.detail = t.tr("cards.tweaks_version_desc", "They exist for other versions of this game, and each one works only with its own.");
            break;
        case State::Unknown:
            r.label = t.tr("cards.tweaks_open_once", "Open the game once");
            r.detail = t.tr("cards.tweaks_open_once_desc", "Its version has to be recognized. Open it, press HOME and come back here.");
            break;
        default:
            r.label = t.tr("cards.tweaks_offline", "The list could not be downloaded");
            r.detail = t.tr("cards.emu_failed_body2", "Check the internet connection and try again.");
            break;
        }
        m_sheet.open(title, {{std::string(), {std::move(r)}}});
        return;
    }
    std::vector<Row> rows;
    const auto head = [&rows](std::string label) {
        Row r;
        r.header = true;
        r.enabled = false;
        r.label = std::move(label);
        rows.push_back(std::move(r));
    };
    // What has to be known now, before anything else.
    if (m->foreign || isRunningCard(m->id)) {
        Row r;
        r.label = m->foreign ? t.tr("cards.tweaks_foreign", "This game already has cheats of yours") : t.tr("cards.tweaks_restart", "The game is open");
        r.detail = m->foreign ? t.tr("cards.tweaks_foreign_desc", "Some change the same things, so a tweak may have no effect. They are not modified.")
                              : t.tr("cards.tweaks_restart_desc", "Changes apply the next time it is opened.");
        rows.push_back(std::move(r));
    }
    if (!m->listed) {
        Row r;
        r.label = t.tr("cards.tweaks_offline", "The list could not be downloaded");
        r.detail = t.tr("cards.tweaks_offline_pack", "Only what comes with Prisma HOME is shown.");
        rows.push_back(std::move(r));
    }
    for (const auto place : {tweaks::Place::Speed, tweaks::Place::Graphics, tweaks::Place::Other}) {
        bool named = false;
        for (std::size_t g = 0; g < m->all.groups.size(); ++g) {
            const auto& group = m->all.groups[g];
            if (group.place != place) continue;
            if (!std::exchange(named, true))
                head(place == tweaks::Place::Speed ? t.tr("cards.tweaks_speed", "FPS and resolution")
                     : place == tweaks::Place::Graphics ? t.tr("cards.tweaks_graphics", "Graphics") : t.tr("cards.tweaks_other", "Others"));
            const int here = static_cast<int>(rows.size());
            Row r;
            r.label = kindName(group);
            if (group.key == "pack") r.detail = packDoes(m->pack);
            if (group.choices.size() == 1 && group.choices[0].word == "on") {
                const int only = group.choices[0].option;
                r.toggle = [m, g]() { return m->all.chosen[g] >= 0; };
                r.onA = [this, m, g, only]() { setTweak(g, m->all.chosen[g] >= 0 ? -1 : only, {}); };
            } else {
                r.value = [m, g]() { return choiceName(m->all, g, m->all.chosen[g]); };
                r.opens = true;
                r.onA = [this, g, here]() { showTweakChoices(g, here); };
            }
            rows.push_back(std::move(r));
        }
    }
    head(t.tr("cards.tweaks_all", "All"));
    Row none;
    none.label = t.tr("cards.tweaks_clear", "Back to the original");
    none.detail = t.tr("cards.tweaks_clear_desc", "Takes out all the tweaks of this game");
    none.active = [m]() { return m->all.any(); };
    none.onA = [this, m]() {
        m->all.clear();
        m->dirty = true;
        m->saveAt = m_time;
        showToast(nxui::I18n::instance().tr("cards.tweaks_cleared", "The game is as it was"), "monitor");
    };
    rows.push_back(std::move(none));
    if (row < 0) // the first thing to choose
        row = static_cast<int>(std::find_if(rows.begin(), rows.end(), [](const Row& r) { return static_cast<bool>(r.onA); }) - rows.begin());
    m_sheet.open(title, {{std::string(), std::move(rows)}}, 0, row);
}

void CardsHomeActivity::showTweakChoices(std::size_t group, int row) {
    using Row = CardsSheet::Row;
    const auto m = m_tweaks;
    const auto back = [this, row]() { showTweaks(row); };
    std::vector<Row> rows;
    int at = 0;
    const auto add = [&](int option, bool native) {
        Row r;
        r.label = choiceName(m->all, group, option);
        if (option < 0) r.detail = nxui::I18n::instance().tr("cards.tweak_original_desc", "As the game comes");
        if (native) r.detail = nxui::I18n::instance().tr("cards.tweak_native_desc", "The best one the game reaches, without going down");
        const bool on = m->all.chosen[group] == option;
        if (on) {
            at = static_cast<int>(rows.size());
            r.value = []() { return nxui::I18n::instance().tr("cards.tweak_in_use", "In use"); };
        }
        r.onA = [this, group, option, back]() { setTweak(group, option, back); };
        rows.push_back(std::move(r));
    };
    add(-1, false);
    for (const auto& c : m->all.groups[group].choices) add(c.option, c.native);
    m_sheet.open(kindName(m->all.groups[group]), {{std::string(), std::move(rows)}}, 0, at);
    sheetBackTo(back);
}

/// `then`: where to go once it is chosen.
void CardsHomeActivity::setTweak(std::size_t group, int option, std::function<void()> then) {
    auto& t = nxui::I18n::instance();
    const auto m = m_tweaks;
    if (option >= 0 && !m_core.config().cards.tweaksSaid && m_userSelect) { // the first time: what they are, before and not after
        m_audio.playSfx(Sfx::ModalShow);
        m_userSelect->show(t.tr("cards.tweaks_first", "Before using tweaks"),
                           t.tr("cards.tweaks_first_body", "They are made by the community and change the game while it is open. Do not use them in online games: Nintendo may ban the console.\n\n"
                                                           "If a game fails, hold L while opening it: it starts without them. If it is slow, use Boost."),
                           {{t.tr("button.cancel", "Cancel"), []() {}, true},
                            {t.tr("cards.tweaks_first_go", "Use tweaks"), [this, group, option, then]() {
                                 m_core.config().cards.tweaksSaid = true;
                                 saveConfig("cards tweaks");
                                 setTweak(group, option, then);
                             }, true}},
                           1, {});
        focusManager().setFocus(m_userSelect.get());
        return;
    }
    const auto before = m->all.chosen;
    if (!m->all.choose(group, option)) {
        m_audio.playSfx(Sfx::ToggleOff);
        showToast(t.tr("cards.tweaks_full", "Too many tweaks at once: take one out first"), "warning");
        return;
    }
    // Another one that did the opposite was let go: said, not hidden.
    for (std::size_t i = 0; i < before.size(); ++i)
        if (i != group && before[i] >= 0 && m->all.chosen[i] < 0) {
            showToast(kindName(m->all.groups[i]) + ": " + choiceName(m->all, i, -1), "monitor");
            break;
        }
    m->dirty = m->dirty || before != m->all.chosen;
    m->saveAt = m_time + 0.4f;
    if (then) then();
}

// The whole choice goes to the card, away from the frame.
void CardsHomeActivity::saveTweaks() {
    const auto m = m_tweaks;
    m->dirty = false;
    m_tweakSaved = std::make_shared<std::atomic<bool>>(true);
    auto write = [id = m->id, build = m->build, all = m->all, off = m->offByDefault, pack = m->pack]() {
        try {
            const std::string folder = cheatsOf(id), path = folder + "/" + build + ".txt", toggles = folder + "/toggles.txt";
            std::error_code ec;
            std::string mine, on;
            // There and unreadable is not the same as not there: nothing is written over it.
            if ((fs::exists(path, ec) && !readFile(path, mine)) || (fs::exists(toggles, ec) && !readFile(toggles, on))) return false;
            const std::string next = tweaks::compose(mine, all);
            if (!next.empty()) fs::create_directories(folder, ec);
            bool ok = true;
            if (next != mine) ok = writeFile(path, next);
            if (const std::string flags = tweaks::composeToggles(on, all, off); flags != on) ok = writeFile(toggles, flags) && ok;
            // The pack has a file and a folder of its own: only the one of this version stays.
            {
                const std::string own = patchesOf(id), name = pack.build + ".ips";
                const bool wanted = all.packChosen();
                std::vector<fs::path> gone;
                for (const auto& e : fs::directory_iterator(own, ec))
                    if (!wanted || e.path().filename() != name) gone.push_back(e.path());
                for (const auto& g : gone) ok = fs::remove(g, ec) && ok;
                if (wanted && !fs::exists(own + "/" + name, ec)) {
                    fs::create_directories(own, ec);
                    ok = writeFile(own + "/" + name, tweaks::ipsOf(pack)) && ok;
                } else if (!wanted && fs::is_empty(own, ec) && !ec) {
                    fs::remove(own, ec);
                }
            }
            // Of versions that are gone.
            std::vector<std::string> old;
            for (const auto& e : fs::directory_iterator(folder, ec))
                if (e.path().extension() == ".txt" && e.path().string() != path && e.path().string() != toggles) old.push_back(e.path().string());
            tweaks::Tweaks nothing;
            for (const auto& file : old)
                if (std::string text; readFile(file, text) && tweaks::hasOurs(text)) ok = writeFile(file, tweaks::compose(text, nothing)) && ok;
            // Only if they were left empty.
            if (next.empty() && fs::is_empty(folder, ec) && !ec) {
                fs::remove(folder, ec);
                const std::string title = fs::path(folder).parent_path().string();
                if (fs::is_empty(title, ec) && !ec) fs::remove(title, ec);
            }
            switchu::commitSdCard("tweaks");
            DebugLog::log("[tweaks] %s %s written=%d", hexOf(id).c_str(), build.c_str(), ok ? 1 : 0);
            return ok;
        } catch (...) {
            return false;
        }
    };
    const auto work = [write = std::move(write), saved = m_tweakSaved]() { saved->store(write()); };
    try {
        m_tweakSave = m_core.threadPool().submit(work);
    } catch (...) { // no longer taking any: here
        work();
    }
}

void CardsHomeActivity::pollTweaks() {
    const auto over = [](const auto& f) { return f.valid() && f.wait_for(std::chrono::seconds(0)) == std::future_status::ready; };
    if (over(m_tweakSave)) {
        m_tweakSave.get();
        if (!m_tweakSaved->load()) {
            m_audio.playSfx(Sfx::ToggleOff);
            showToast(nxui::I18n::instance().tr("cards.tweaks_failed", "The tweaks could not be saved on the micro SD card"), "warning");
        }
    }
    if (over(m_tweakJob)) m_tweakJob.get();
    if (m_tweaks && !m_tweakJob.valid()) {
        if (!m_tweaks->shown) {
            m_tweaks->shown = true;
            if (m_sheet.isOpen() && !m_sheet.isClosing() && m_sheet.title() == nxui::I18n::instance().tr("cards.tweaks", "Graphics tweaks")) {
                showTweaks(-1);
                if (m_tweaks->moved) {
                    m_tweaks->dirty = true;
                    m_tweaks->saveAt = m_time;
                    showToast(nxui::I18n::instance().tr("cards.tweaks_moved", "The game was updated: your tweaks now use its new version"), "monitor");
                }
            }
        }
        if (m_tweaks->dirty && m_time >= m_tweaks->saveAt && !m_tweakSave.valid()) saveTweaks();
    }
    // The open game says which version it is; for the ones the list does not know.
    if (!m_tweakLearned && !m_tweakJob.valid() && m_time > 6.f) {
        m_tweakLearned = true;
        const std::uint64_t id = runningCardId();
        if ((id >> 56) == 0x01 && m_core.threadPool().acceptingTasks()) {
            try {
                m_tweakJob = m_core.threadPool().submit([id]() {
                    try { learn(id, installedVersion(id), openBuild(id)); } catch (...) {}
                });
            } catch (...) {}
        }
    }
}

/// `looking` too: this HOME, or this sheet, is over. A game that opens only waits for what is written.
void CardsHomeActivity::finishTweaks(bool looking) {
    if (looking && m_tweaks) m_tweaks->stop.store(true);
    if (looking && m_tweakJob.valid()) { m_tweakJob.wait(); m_tweakJob.get(); }
    if (m_tweakSave.valid()) { m_tweakSave.wait(); m_tweakSave.get(); }
    if (m_tweaks && m_tweaks->dirty) {
        saveTweaks();
        if (m_tweakSave.valid()) { m_tweakSave.wait(); m_tweakSave.get(); }
    }
}
#endif

} // namespace cards
