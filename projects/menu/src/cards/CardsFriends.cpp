// CardsHomeActivity, friends (version 2.5): their codes, and the notice when
// one has a room open, with a button to go in (core/Friends.hpp says how a
// friend is known without a server).

#include "cards/CardsHomeActivity.hpp"
#include "cards/RetroSystems.hpp"
#include "core/DebugLog.hpp"
#include "home/HomeCore.hpp"
#include "widgets/OverlayDialog.hpp"
#include <nxui/core/I18n.hpp>
#include <algorithm>
#include <cstring>
#include <fstream>
#include <switch.h>

namespace cards {

namespace {
// The menu starts again after each game: without this it would tell the same
// room twice.
constexpr const char* kSaid = "sdmc:/config/OmniLaunch/friend_rooms.txt";

std::string withName(std::string text, const std::string& name) {
    if (const auto at = text.find("{name}"); at != std::string::npos) text.replace(at, 6, name);
    return text;
}

std::string trimmed(const std::string& s, std::size_t most) {
    std::string out;
    for (const char c : s)
        if (static_cast<unsigned char>(c) >= 0x20 && c != 0x7f) out += c;
    while (!out.empty() && out.front() == ' ') out.erase(0, 1);
    if (out.size() > most) {
        std::size_t n = most;
        while (n > 0 && (static_cast<unsigned char>(out[n]) & 0xC0) == 0x80) --n;
        out.resize(n);
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

std::string keyOf(const online::Room& r) {
    return r.address + ":" + std::to_string(r.port) + " " + r.session + " " + r.host + " " + trimmed(r.game, 120);
}
} // namespace

const std::string& CardsHomeActivity::myFriendCode() {
    std::string& code = m_core.config().cards.friendCode;
    if (online::readCode(code).empty()) {
        u64 random = 0;
        randomGet(&random, sizeof(random));
        code = online::makeCode(random);
        saveConfig("friend code");
    }
    return code;
}

std::vector<online::Friend> CardsHomeActivity::friends() const {
    std::vector<online::Friend> out;
    online::Friend f;
    for (const auto& s : m_core.config().cards.friends)
        if (online::unpack(s, f)) out.push_back(f);
    return out;
}

void CardsHomeActivity::openFriendsSheet(bool fromSettings, int row) {
    using Row = CardsSheet::Row;
    auto& t = nxui::I18n::instance();
    const std::string mine = myFriendCode();
    std::vector<Row> rows;
    Row beta; // the rows after it count from 1
    beta.header = true;
    beta.enabled = false;
    beta.label = t.tr("cards.friends_beta", "Beta: still being tested, it may fail or change");
    rows.push_back(std::move(beta));
    Row code;
    code.label = t.tr("cards.friends_mine", "My code");
    code.detail = t.tr("cards.friends_mine_desc", "Give it to your friends");
    code.value = [mine]() { return online::showCode(mine); };
    code.onA = [this]() { askNewCode(); };
    rows.push_back(std::move(code));
    Row notify;
    notify.label = t.tr("cards.friends_notify", "Tell me when they play");
    notify.detail = t.tr("cards.friends_notify_desc", "When they open a room");
    notify.toggle = [this]() { return m_core.config().cards.friendNotices; };
    notify.onA = [this]() {
        bool& on = m_core.config().cards.friendNotices;
        on = !on;
        saveConfig("friend notices");
    };
    rows.push_back(std::move(notify));
    Row add;
    add.label = t.tr("cards.friends_add", "Add a friend");
    add.detail = t.tr("cards.friends_add_desc", "With the code of their console");
    add.onA = [this]() { addFriend(); };
    rows.push_back(std::move(add));
    Row title;
    title.header = true;
    title.label = t.tr("cards.friends_list", "My friends");
    rows.push_back(std::move(title));
    const auto all = friends();
    for (const auto& f : all) {
        Row one;
        one.label = f.name;
        one.value = [c = f.code]() { return online::showCode(c); };
        one.onA = [this, c = f.code]() { askForgetFriend(c); };
        rows.push_back(std::move(one));
    }
    if (all.empty()) {
        Row none;
        none.enabled = false;
        none.label = t.tr("cards.friends_none", "No friends yet");
        rows.push_back(std::move(none));
    }
    const std::string name = t.tr("cards.friends_title", "Friends");
    if (fromSettings)
        openSubSheet(name, {{std::string(), std::move(rows)}});
    else
        m_sheet.open(name, {{std::string(), std::move(rows)}}, 0, row);
}

void CardsHomeActivity::addFriend() {
    auto& t = nxui::I18n::instance();
    requestText(t.tr("cards.friends_type", "Your friend's code"), t.tr("cards.friends_type_desc", "8 letters and numbers, like K7Q2-M8XD"),
                std::string(), [this](const std::string& typed) {
                    auto& i = nxui::I18n::instance();
                    if (typed.empty())
                        return;
                    const std::string code = online::readCode(typed);
                    const auto all = friends();
                    if (code.empty())
                        showToast(i.tr("cards.friends_bad", "That code is not valid"), "friends");
                    else if (code == myFriendCode())
                        showToast(i.tr("cards.friends_self", "That is your own code"), "friends");
                    else if (std::any_of(all.begin(), all.end(), [&code](const online::Friend& f) { return f.code == code; }))
                        showToast(i.tr("cards.friends_have", "Already your friend"), "friends");
                    else
                        m_online.newFriend = code; // the keyboard opens again once this one closed
                }, 9);
}

void CardsHomeActivity::nameFriend(const std::string& code) {
    auto& t = nxui::I18n::instance();
    requestText(t.tr("cards.friends_name", "Your friend's name"), online::showCode(code), std::string(),
                [this, code](const std::string& typed) {
                    std::string name = trimmed(typed, 30);
                    if (name.empty()) name = online::showCode(code);
                    m_core.config().cards.friends.push_back(online::pack({code, name}));
                    saveConfig("friend added");
                    showToast(nxui::I18n::instance().tr("cards.friends_added", "Friend added"), "friends");
                    m_online.watchAt = m_time + 5.f;
                    if (m_sheet.isOpen())
                        openFriendsSheet(false, 4 + static_cast<int>(m_core.config().cards.friends.size()));
                }, 30);
}

void CardsHomeActivity::askForgetFriend(const std::string& code) {
    const auto all = friends();
    const auto it = std::find_if(all.begin(), all.end(), [&code](const online::Friend& f) { return f.code == code; });
    if (it == all.end() || !m_userSelect)
        return;
    auto& t = nxui::I18n::instance();
    m_audio.playSfx(Sfx::ModalShow);
    m_userSelect->show(withName(t.tr("cards.friends_forget_title", "Remove {name}"), it->name),
                       t.tr("cards.friends_forget_body", "You will no longer see when they play."),
                       {{t.tr("button.cancel", "Cancel"), []() {}, true},
                        {t.tr("cards.friends_forget", "Remove"), [this, code]() {
                             auto& list = m_core.config().cards.friends;
                             std::erase_if(list, [&code](const std::string& s) { return s.compare(0, code.size(), code) == 0; });
                             saveConfig("friend removed");
                             if (m_sheet.isOpen()) openFriendsSheet(false, 3);
                         }, true}},
                       0, {});
    focusManager().setFocus(m_userSelect.get());
}

void CardsHomeActivity::askNewCode() {
    if (!m_userSelect)
        return;
    auto& t = nxui::I18n::instance();
    m_audio.playSfx(Sfx::ModalShow);
    m_userSelect->show(t.tr("cards.friends_new", "Change the code"),
                       t.tr("cards.friends_new_body", "Your friends will have to add you again with the new code."),
                       {{t.tr("button.cancel", "Cancel"), []() {}, true},
                        {t.tr("cards.friends_new", "Change the code"), [this]() {
                             m_core.config().cards.friendCode.clear();
                             myFriendCode();
                             if (m_sheet.isOpen()) openFriendsSheet(false, 1);
                         }, true}},
                       0, {});
    focusManager().setFocus(m_userSelect.get());
}

void CardsHomeActivity::pollFriends() {
    if (m_online.newFriend.empty() || (m_text && m_text->isActive()))
        return;
    const std::string code = std::move(m_online.newFriend);
    m_online.newFriend.clear();
    nameFriend(code);
}

// `listed`: the public list came too, so a room that is not in `rooms` is over.
void CardsHomeActivity::tellFriendRooms(const std::vector<online::Room>& rooms, bool listed) {
    const auto& c = m_core.config().cards;
    if (!c.friendNotices || c.friends.empty())
        return;
    if (!m_online.saidRead) {
        m_online.saidRead = true;
        std::ifstream in(kSaid);
        for (std::string line; std::getline(in, line);)
            if (!line.empty()) m_online.said.insert(line);
    }
    const auto known = friends();
    std::vector<const online::Room*> theirs;
    std::set<std::string> there;
    for (const auto& r : rooms)
        if (online::friendOf(known, r)) {
            theirs.push_back(&r);
            there.insert(keyOf(r));
        }
    const auto before = m_online.said;
    if (listed)
        std::erase_if(m_online.said, [&there](const std::string& s) { return there.count(s) == 0; });
    // One at a time, and only with the row in sight: the next look, in a
    // minute, tells it if this was not a moment for it.
    if (rowInSight() && !quietNow() && !m_online.check.valid()) {
        for (const online::Room* r : theirs) {
            if (m_online.said.count(keyOf(*r)))
                continue;
            m_online.said.insert(keyOf(*r));
            const online::Friend who = *online::friendOf(known, *r);
            // Is that game here, on a page whose emulators include theirs?
            const online::Core* core = online::coreNamed(r->core);
            std::uint64_t id = 0;
            std::string path;
            if (core)
                for (const auto& [romId, title, romPath] : m_catalog.romList()) {
                    const retro::System* sys = retro::byPage(retro::pageOfRomPath(romPath));
                    if (!sys || !online::sameGame(romPath, r->game) ||
                        std::none_of(sys->cores.begin(), sys->cores.end(), [core](const char* f) { return std::strcmp(f, core->file) == 0; }))
                        continue;
                    id = romId;
                    path = romPath;
                    break;
                }
            auto& t = nxui::I18n::instance();
            const std::string title = withName(r->nearby ? t.tr("cards.friend_playing_near", "{name} is playing on this Wi-Fi")
                                                         : t.tr("cards.friend_playing", "{name} is playing online"), who.name);
            const std::string game = trimmed(r->game, 80);
            DebugLog::log("[friends] a room of a friend: %s, %s", r->core.c_str(), id ? "the game is here" : "the game is not here");
            if (id == 0) {
                showToast(title + ": " + game, "friends");
            } else if (m_userSelect) {
                playNoticeSound(m_time + 2.f);
                m_userSelect->show(title, game,
                                   {{t.tr("cards.friend_not_now", "Not now"), []() {}, true},
                                    {t.tr("cards.online_join", "Join"), [this, room = *r, who, id, path]() {
                                         m_online.id = id;
                                         m_online.path = path;
                                         askJoin(room, &who);
                                     }, true}},
                                   1, {});
                focusManager().setFocus(m_userSelect.get());
            }
            break;
        }
    }
    if (m_online.said != before) {
        std::ofstream out(kSaid, std::ios::trunc);
        for (const auto& s : m_online.said) out << s << '\n';
    }
}

} // namespace cards
