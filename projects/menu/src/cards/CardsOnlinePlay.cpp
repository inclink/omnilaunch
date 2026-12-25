// CardsHomeActivity, "Play online" of a ROM (version 2.4): make a room or go
// into the one another person made. RetroArch does the playing; here one only
// chooses, and the ROM opens already in the room (core/OnlineRooms).

#include "cards/CardsHomeActivity.hpp"
#include "cards/RetroSystems.hpp"
#include "core/DebugLog.hpp"
#include "home/HomeCore.hpp"
#include "widgets/OverlayDialog.hpp"
#include <nxui/core/I18n.hpp>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <switch.h>

namespace cards {

namespace {
constexpr float kLookEvery = 8.f; // seconds between two looks at the list

// A card says the name of its game, not which version it is.
std::string withName(std::string text, const std::string& name) {
    if (const auto at = text.find("{name}"); at != std::string::npos)
        text.replace(at, 6, name);
    return text;
}
} // namespace

// The emulator to make a room with, "" if this ROM cannot be played online.
std::string CardsHomeActivity::onlineCore(const CardEntry& card) const {
    const retro::System* sys = card.isRom ? retro::byPage(card.romPage) : nullptr;
    // GBA: two people would share one console and one screen.
    if (!sys || sys->page == 12)
        return {};
    const std::string core = retro::coreFor(*sys, card.romPath);
    return online::coreOf(core) ? core : std::string();
}

void CardsHomeActivity::openOnlinePlay(std::uint64_t titleId) {
    const int at = m_catalog.indexOf(titleId);
    if (at < 0 || m_online.check.valid() || onlineCore(m_catalog.at(at)).empty())
        return;
    m_online.id = titleId;
    m_online.path = m_catalog.at(at).romPath;
    m_online.rooms.clear();
    m_online.state = OnlinePlay::Looking;
    m_online.wait = 0.f;
    showOnlineSheet(0);
}

void CardsHomeActivity::showOnlineSheet(int row) {
    using Row = CardsSheet::Row;
    auto& t = nxui::I18n::instance();
    std::vector<Row> rows;
    Row make;
    make.label = t.tr("cards.online_make", "Create a room");
    make.detail = t.tr("cards.online_make_desc", "The other person joins from this same game");
    make.onA = [this]() { startOnline(-1); };
    rows.push_back(std::move(make));
    Row code;
    code.label = t.tr("cards.online_code", "Ask for a code");
    code.detail = t.tr("cards.online_code_desc", "Only those who have it can join");
    code.toggle = [this]() { return m_online.useCode; };
    code.onA = [this]() { m_online.useCode = !m_online.useCode; };
    rows.push_back(std::move(code));
    Row title;
    title.header = true;
    title.label = t.tr("cards.online_rooms", "Rooms for this game");
    rows.push_back(std::move(title));
    for (std::size_t i = 0; i < m_online.rooms.size(); ++i) {
        const auto& r = m_online.rooms[i];
        Row one;
        one.label = r.host.empty() ? t.tr("cards.online_nameless", "No name") : r.host;
        one.detail = r.core;
        const std::string value = r.password ? t.tr("cards.online_with_code", "With code") : t.tr("cards.online_open", "Open");
        one.value = [value]() { return value; };
        one.onA = [this, i]() { startOnline(static_cast<int>(i)); };
        one.opens = true;
        rows.push_back(std::move(one));
    }
    if (m_online.rooms.empty()) {
        Row none;
        none.enabled = false;
        none.label = m_online.state == OnlinePlay::Looking ? t.tr("cards.online_looking", "Searching...")
                   : m_online.state == OnlinePlay::Offline ? t.tr("cards.net_offline", "No internet connection")
                   : m_online.state == OnlinePlay::Failed  ? t.tr("cards.online_list_failed", "The list of rooms does not respond")
                                                           : t.tr("cards.online_none", "No rooms yet");
        rows.push_back(std::move(none));
    }
    m_sheet.open(t.tr("cards.online_title", "Play online"), {{std::string(), std::move(rows)}}, 0, row);
}

// Every frame: the list is looked at again while its sheet is open, so a room
// made after opening it shows up by itself.
void CardsHomeActivity::pollOnlinePlay(float dt) {
    if (m_online.look.valid() && m_online.look.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        OnlinePlay::Answer a;
        try { a = m_online.look.get(); } catch (...) { a.state = OnlinePlay::Failed; }
        m_online.wait = kLookEvery;
        if (a.path == m_online.path && onlineSheetOpen() && !overlayActive(true)) {
            // A failed look keeps the rooms that were there.
            const bool keep = a.state != OnlinePlay::Ready && !m_online.rooms.empty();
            if (!keep && (a.state != m_online.state || a.rooms != m_online.rooms)) {
                m_online.state = a.state;
                // The one in focus stays in focus wherever it is now.
                int row = m_sheet.row();
                if (const int i = row - 3; i >= 0 && i < static_cast<int>(m_online.rooms.size())) {
                    const online::Room was = m_online.rooms[static_cast<std::size_t>(i)];
                    row = 0;
                    for (std::size_t k = 0; k < a.rooms.size(); ++k)
                        if (a.rooms[k].address == was.address && a.rooms[k].port == was.port && a.rooms[k].session == was.session)
                            row = 3 + static_cast<int>(k);
                } else if (row > 1) {
                    row = 0;
                }
                m_online.rooms = std::move(a.rooms);
                showOnlineSheet(row);
            }
        }
    }
    if (m_online.check.valid() && m_online.check.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        bool isNew = false;
        try { isNew = m_online.check.get(); } catch (...) {}
        const online::Start start = std::move(m_online.start);
        m_online.start = {};
        const int at = m_catalog.indexOf(m_online.id);
        if (at >= 0 && !m_lock.isLocked() && !m_launching && !m_leaving) {
            if (isNew) {
                m_selected = at;
                launchRom(m_catalog.at(at), &start);
            } else {
                DebugLog::log("[online] %s is too old (libnx before 4.10, or RetroArch before 1.17)", start.core.c_str());
                onlineNotice("cards.online_old_title", "Update RetroArch",
                             "cards.online_old_body", "This version closes when it connects. Install the latest nightly of RetroArch, with its cores, on both consoles.");
            }
        }
    }
    if (!onlineSheetOpen() || m_online.look.valid())
        return;
    m_online.wait -= dt;
    if (m_online.wait > 0.f || !m_core.threadPool().acceptingTasks())
        return;
    const retro::System* sys = retro::byPage(retro::pageOfRomPath(m_online.path));
    std::vector<const char*> cores;
    if (sys)
        for (const char* c : sys->cores)
            if (online::coreOf(c)) cores.push_back(c);
    net::NetService* service = &m_core.net();
    auto promise = std::make_shared<std::promise<OnlinePlay::Answer>>();
    m_online.look = promise->get_future();
    m_core.threadPool().submit([service, promise, cores, path = m_online.path]() {
        OnlinePlay::Answer a;
        a.path = path;
        try {
            if (!service->online()) {
                a.state = OnlinePlay::Offline;
            } else {
                net::Request req;
                req.url = online::kListUrl;
                req.timeoutMs = 8000;
                req.attempts = 1;
                const net::Response res = service->request(req);
                bool ok = false;
                std::vector<online::Room> all;
                if (res.ok())
                    all = online::parse(res.body, ok);
                a.rooms = online::roomsFor(all, path, cores);
                a.state = ok ? OnlinePlay::Ready : OnlinePlay::Failed;
                if (ok)
                    DebugLog::log("[online] %zu rooms in the list, %zu of this game", all.size(), a.rooms.size());
                else
                    DebugLog::log("[online] no list: HTTP %ld %s", res.status, res.error.c_str());
            }
        } catch (...) {
            a.state = OnlinePlay::Failed;
        }
        promise->set_value(std::move(a));
    });
}

bool CardsHomeActivity::onlineSheetOpen() const {
    return m_sheet.isOpen() && !m_sheet.isClosing() && m_online.id != 0 &&
           m_sheet.title() == nxui::I18n::instance().tr("cards.online_title", "Play online");
}

void CardsHomeActivity::waitOnlinePlay() {
    if (m_online.look.valid()) m_online.look.wait();
    if (m_online.check.valid()) m_online.check.wait();
}

void CardsHomeActivity::onlineNotice(const char* title, const char* titleText, const char* body, const char* bodyText) {
    if (!m_userSelect)
        return;
    auto& t = nxui::I18n::instance();
    m_audio.playSfx(Sfx::ModalShow);
    m_userSelect->show(t.tr(title, titleText), t.tr(body, bodyText), {{t.tr("button.ok", "OK"), []() {}, true}}, 0, {});
    focusManager().setFocus(m_userSelect.get());
}

// `room`: which of the list, -1 to make one. Asks first, then opens the ROM.
void CardsHomeActivity::startOnline(int room) {
    auto& t = nxui::I18n::instance();
    const int at = m_catalog.indexOf(m_online.id);
    if (at < 0 || !m_userSelect || m_online.check.valid())
        return;
    if (!m_core.net().online()) {
        showToast(t.tr("cards.net_offline", "No internet connection"), "wifi");
        return;
    }
    const CardEntry& card = m_catalog.at(at);
    const std::string me = settingsProfile().name;
    online::Start start;
    std::string title, body, go;
    if (room < 0) {
        std::string code;
        if (m_online.useCode) {
            u32 n = 0;
            randomGet(&n, sizeof(n));
            char digits[8];
            std::snprintf(digits, sizeof(digits), "%04u", static_cast<unsigned>(n % 10000));
            code = digits;
        }
        start = online::host(onlineCore(card), me, code);
        title = code.empty() ? t.tr("cards.online_make", "Create a room") : t.tr("cards.online_code_is", "Code") + ": " + code;
        body = (code.empty() ? t.tr("cards.online_make_open", "Anyone can join.")
                             : t.tr("cards.online_make_code", "Give it to the other person.")) + "\n" +
               withName(t.tr("cards.online_public", "The room is shown as {name} in RetroArch's public list."), me);
        go = t.tr("cards.online_make", "Create a room");
    } else {
        if (room >= static_cast<int>(m_online.rooms.size()))
            return;
        const online::Room r = m_online.rooms[static_cast<std::size_t>(room)];
        const online::Core* wanted = online::coreNamed(r.core);
        if (!wanted)
            return;
        // The same emulator as the room's, even if this ROM opens with another.
        const std::string core = std::string("sdmc:/retroarch/cores/") + wanted->file + "_libretro_libnx.nro";
        std::error_code ec;
        if (!std::filesystem::is_regular_file(core, ec)) {
            m_audio.playSfx(Sfx::ModalShow);
            m_userSelect->show(t.tr("cards.retro_no_core_title", "Emulator not installed"),
                               t.tr("cards.retro_no_core_body",
                                    "Copy RetroArch to the micro SD card, with this core in /retroarch/cores/:") +
                                   "\n" + wanted->file + "_libretro_libnx.nro",
                               {{t.tr("button.ok", "OK"), []() {}, true}}, 0, {});
            focusManager().setFocus(m_userSelect.get());
            return;
        }
        start = online::join(core, me, r);
        title = withName(t.tr("cards.online_join_title", "Join {name}"),
                         r.host.empty() ? t.tr("cards.online_nameless", "No name") : r.host);
        body = (r.password ? t.tr("cards.online_join_code", "RetroArch will ask for the code.") + "\n" : std::string()) +
               t.tr("cards.online_join_save", "Your saved game does not change.");
        go = t.tr("cards.online_join", "Join");
    }
    m_audio.playSfx(Sfx::ModalShow);
    m_userSelect->show(title, body,
                       {{t.tr("button.cancel", "Cancel"), []() {}, true},
                        {go, [this, start]() {
                             m_cardOptReturn.valid = false;
                             m_sheet.close();
                             // The emulator is looked at first (its file is
                             // large): an old one would close at once.
                             m_online.start = start;
                             showToast(nxui::I18n::instance().tr("cards.online_wait", "Preparing the game..."), "friends");
                             auto promise = std::make_shared<std::promise<bool>>();
                             m_online.check = promise->get_future();
                             try {
                                 m_core.threadPool().submit([promise, core = start.core]() {
                                     bool isNew = false;
                                     try { isNew = online::coreIsNew(core); } catch (...) {}
                                     promise->set_value(isNew);
                                 });
                             } catch (...) {
                                 m_online.check = {};
                             }
                         }, true}},
                       1, {});
    focusManager().setFocus(m_userSelect.get());
}

} // namespace cards
