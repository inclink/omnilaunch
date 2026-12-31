// CardsHomeActivity, mods of a Switch game (5.2), from the + menu: the ones that are
// in mods/<game>/ on the card, each one with its switch. What they are and how they
// are put in and taken out: core/GameMods. A .zip is unpacked beside itself the first
// time it is turned on.
#include "cards/CardsHomeActivity.hpp"
#include "core/DebugLog.hpp"
#include "core/GameMods.hpp"
#include "home/HomeCore.hpp"
#include "launcher/AppletLauncher.hpp"
#include "themeshop/ZipReader.hpp"
#include "widgets/OverlayDialog.hpp"
#include <nxui/core/I18n.hpp>
#include <nxui/core/ThreadPool.hpp>
#include <switchu/sd_commit.hpp>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <utility>

namespace cards {

#ifdef SWITCHU_MENU
struct CardsHomeActivity::ModSheet {
    std::uint64_t id = 0;
    std::vector<std::string> names; // here, and in English
    mods::Found all, fresh;         // fresh: what the job finds, until it is over
    std::atomic<bool> stop{false};
    std::atomic<int> percent{-1};   // of the one that is being copied
    int working = -1;               // which one
    bool looking = false, looked = false;
    // What the job says when it is over.
    mods::Result result = mods::Result::Ok;
    std::string where;
    bool turned = false, unpack = false;
    int row = -1;
};

namespace {
const mods::Roots kRoots;

std::string sizeOf(std::uint64_t bytes) {
    char b[32];
    const double mb = static_cast<double>(bytes) / (1024.0 * 1024.0);
    if (mb >= 1024) std::snprintf(b, sizeof(b), "%.1f GB", mb / 1024);
    else if (mb >= 1) std::snprintf(b, sizeof(b), "%.0f MB", mb);
    else std::snprintf(b, sizeof(b), "%.0f KB", std::max(1.0, static_cast<double>(bytes) / 1024.0));
    return b;
}
/// "sdmc:/mods/Game" as it is seen from a computer.
std::string shown(const std::string& path) { return path.rfind("sdmc:/", 0) == 0 ? path.substr(6) : path; }

std::string about(const mods::Mod& m) {
    auto& t = nxui::I18n::instance();
    std::string s;
    const auto add = [&s](const std::string& w) { s += (s.empty() ? "" : " · ") + w; };
    if (m.kind == mods::Mod::Kind::Closed) return t.tr("cards.mods_closed", "Has to be unpacked on a computer: only folders and .zip open here");
    if (m.kind == mods::Mod::Kind::Zip) add(".zip");
    if (m.what & mods::Files) add(t.tr("cards.mods_files", "Files of the game"));
    if (m.what & mods::Program) add(t.tr("cards.mods_program", "Program"));
    if (m.what & mods::Cheats) add(t.tr("cards.mods_cheats", "Cheats"));
    if (m.size) add(sizeOf(m.size));
    return s;
}
} // namespace

void CardsHomeActivity::openMods(std::uint64_t titleId, std::vector<std::string> names) {
    finishMods();
    if (!m_core.threadPool().acceptingTasks()) return;
    m_mods = std::make_shared<ModSheet>();
    m_mods->id = titleId;
    m_mods->names = std::move(names);
    auto& t = nxui::I18n::instance();
    CardsSheet::Row wait;
    wait.label = t.tr("cards.mods_looking", "Looking in the card");
    wait.busy = []() { return true; };
    m_sheet.open(t.tr("cards.mods", "Mods"), {{std::string(), {std::move(wait)}}});
    lookForMods();
}

void CardsHomeActivity::lookForMods() {
    const auto m = m_mods;
    m->looking = true;
    try {
        m_modJob = m_core.threadPool().submit([m]() {
            try {
                mods::mend(kRoots, m->id);
                m->fresh = mods::look(kRoots, m->id, m->names);
                DebugLog::log("[mods] %016llX: %d in %s, by hand %d", static_cast<unsigned long long>(m->id), static_cast<int>(m->fresh.mods.size()), m->fresh.folder.c_str(), m->fresh.byHand ? 1 : 0);
            } catch (...) {}
        });
    } catch (...) { m->looking = false; }
}

void CardsHomeActivity::showMods(int row) {
    using Row = CardsSheet::Row;
    auto& t = nxui::I18n::instance();
    const auto m = m_mods;
    std::vector<Row> rows;
    const auto say = [&rows](std::string label, std::string detail) {
        Row r;
        r.label = std::move(label);
        r.detail = std::move(detail);
        rows.push_back(std::move(r));
    };
    if (isRunningCard(m->id)) say(t.tr("cards.tweaks_restart", "The game is open"), t.tr("cards.mods_close_game", "Close it to turn mods on or off."));
    if (m->all.byHand) say(t.tr("cards.mods_by_hand", "This game has files put by hand"), t.tr("cards.mods_by_hand_desc", "They are in atmosphere/contents and are not modified."));
    for (std::size_t i = 0; i < m->all.mods.size(); ++i) {
        const auto& mod = m->all.mods[i];
        Row r;
        r.label = mod.name;
        r.detail = about(mod);
        if (mod.kind == mods::Mod::Kind::Closed) {
            r.active = []() { return false; };
        } else if (m->working == static_cast<int>(i)) {
            r.value = [m]() { const int p = m->percent.load(); return p < 0 ? std::string() : std::to_string(p) + " %"; };
            r.busy = [m]() { return m->percent.load() < 0; };
        } else {
            r.toggle = [m, i]() { return i < m->all.mods.size() && m->all.mods[i].on; };
            r.active = [m]() { return m->working < 0; };
            r.onA = [this, i]() { setMod(i, false); };
        }
        rows.push_back(std::move(r));
    }
    if (m->all.mods.empty()) say(t.tr("cards.mods_none", "There are none for this game"), t.tr("cards.mods_none_desc", "They are added from a computer or a phone, in the folder below."));
    Row head;
    head.header = true;
    head.enabled = false;
    head.label = t.tr("cards.mods_add", "Add");
    rows.push_back(std::move(head));
    Row where;
    where.label = t.tr("cards.mods_folder", "Folder of this game");
    where.detail = shown(m->all.folder);
    where.active = [m]() { return m->working < 0; };
    std::error_code ec;
    const bool there = std::filesystem::exists(m->all.folder, ec);
    where.value = [there]() { return there ? nxui::I18n::instance().tr("cards.mods_again", "Look again") : nxui::I18n::instance().tr("cards.mods_make", "Create"); };
    where.onA = [this, m, there]() {
        auto& i18n = nxui::I18n::instance();
        if (!there) {
            std::error_code e;
            std::filesystem::create_directories(m->all.folder, e);
            showToast(e ? i18n.tr("cards.mods_make_failed", "The folder could not be created") : i18n.tr("cards.mods_made", "Folder created: each mod goes in its own folder, or as a .zip"), "puzzle");
        }
        if (!m_modJob.valid()) lookForMods();
    };
    rows.push_back(std::move(where));
    if (row < 0) row = static_cast<int>(std::find_if(rows.begin(), rows.end(), [](const Row& r) { return static_cast<bool>(r.onA); }) - rows.begin());
    m_sheet.open(t.tr("cards.mods", "Mods"), {{std::string(), std::move(rows)}}, 0, row);
}

void CardsHomeActivity::setMod(std::size_t index, bool sure) {
    auto& t = nxui::I18n::instance();
    const auto m = m_mods;
    if (m->working >= 0 || m_modJob.valid() || index >= m->all.mods.size()) return;
    if (isRunningCard(m->id)) {
        m_audio.playSfx(Sfx::ToggleOff);
        showToast(t.tr("cards.mods_close_game", "Close it to turn mods on or off."), "warning");
        return;
    }
    const mods::Mod& mod = m->all.mods[index];
    if (mod.on) { workMod(index, {}); return; }
    const auto ask = [&](const std::string& title, const std::string& body, const std::string& go, std::function<void()> then) {
        if (!m_userSelect) { then(); return; }
        m_audio.playSfx(Sfx::ModalShow);
        m_userSelect->show(title, body, {{t.tr("button.cancel", "Cancel"), []() {}, true}, {go, std::move(then), true}}, 1, {});
        focusManager().setFocus(m_userSelect.get());
    };
    if (!m_core.config().cards.modsSaid) { // the first time, before and not after
        ask(t.tr("cards.mods_first", "Before using mods"),
            t.tr("cards.mods_first_body", "They are made by the community and replace files of the game while they are on. Do not use them in online games: Nintendo may ban the console.\n\n"
                                          "Each one is for a version of the game: after an update it may fail. If the game does not open, turn it off here."),
            t.tr("cards.mods_first_go", "Use mods"), [this, index]() {
                m_core.config().cards.modsSaid = true;
                saveConfig("cards mods");
                setMod(index, false);
            });
        return;
    }
    std::vector<std::string> shared = mods::sharedWith(kRoots, m->id, mod);
    if (!shared.empty() && !sure) {
        std::string names;
        for (const auto& s : shared) names += (names.empty() ? "" : ", ") + s;
        ask(t.tr("cards.mods_shared", "They change the same"), t.tr("cards.mods_shared_body", "It cannot be on together with: ") + names, t.tr("cards.mods_shared_go", "Change them"), [this, index]() { setMod(index, true); });
        return;
    }
    workMod(index, std::move(shared));
}

// The copy, away from the frame. A .zip is only unpacked here; it is looked at again
// and turned on when that is done.
void CardsHomeActivity::workMod(std::size_t index, std::vector<std::string> off) {
    const auto m = m_mods;
    m->working = static_cast<int>(index);
    m->percent = -1;
    m->stop = false;
    m->turned = m->unpack = false;
    m->row = m_sheet.row();
    auto work = [m, off = std::move(off), mod = m->all.mods[index]]() {
        using mods::Result;
        Result res = Result::Failed;
        std::string where;
        try {
            if (mod.on) {
                res = mods::turnOff(kRoots, m->id, mod.name) ? Result::Ok : Result::Failed;
            } else if (mod.kind == mods::Mod::Kind::Zip) {
                m->unpack = true;
                const std::filesystem::path zip = mod.path, into = zip.parent_path() / mod.name, part = zip.parent_path() / (".unpacking-" + mod.name);
                std::error_code ec;
                std::filesystem::remove_all(part, ec);
                themeshop::ZipExtractPolicy any;
                any.allowExecutablePayload = true;
                const auto got = themeshop::extractZipFile(zip.string(), part.string(), [&m](int n, int of) { m->percent = of > 0 ? n * 100 / of : 0; }, any);
                if (got.success) std::filesystem::rename(part, into, ec);
                if (!got.success || ec) std::filesystem::remove_all(part, ec);
                else res = Result::Ok;
                where = got.error;
            } else {
                for (const auto& o : off) mods::turnOff(kRoots, m->id, o);
                mods::Work w;
                w.stop = &m->stop;
                w.progress = [&m](std::uint64_t done, std::uint64_t of) { m->percent = of ? static_cast<int>(done * 100 / of) : 0; };
                res = mods::turnOn(kRoots, m->id, mod, w, &where);
                m->turned = res == Result::Ok;
            }
            switchu::commitSdCard("mods");
        } catch (...) { res = Result::Failed; }
        DebugLog::log("[mods] %016llX %s on=%d result=%d %s", static_cast<unsigned long long>(m->id), mod.name.c_str(), mod.on ? 0 : 1, static_cast<int>(res), where.c_str());
        m->result = res;
        m->where = where;
    };
    try {
        m_modJob = m_core.threadPool().submit(std::move(work));
    } catch (...) { m->working = -1; return; }
    if (m_sheet.isOpen()) showMods(m->row);
}

void CardsHomeActivity::pollMods() {
    if (!m_modJob.valid() || m_modJob.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    m_modJob.get();
    if (!m_mods) return;
    auto& t = nxui::I18n::instance();
    const auto m = m_mods;
    const bool seen = m_sheet.isOpen() && !m_sheet.isClosing() && m_sheet.title() == t.tr("cards.mods", "Mods");
    if (m->looking) {
        m->looking = false;
        m->all = std::move(m->fresh);
        if (m->unpack && m->result == mods::Result::Ok) { // from its .zip: on, if it was for this game
            m->unpack = false;
            const auto it = std::find_if(m->all.mods.begin(), m->all.mods.end(), [&](const mods::Mod& x) { return x.name == m->where && x.kind == mods::Mod::Kind::Folder; });
            if (it != m->all.mods.end()) {
                if (seen) showMods(m->row);
                setMod(static_cast<std::size_t>(it - m->all.mods.begin()), false);
                return;
            }
            m_audio.playSfx(Sfx::ToggleOff);
            showToast(t.tr("cards.mods_not_this", "It has nothing for this game"), "warning");
        }
        if (seen) showMods(std::exchange(m->looked, true) ? m->row : -1);
        return;
    }
    if (m->working < 0) return;
    const std::string name = m->all.mods[static_cast<std::size_t>(m->working)].name;
    m->working = -1;
    if (m->result != mods::Result::Ok) {
        m_audio.playSfx(Sfx::ToggleOff);
        switch (m->result) {
        case mods::Result::Cancelled: break;
        case mods::Result::Space: showToast(t.tr("cards.mods_space", "There is not enough space on the card"), "warning"); break;
        case mods::Result::Taken: showToast(t.tr("cards.mods_taken", "There is already a file put by hand in its place: ") + m->where.substr(m->where.rfind('/') + 1), "warning"); break;
        default: showToast(m->unpack ? t.tr("cards.mods_zip_failed", "The .zip could not be opened: unpack it on a computer") : t.tr("cards.mods_failed", "The mod could not be changed"), "warning"); break;
        }
    } else if (m->unpack) {
        m->where = name;
    } else {
        showToast(name + ": " + (m->turned ? t.tr("cards.mods_on", "on") : t.tr("cards.mods_off", "off")), "puzzle");
    }
    lookForMods();
    if (seen) showMods(m->row);
}

/// This HOME is over, or a game opens: a copy half done is taken back, never left so.
void CardsHomeActivity::finishMods(std::uint64_t opening) {
    if (m_mods) m_mods->stop.store(true);
    if (m_modJob.valid()) { m_modJob.wait(); m_modJob.get(); }
    if (m_mods) { m_mods->working = -1; m_mods->looking = false; }
    if (opening) try { mods::mend(kRoots, opening); } catch (...) {} // and one cut by a power loss
}
#endif

} // namespace cards
