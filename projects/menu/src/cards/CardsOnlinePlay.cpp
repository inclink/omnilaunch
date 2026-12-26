// CardsHomeActivity, "Play with friends" of a ROM: make a room, on the internet
// (2.4) or only for this Wi-Fi (2.5), or go into the one another person made.
// RetroArch does the playing; here one only chooses, and the ROM opens already
// in the room (core/OnlineRooms). Friends are in CardsFriends.cpp.

#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsPages.hpp"
#include "cards/RetroSystems.hpp"
#include "core/DebugLog.hpp"
#include "home/HomeCore.hpp"
#include "widgets/OverlayDialog.hpp"
#include "services/NetRuntime.hpp"
#include <nxui/core/I18n.hpp>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#include <switch.h>

namespace cards {

namespace {
constexpr float kLookEvery = 8.f; // seconds between two looks at the list
constexpr float kWatchEvery = 60.f; // the same, only to see friends
constexpr int kFirstRoom = 5;     // its row in the sheet

// A card says the name of its game, not which version it is.
std::string withName(std::string text, const std::string& name) {
    if (const auto at = text.find("{name}"); at != std::string::npos)
        text.replace(at, 6, name);
    return text;
}

// The rooms on this Wi-Fi: everyone there is asked, and each RetroArch with one
// open answers. Half a second or so; the question goes three times (it may get
// lost in the air).
std::vector<online::Room> roomsNearby() {
    std::vector<online::Room> out;
    switchu::services::net::Guard net;
    if (!net) return out;
    const int fd = ::socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) return out;
    int yes = 1;
    ::setsockopt(fd, SOL_SOCKET, SO_BROADCAST, &yes, sizeof(yes));
    sockaddr_in to{};
    to.sin_family = AF_INET;
    to.sin_port = htons(online::kNearbyPort);
    to.sin_addr.s_addr = htonl(INADDR_BROADCAST);
    char data[1024];
    int answers = 0;
    for (int round = 0; round < 3; ++round) {
        if (::sendto(fd, online::kNearbyAsk, sizeof(online::kNearbyAsk), 0, reinterpret_cast<sockaddr*>(&to), sizeof(to)) < 0)
            break; // no network
        const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(200);
        while (answers < 100) {
            const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(until - std::chrono::steady_clock::now()).count();
            pollfd p{fd, POLLIN, 0};
            if (left <= 0 || ::poll(&p, 1, static_cast<int>(left)) <= 0) break;
            sockaddr_in from{};
            socklen_t size = sizeof(from);
            const auto n = ::recvfrom(fd, data, sizeof(data), 0, reinterpret_cast<sockaddr*>(&from), &size);
            if (n < 0) break;
            ++answers;
            const auto ip = ntohl(from.sin_addr.s_addr);
            char text[20];
            std::snprintf(text, sizeof(text), "%u.%u.%u.%u", static_cast<unsigned>(ip >> 24), static_cast<unsigned>(ip >> 16 & 255),
                          static_cast<unsigned>(ip >> 8 & 255), static_cast<unsigned>(ip & 255));
            online::Room r;
            if (online::parseNearby(data, static_cast<std::size_t>(n), text, r) && std::find(out.begin(), out.end(), r) == out.end())
                out.push_back(std::move(r));
        }
    }
    ::close(fd);
    return out;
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
    make.label = t.tr("cards.online_make", "Create an online room");
    make.detail = t.tr("cards.online_make_desc", "The other person joins from this same game");
    make.onA = [this]() { askHost(false); };
    rows.push_back(std::move(make));
    Row code;
    code.label = t.tr("cards.online_code", "Ask for a code");
    code.detail = t.tr("cards.online_code_desc", "Only those who have it can join");
    code.toggle = [this]() { return m_online.useCode; };
    code.onA = [this]() { m_online.useCode = !m_online.useCode; };
    rows.push_back(std::move(code));
    Row near;
    near.label = t.tr("cards.online_near", "Create a room on this Wi-Fi");
    near.detail = t.tr("cards.online_near_desc", "For consoles close by, without internet");
    near.onA = [this]() { askHost(true); };
    rows.push_back(std::move(near));
    Row pals;
    pals.label = t.tr("cards.friends_title", "Friends");
    pals.detail = t.tr("cards.friends_desc", "Know when they play retro games and join them");
    pals.opens = true;
    pals.onA = [this]() {
        openFriendsSheet(false);
        sheetBackTo([this]() { showOnlineSheet(3); });
    };
    rows.push_back(std::move(pals));
    Row title;
    title.header = true;
    title.label = t.tr("cards.online_rooms", "Rooms for this game");
    rows.push_back(std::move(title));
    const auto known = friends();
    for (const auto& r : m_online.rooms) {
        const online::Friend* who = online::friendOf(known, r);
        const std::string name = who ? who->name : online::plainName(r.host);
        Row one;
        one.label = name.empty() ? t.tr("cards.online_nameless", "No name") : name;
        one.detail = r.core + (r.nearby ? "  ·  " + t.tr("cards.online_here", "On this Wi-Fi") : std::string());
        const std::string value = who          ? t.tr("cards.friend", "Friend")
                                : r.password ? t.tr("cards.online_with_code", "With code")
                                             : t.tr("cards.online_open", "Open");
        one.value = [value]() { return value; };
        one.onA = [this, r]() {
            const auto all = friends();
            askJoin(r, online::friendOf(all, r));
        };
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
    m_sheet.open(t.tr("cards.online_title", "Play with friends"), {{std::string(), std::move(rows)}}, 0, row);
}

// The rooms of the ROM of the open sheet, out of all of them.
void CardsHomeActivity::takeOnlineAnswer(OnlinePlay::Answer a) {
    if (!onlineSheetOpen() || overlayActive(true))
        return;
    const retro::System* sys = retro::byPage(retro::pageOfRomPath(m_online.path));
    std::vector<const char*> cores;
    if (sys)
        for (const char* c : sys->cores)
            if (online::coreOf(c)) cores.push_back(c);
    auto rooms = online::roomsFor(a.rooms, m_online.path, cores);
    const auto known = friends();
    std::stable_partition(rooms.begin(), rooms.end(), [&known](const online::Room& r) { return online::friendOf(known, r) != nullptr; });
    // A failed look keeps the rooms that were there.
    if (a.state != OnlinePlay::Ready && rooms.empty() && !m_online.rooms.empty())
        return;
    if (a.state == m_online.state && rooms == m_online.rooms)
        return;
    m_online.state = a.state;
    // The one in focus stays in focus wherever it is now.
    int row = m_sheet.row();
    if (const int i = row - kFirstRoom; i >= 0) {
        row = 0;
        if (i < static_cast<int>(m_online.rooms.size())) {
            const online::Room was = m_online.rooms[static_cast<std::size_t>(i)];
            for (std::size_t k = 0; k < rooms.size(); ++k)
                if (rooms[k].address == was.address && rooms[k].port == was.port && rooms[k].session == was.session)
                    row = kFirstRoom + static_cast<int>(k);
        }
    }
    m_online.rooms = std::move(rooms);
    showOnlineSheet(row);
}

// Every frame: the list is looked at again while its sheet is open, so a room
// made after opening it shows up by itself; and now and then for the friends.
void CardsHomeActivity::pollOnlinePlay(float dt) {
    if (m_online.look.valid() && m_online.look.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        OnlinePlay::Answer a;
        try { a = m_online.look.get(); } catch (...) { a.state = OnlinePlay::Failed; }
        m_online.wait = kLookEvery;
        m_online.watchAt = m_time + kWatchEvery;
        tellFriendRooms(a.rooms, a.state == OnlinePlay::Ready);
        takeOnlineAnswer(std::move(a));
    }
    if (m_online.check.valid() && m_online.check.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        bool isNew = false;
        try { isNew = m_online.check.get(); } catch (...) {}
        const online::Start start = std::move(m_online.start);
        m_online.start = {};
        if (!m_lock.isLocked() && !m_launching && !m_leaving) {
            if (isNew) {
                launchOnlineRom(m_online.id, m_online.path, start);
            } else {
                DebugLog::log("[online] %s is too old (libnx before 4.10, or RetroArch before 1.17)", start.core.c_str());
                onlineNotice("cards.online_old_title", "Update RetroArch",
                             "cards.online_old_body", "This version closes when it connects. Install the latest nightly of RetroArch, with its cores, on both consoles.");
            }
        }
    }
    pollFriends();
    if (m_online.look.valid() || m_online.check.valid() || m_launching || m_leaving)
        return;
    if (onlineSheetOpen()) {
        m_online.wait -= dt;
        if (m_online.wait <= 0.f) lookForRooms();
    } else if (const auto& c = m_core.config().cards; m_time >= m_online.watchAt && c.friendNotices && !c.friends.empty() && rowInSight()) {
        lookForRooms();
    }
}

void CardsHomeActivity::lookForRooms() {
    if (!m_core.threadPool().acceptingTasks())
        return;
    net::NetService* service = &m_core.net();
    auto promise = std::make_shared<std::promise<OnlinePlay::Answer>>();
    m_online.look = promise->get_future();
    m_core.threadPool().submit([service, promise]() {
        OnlinePlay::Answer a;
        try {
            a.rooms = roomsNearby();
            const std::size_t near = a.rooms.size();
            if (!service->online()) {
                a.state = OnlinePlay::Offline;
            } else {
                net::Request req;
                req.url = online::kListUrl;
                req.timeoutMs = 8000;
                req.attempts = 1;
                const net::Response res = service->request(req);
                bool ok = false;
                if (res.ok()) {
                    auto far = online::parse(res.body, ok);
                    a.rooms.insert(a.rooms.end(), std::make_move_iterator(far.begin()), std::make_move_iterator(far.end()));
                }
                a.state = ok ? OnlinePlay::Ready : OnlinePlay::Failed;
                if (!ok)
                    DebugLog::log("[online] no list: HTTP %ld %s", res.status, res.error.c_str());
            }
            DebugLog::log("[online] rooms: %zu on this Wi-Fi, %zu in the list", near, a.rooms.size() - near);
        } catch (...) {
            a.state = OnlinePlay::Failed;
        }
        promise->set_value(std::move(a));
    });
}

// The ROM may be on another tab (a friend's notice), or only in its library.
bool CardsHomeActivity::launchOnlineRom(std::uint64_t id, const std::string& path, const online::Start& start) {
    if (m_catalog.indexOf(id) < 0) {
        const auto shown = pages::shown(m_core.config().cards);
        const int page = retro::pageOfRomPath(path);
        if (std::find(shown.begin(), shown.end(), page) != shown.end()) goToPage(page, 0);
    }
    if (const int at = m_catalog.indexOf(id); at >= 0) {
        m_selected = at;
        launchRom(m_catalog.at(at), &start);
        return true;
    }
    CardsCatalog::FileCard file;
    if (!m_catalog.findFile(path, file))
        return false;
    CardEntry card;
    card.app.titleId = file.id;
    card.app.title = file.title;
    card.isRom = true;
    card.romPage = file.romPage;
    card.romPath = file.path;
    launchRom(card, &start);
    return true;
}

bool CardsHomeActivity::onlineSheetOpen() const {
    return m_sheet.isOpen() && !m_sheet.isClosing() && m_online.id != 0 &&
           m_sheet.title() == nxui::I18n::instance().tr("cards.online_title", "Play with friends");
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

// To make one. Asks first, then opens the ROM.
void CardsHomeActivity::askHost(bool nearby) {
    auto& t = nxui::I18n::instance();
    const int at = m_catalog.indexOf(m_online.id);
    if (at < 0 || !m_userSelect || m_online.check.valid())
        return;
    if (!nearby && !m_core.net().online()) {
        showToast(t.tr("cards.net_offline", "No internet connection"), "wifi");
        return;
    }
    const std::string mine = myFriendCode();
    const std::string me = settingsProfile().name;
    const std::string code = !nearby && m_online.useCode ? online::roomCode(mine) : std::string();
    const auto start = online::host(onlineCore(m_catalog.at(at)), online::roomName(me, mine), code, nearby);
    const std::string make = nearby ? t.tr("cards.online_near", "Create a room on this Wi-Fi") : t.tr("cards.online_make", "Create an online room");
    std::string body;
    if (nearby)
        body = t.tr("cards.online_near_body", "On the other console, this same game shows your room. Up to 4 people, if the game allows it.");
    else
        body = (code.empty() ? t.tr("cards.online_make_open", "Anyone can join.")
                             : t.tr("cards.online_make_code", "Give it to the other person. Whoever has you as a friend already sees it.")) + "\n" +
               withName(t.tr("cards.online_public", "The room is shown as {name} in RetroArch's public list."), me);
    m_audio.playSfx(Sfx::ModalShow);
    m_userSelect->show(code.empty() ? make : t.tr("cards.online_code_is", "Code") + ": " + code, body,
                       {{t.tr("button.cancel", "Cancel"), []() {}, true},
                        {t.tr("cards.online_go", "Create"), [this, start]() { beginOnline(start); }, true}},
                       1, {});
    focusManager().setFocus(m_userSelect.get());
}

// Into someone's. `who`: the friend it belongs to, if it is one.
void CardsHomeActivity::askJoin(const online::Room& r, const online::Friend* who) {
    auto& t = nxui::I18n::instance();
    const online::Core* wanted = online::coreNamed(r.core);
    if (!wanted || !m_userSelect || m_online.check.valid())
        return;
    // The same emulator as the room's, even if this ROM opens with another.
    const std::string core = std::string("sdmc:/retroarch/cores/") + wanted->file + "_libretro_libnx.nro";
    std::error_code ec;
    m_audio.playSfx(Sfx::ModalShow);
    if (!std::filesystem::is_regular_file(core, ec)) {
        m_userSelect->show(t.tr("cards.retro_no_core_title", "Emulator not installed"),
                           t.tr("cards.retro_no_core_body",
                                "Copy RetroArch to the micro SD card, with this core in /retroarch/cores/:") +
                               "\n" + wanted->file + "_libretro_libnx.nro",
                           {{t.tr("button.ok", "OK"), []() {}, true}}, 0, {});
        focusManager().setFocus(m_userSelect.get());
        return;
    }
    const auto start = online::join(core, online::roomName(settingsProfile().name, myFriendCode()), r);
    const std::string name = who ? who->name : online::plainName(r.host);
    std::string body;
    if (r.password)
        body = (who ? t.tr("cards.friend_code_is", "RetroArch will ask for this code:") + " " + online::roomCode(who->code)
                    : t.tr("cards.online_join_code", "RetroArch will ask for the code.")) + "\n";
    body += t.tr("cards.online_join_save", "Your saved game does not change.");
    m_userSelect->show(withName(t.tr("cards.online_join_title", "Join {name}"), name.empty() ? t.tr("cards.online_nameless", "No name") : name), body,
                       {{t.tr("button.cancel", "Cancel"), []() {}, true},
                        {t.tr("cards.online_join", "Join"), [this, start]() { beginOnline(start); }, true}},
                       1, {});
    focusManager().setFocus(m_userSelect.get());
}

// The emulator is looked at first (its file is large): an old one would close
// at once.
void CardsHomeActivity::beginOnline(const online::Start& start) {
    m_cardOptReturn.valid = false;
    if (m_sheet.isOpen())
        m_sheet.close();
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
}

} // namespace cards
