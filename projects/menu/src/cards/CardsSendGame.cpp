// Sending a game, a ROM or a homebrew to a console nearby (Ronda 84): the +
// menu of a card. A system module (projects/share) does it; this side says what
// to send, asks when something arrives and shows how it goes, in the same island
// as an installation. Nothing to set up (Ronda 85): Receive on one, + on the
// other. The first time, the other one always asks.

#include "cards/CardsHomeActivity.hpp"
#include "cards/RetroSystems.hpp"
#include "cards/CardsArtSources.hpp"
#include "cards/CardsPages.hpp"
#include "core/DebugLog.hpp"
#include "home/HomeCore.hpp"
#include "widgets/OverlayDialog.hpp"
#include <nxui/Application.hpp>
#include <nxui/core/I18n.hpp>
#ifdef SWITCHU_MENU
#include <switchu/title_footprint.hpp>
#endif
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <system_error>

namespace cards {

namespace fs = std::filesystem;

namespace {
constexpr const char* kDir = "sdmc:/config/OmniLaunch/share";
constexpr const char* kStart = "sdmc:/config/OmniLaunch/share/start";
constexpr const char* kStatus = "sdmc:/config/OmniLaunch/share/status.txt";
constexpr const char* kCommand = "sdmc:/config/OmniLaunch/share/command.txt";
constexpr const char* kJob = "sdmc:/config/OmniLaunch/share/job.txt";
constexpr const char* kKill = "sdmc:/config/OmniLaunch/share/kill"; // to the daemon: end it
constexpr const char* kStartError = "sdmc:/config/OmniLaunch/share/start_error.txt";
constexpr const char* kRoot = "sdmc:/";
constexpr long long kSpare = 64ll << 20; // left free, as the module does
constexpr std::size_t kMaxFiles = 4000;
constexpr std::size_t kMaxTogether = 100; // as the module (Transfer.hpp)
constexpr const char* kArrived = "sdmc:/config/OmniLaunch/share/arrived.txt";

std::string lower(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
    return s;
}

std::string fromRoot(const std::string& path) {
    return path.rfind(kRoot, 0) == 0 ? path.substr(std::strlen(kRoot)) : std::string();
}

// A disc is several files: the ones its .cue, .gdi or .m3u names go along.
void addRom(const fs::path& rom, std::vector<std::string>& out, int depth = 0) {
    std::error_code ec;
    const std::string path = rom.generic_string();
    if (depth > 2 || !fs::is_regular_file(rom, ec) || std::find(out.begin(), out.end(), path) != out.end())
        return;
    out.push_back(path);
    const std::string ext = lower(rom.extension().string());
    if (ext != ".cue" && ext != ".gdi" && ext != ".m3u")
        return;
    std::FILE* f = std::fopen(path.c_str(), "r");
    if (!f)
        return;
    std::vector<std::string> names;
    char line[512];
    while (std::fgets(line, sizeof(line), f) && names.size() < 200) {
        std::string s(line);
        while (!s.empty() && static_cast<unsigned char>(s.back()) <= ' ') s.pop_back();
        const auto q1 = s.find('"');
        const auto q2 = q1 == std::string::npos ? q1 : s.find('"', q1 + 1);
        if (ext == ".m3u") {
            if (!s.empty() && s[0] != '#') names.push_back(s);
        } else if (q2 != std::string::npos) {
            names.push_back(s.substr(q1 + 1, q2 - q1 - 1));
        } else if (ext == ".gdi") {
            char name[256] = {};
            if (std::sscanf(s.c_str(), "%*d %*d %*d %*d %255s", name) == 1) names.emplace_back(name);
        } else {
            char name[256] = {};
            if (std::sscanf(s.c_str(), " FILE %255s", name) == 1) names.emplace_back(name);
        }
    }
    std::fclose(f);
    for (const auto& n : names)
        if (n.find(':') == std::string::npos && n.find("..") == std::string::npos)
            addRom(rom.parent_path() / n, out, depth + 1);
}

// A homebrew with a folder of its own goes with all of it.
void addHomebrew(const fs::path& nro, std::vector<std::string>& out) {
    std::error_code ec;
    out.push_back(nro.generic_string());
#ifdef SWITCHU_MENU
    const fs::path folder = nro.parent_path();
    if (folder.parent_path().generic_string() != "sdmc:/switch" ||
        switchu::titles::isProtectedSwitchDir(folder.filename().string()))
        return;
    for (fs::recursive_directory_iterator it(folder, fs::directory_options::skip_permission_denied, ec), end;
         !ec && it != end && out.size() <= kMaxFiles; it.increment(ec)) {
        const std::string name = it->path().filename().string();
        if (name.empty() || name[0] == '.' || name.back() == '.') { // of a computer, not of the program
            if (it->is_directory(ec)) it.disable_recursion_pending();
            continue;
        }
        if (it->is_regular_file(ec) && it->path() != nro)
            out.push_back(it->path().generic_string());
    }
#endif
}
} // namespace

std::vector<std::string> romFiles(const std::string& rom) {
    std::vector<std::string> out;
    addRom(rom, out);
    return out;
}

#ifdef SWITCHU_MENU

// In the + menu of every card that is a game, a ROM or a homebrew.
bool CardsHomeActivity::canOfferSend(const CardEntry& card) const {
    if (card.system || card.needsDownload || card.isVita)
        return false;
    if (card.isRom || card.isHomebrew)
        // A folder, or a game in parts: the other console would get only a piece.
        return !(card.isRom && retro::isDiscPage(card.romPage) && !retro::oneFile(card.romPath)) &&
               !fromRoot(card.isRom ? card.romPath : card.homebrewPath).empty();
    return (card.app.titleId >> 56) == 0x01;
}

void CardsHomeActivity::askSendToOther(std::uint64_t titleId) {
    auto& t = nxui::I18n::instance();
    const int at = m_catalog.indexOf(titleId);
    if (at < 0 || !m_userSelect)
        return;
    const CardEntry& card = m_catalog.at(at);
    if (usbBusy()) {
        showToast(t.tr("cards.send_busy", "Wait for the current copy to end"));
        return;
    }
    auto say = [&](const std::string& body, std::vector<OverlayDialog::ButtonDef> buttons, int first) {
        m_audio.playSfx(Sfx::ModalShow);
        m_userSelect->show(t.tr("cards.send_opt", "Send to another Switch"), body, std::move(buttons), first, {});
        focusManager().setFocus(m_userSelect.get());
    };
    const bool files = card.isRom || card.isHomebrew;
    const bool onCard = !files && card.app.isGameCard();
    if (onCard || (!files && (card.app.isUsbGame() || card.app.usbLoader))) {
        say(onCard ? t.tr("cards.send_card", "Insert the game card in the other console, or install the game first.")
                   : t.tr("cards.send_drive", "Copy the game to the console first."),
            {{t.tr("button.ok", "OK"), []() {}, true}}, 0);
        return;
    }
    if (sayBadName(card))
        return;
    const std::string title = card.app.title;
    startSend({sendItem(card)});
    openSendPanel(titleId, title);
}

CardsHomeActivity::SendItem CardsHomeActivity::sendItem(const CardEntry& card) {
    SendItem i;
    i.id = card.app.titleId;
    i.title = card.app.title;
    i.path = card.isRom ? card.romPath : card.isHomebrew ? card.homebrewPath : std::string();
    i.rom = card.isRom;
    // The tab, only when it is not its own; the name, only when it was written.
    if (!i.rom) {
        i.page = homePage(i.id, i.title, card.app.englishTitle, i.path);
        if (i.page == naturalPage(i.id, i.title, card.app.englishTitle, i.path)) i.page = -1;
    }
    i.named = m_core.config().hasCustomTitle(i.id);
    return i;
}

// ── Several at once ─────────────────────────────────────────────────────────
// On the library of the tab, which already has all of them: A marks, + sends.
void CardsHomeActivity::startPick(std::uint64_t id) {
    auto& t = nxui::I18n::instance();
    if (usbBusy()) {
        showToast(t.tr("cards.send_busy", "Wait for the current copy to end"));
        return;
    }
    m_pickOwnLibrary = !m_libraryOpen;
    m_pickFrom = id;
    openLibrary();
    m_pick = true;
    m_picked.clear();
    showLibraryCard(m_catalog.indexOf(id));
    togglePick(m_selected);
}

void CardsHomeActivity::endPick(bool leave) {
    if (!m_pick)
        return;
    m_pick = false;
    m_picked.clear();
    if (!leave || !m_pickOwnLibrary || !m_libraryOpen)
        return;
    closeLibrary();
    if (const int at = m_catalog.indexOf(m_pickFrom); at >= 0) {
        m_selected = at;
        m_scroll = static_cast<float>(at);
    }
}

void CardsHomeActivity::togglePick(int index) {
    if (index < 0 || index >= m_catalog.count())
        return;
    const CardEntry& card = m_catalog.at(index);
    const std::uint64_t id = card.app.titleId;
    auto& t = nxui::I18n::instance();
    if (std::erase(m_picked, id) > 0) {
        m_audio.playSfx(Sfx::ToggleOff);
        return;
    }
    const bool files = card.isRom || card.isHomebrew;
    const bool onCard = !files && card.app.isGameCard(), onDrive = !files && (card.app.isUsbGame() || card.app.usbLoader);
    if (!canOfferSend(card) || onCard || onDrive || m_picked.size() >= kMaxTogether) {
        m_audio.playSfx(Sfx::ToggleOff);
        if (m_picked.size() >= kMaxTogether) showToast(t.tr("cards.pick_full", "100 at most"));
        else if (onDrive) showToast(t.tr("cards.send_drive", "Copy the game to the console first."));
        else if (onCard) showToast(t.tr("cards.send_card", "Insert the game card in the other console, or install the game first."));
        else showToast(t.tr("cards.send_part_no", "Cannot be sent"));
        return;
    }
    m_picked.push_back(id);
    m_audio.playSfx(Sfx::Activate);
}

// True when the press was for this.
bool CardsHomeActivity::handlePick(nxui::Input& in) {
    using B = nxui::Button;
    if (in.isDown(B::B)) {
        m_audio.playSfx(Sfx::ModalHide);
        m_waitRelease = true;
        endPick(true);
        return true;
    }
    if (in.isDown(B::Plus)) {
        sendPicked();
        return true;
    }
    if (in.isDown(B::Y)) { // all of them, or none
        const bool some = !m_picked.empty();
        m_picked.clear();
        if (!some)
            for (int i = 0; i < m_catalog.count() && m_picked.size() < kMaxTogether; ++i) {
                const CardEntry& c = m_catalog.at(i);
                const bool files = c.isRom || c.isHomebrew;
                if (canOfferSend(c) && (files || !(c.app.isGameCard() || c.app.isUsbGame() || c.app.usbLoader)))
                    m_picked.push_back(c.app.titleId);
            }
        m_audio.playSfx(some ? Sfx::ToggleOff : Sfx::Activate);
        return true;
    }
    if (in.isDown(B::A)) {
        togglePick(m_selected);
        return true;
    }
    return in.isDown(B::X);
}

void CardsHomeActivity::sendPicked() {
    if (m_picked.empty() || usbBusy()) {
        m_audio.playSfx(Sfx::ToggleOff);
        showToast(m_picked.empty() ? nxui::I18n::instance().tr("cards.pick_none", "Choose at least one")
                                   : nxui::I18n::instance().tr("cards.send_busy", "Wait for the current copy to end"));
        return;
    }
    // Installed games first: with them, the other console asks where they go.
    std::vector<SendItem> items;
    for (const bool files : {false, true})
        for (const auto id : m_picked)
            if (const int at = m_catalog.indexOf(id); at >= 0) {
                const CardEntry& c = m_catalog.at(at);
                if ((c.isRom || c.isHomebrew) == files) items.push_back(sendItem(c));
            }
    endPick(true);
    if (items.empty())
        return;
    const std::uint64_t id = items.front().id;
    const std::string title = items.front().title;
    std::vector<std::uint64_t> ids;
    std::vector<std::string> names;
    int kinds[4] = {};
    for (const auto& i : items) {
        ids.push_back(i.id);
        names.push_back(i.title);
        ++kinds[i.path.empty() ? 1 : i.rom ? 2 : 3];
    }
    const int n = static_cast<int>(items.size());
    startSend(std::move(items));
    for (int k = 1; k < 4; ++k)
        if (kinds[k] == n) m_transfer.kind = k;
    openSendPanel(id, title);
    if (n > 1) {
        m_send.ids = std::move(ids);
        m_send.names = std::move(names);
        m_send.what = transferWhat();
    }
}

void CardsHomeActivity::startSend(std::vector<SendItem> items) {
    if (transferActive())
        return;
    const bool kept = m_transfer.synced; // the module runs and its count is known
    const unsigned serial = m_transfer.serial;
    (void)transferStartError(); // an old one
    m_transfer = {};
    m_transfer.asked = true;
    m_transfer.askedAt = m_time;
    m_transfer.synced = true;
    m_transfer.serial = kept ? serial : 0;
    m_transfer.way = "send";
    m_transfer.phase = "preparing";
    m_transfer.title = items.front().id;
    m_transfer.name = items.front().title;
    m_transfer.batch = static_cast<int>(items.size());
    DebugLog::log("[send] asked %016llX, %d in all", static_cast<unsigned long long>(m_transfer.title), m_transfer.batch);
    m_audio.playSfx(Sfx::ConfirmPositive);
    // Listing a big folder takes a while: not on this thread.
    m_transferList = std::async(std::launch::async, [items = std::move(items)]() {
        std::error_code ec;
        fs::create_directories(kDir, ec);
        std::FILE* f = std::fopen(kJob, "w");
        if (!f)
            return false;
        for (const auto& i : items) {
            std::vector<std::string> files;
            if (!i.path.empty()) {
                if (i.rom) addRom(i.path, files);
                else addHomebrew(i.path, files);
                if (files.size() > kMaxFiles) files.clear();
                if (files.empty()) { // the module says which one it was
                    DebugLog::log("[send] cannot be listed: %s", i.path.c_str());
                    files.push_back(i.path);
                }
            }
            std::string name = i.title;
            for (char& c : name)
                if (static_cast<unsigned char>(c) < 0x20) c = ' ';
            if (items.size() > 1) std::fputs("item\n", f);
            if (i.path.empty()) std::fprintf(f, "game %016llx\n", static_cast<unsigned long long>(i.id));
            else std::fprintf(f, "files\ntitle %016llx\n", static_cast<unsigned long long>(i.id));
            std::fprintf(f, "name %.250s\n", name.c_str());
            for (const auto& p : files)
                std::fprintf(f, "file %s\n", fromRoot(p).c_str());
            for (const auto& [there, here] : CardsArtSources::picturesOf(i.id))
                std::fprintf(f, "art %s|%s\n", there.c_str(), here.c_str());
            if (i.page >= 0) std::fprintf(f, "page %d\n", i.page);
            if (i.named) std::fprintf(f, "named 1\n");
        }
        return std::fclose(f) == 0;
    });
}

void CardsHomeActivity::cancelTransfer() {
    if (m_transfer.asked) { // the module has not begun
        if (m_transferList.valid()) { // its files are still being listed: in a moment
            m_transfer.dropped = true;
            return;
        }
        std::error_code ec;
        fs::remove(kJob, ec);
        m_transfer.asked = false;
        m_transfer.way.clear();
        showToast(nxui::I18n::instance().tr("cards.send_cancelled", "Transfer canceled"));
    }
    shareCommand("cancel");
    m_transfer.cancelAt = m_time;
    m_audio.playSfx(Sfx::ToggleOff);
}

std::string CardsHomeActivity::transferLabel() const {
    auto& t = nxui::I18n::instance();
    const std::string& p = m_transfer.phase;
    if (p == "looking" || p == "choosing") return t.tr("cards.send_looking", "Looking for the console");
    if (p == "waiting") return t.tr("cards.send_waiting", "Waiting for an answer");
    if (p == "paused") return t.tr("cards.install_paused", "Paused");
    if (p == "lost") return t.tr("cards.send_lost", "Reconnecting");
    if (p == "finishing") return t.tr("cards.send_finishing", "Finishing");
    if (p != "copying") return t.tr("cards.send_preparing", "Preparing");
    return m_transfer.way == "receive" ? t.tr("cards.send_receiving", "Receiving") : t.tr("cards.send_sending", "Sending");
}

// Why the module could not start or stopped, as a code of the console; empty
// when it did not say. Read once.
std::string CardsHomeActivity::transferStartError() {
    char what[16] = {};
    unsigned rc = 0;
    std::FILE* f = std::fopen(kStartError, "r");
    if (!f)
        return {};
    const int n = std::fscanf(f, "%15s %x", what, &rc);
    std::fclose(f);
    std::error_code ec;
    fs::remove(kStartError, ec);
    if (n < 1)
        return {};
    DebugLog::log("[send] the module: %s 0x%X", what, rc);
    char code[48];
    std::snprintf(code, sizeof(code), "%s %04u-%04u", what, 2000 + (rc & 0x1FF), (rc >> 9) & 0x1FFF);
    return code;
}

// Something arrives: whether to take it and, for a game, where it goes.
void CardsHomeActivity::askTransfer() {
    auto& t = nxui::I18n::instance();
    auto& tr = m_transfer;
    const bool sd = tr.room[0] >= tr.need[0] + kSpare;
    const bool memory = !tr.files && tr.room[1] >= tr.need[1] + kSpare;
    if (isRunningCard(tr.title) && !tr.files) {
        // It cannot change while it is open; the module waits for it too.
        showToast(t.tr("cards.usb_close_first", "Close the game first"));
        shareCommand("reject");
        tr.answered = true;
        return;
    }
    // The first time from a console, always asked: it installs programs here.
    if (m_core.config().receiveAutoAccept && tr.known && tr.replaces == 0) {
        const bool toMemory = !tr.files && memory && (m_core.config().cartInstallTarget == 4 || !sd);
        shareCommand(tr.files ? "accept 0" : toMemory ? "accept 4" : "accept 5");
        tr.answered = true;
        transferSound(Sfx::TransferAsk);
        notifyBuzz();
        showToast(t.tr("cards.receive_receiving", "Receiving from") + " " + tr.with, "download");
        // The game itself in the notice (3.2), as the window that asks.
        if (std::shared_ptr<nxui::Texture> pic = readTransferIcon())
            m_toastArt = [pic](nxui::Renderer& r, float cx, float cy, float a) {
                r.drawTextureRounded(pic.get(), {cx - 22.f, cy - 22.f, 44.f, 44.f}, 9.f, CardsChrome::kWhite.withAlpha(a));
            };
        return;
    }
    if (overlayActive())
        return; // after the one on screen
    tr.asking = tr.answered = true;
    transferSound(Sfx::TransferAsk);
    notifyBuzz();
    openReceivePanel();
}

void CardsHomeActivity::answerTransfer(const std::string& what) {
    m_transfer.asking = false;
    shareCommand(what);
    closeReceivePanel();
}

// The picture that came with the game, read once.
// The picture that came with the offer (of several, the first one's).
std::unique_ptr<nxui::Texture> CardsHomeActivity::readTransferIcon() {
    nxui::DecodedImage img = nxui::Texture::decodeFile("sdmc:/config/OmniLaunch/share/icon.jpg", 256);
    auto tex = std::make_unique<nxui::Texture>();
    if (!img.valid() || !tex->loadFromDecoded(app().gpu(), app().renderer(), img))
        return nullptr;
    return tex;
}

void CardsHomeActivity::loadReceiveIcon() { m_recv.icon = readTransferIcon(); }

// Its own sound instead of the usual one of the notices, which would come
// with the island at the same moment.
void CardsHomeActivity::transferSound(Sfx id) {
    if (!m_audioStarted || m_lock.isLocked() || m_leaving || m_launching || quietNow())
        return;
    m_audio.playSfx(id);
    m_noticeSoundAt = m_time;
}

// Why it did not go, for its owner.
std::string CardsHomeActivity::transferReason(const std::string& error, bool sent) {
    auto& t = nxui::I18n::instance();
    std::string why;
    if (error == "offline" || error == "network")
        why = error == "offline" ? t.tr("cards.send_e_offline", "No console was found. Turn on Receive on the other one, on the same Wi-Fi network.")
                                 : t.tr("cards.send_e_network", "The connection with the other console was lost.");
    else if (error == "start" || error == "ended") {
        const std::string code = transferStartError();
        why = error == "start" ? t.tr("cards.send_e_start", "The transfer could not start.")
                               : t.tr("cards.send_e_ended", "The transfer stopped unexpectedly.");
        if (!code.empty()) why += "\n" + t.tr("cards.send_code", "Code") + ": " + code;
    }
    else if (error == "nonet") why = t.tr("cards.send_no_wifi", "Connect to a Wi-Fi network");
    else if (error == "stopped") why = t.tr("cards.send_e_stopped", "The other console stopped the transfer.");
    else if (error == "rejected") why = t.tr("cards.send_e_rejected", "The other console declined.");
    else if (error == "noanswer") why = t.tr("cards.send_e_noanswer", "The other console did not answer.");
    else if (error == "have") why = t.tr("cards.send_e_have", "The other console already has it.");
    else if (error == "nobase") why = sent ? t.tr("cards.send_e_nobase", "The other console does not have the base game. Send it too.")
                                           : t.tr("cards.send_e_nobase_here", "This console does not have the base game.");
    else if (error == "space") why = sent ? t.tr("cards.send_e_space", "The other console does not have enough free space.")
                                          : t.tr("cards.install_no_space", "Not enough free space");
    else if (error == "firmware") why = sent ? t.tr("cards.send_e_firmware", "The other console needs a system update to play it.")
                                             : t.tr("cards.send_e_firmware_here", "This console needs a system update to play it.");
    else if (error == "eshop") why = t.tr("cards.send_e_eshop", "Games bought in the eShop are linked to your account. Download it on the other console.");
    else if (error == "usb") why = t.tr("cards.send_drive", "Copy the game to the console first.");
    else if (error == "unpaired") why = t.tr("cards.send_e_unpaired", "The other console no longer knows this one. Send it again");
    else if (error == "version") why = t.tr("cards.send_e_version", "Both consoles need the same version of Prisma HOME");
    else if (error == "path") why = t.tr("cards.send_e_path", "Only files in the roms and switch folders can be sent.");
    else if (error == "fat32") why = t.tr("cards.send_e_fat32", "The micro SD card of the other console is FAT32: files over 4 GB do not fit.");
    else if (error == "busy") why = t.tr("cards.send_e_busy", "The other console is busy. Try again.");
    else if (error == "list" || error == "job") why = t.tr("cards.send_e_list", "The list of files could not be prepared. Try again.");
    else if (error == "read" && sent) why = t.tr("cards.send_e_read", "A file could not be read.");
    else if (error == "write" && !sent) why = t.tr("cards.send_e_write", "A file could not be saved on the micro SD card.");
    else why = t.tr("cards.send_e_failed", "The transfer could not be completed.") + " (" + error + ")";
    if (!m_transfer.several() && !m_transfer.fault.empty() && (error == "read" || error == "write")) {
        // "size 2 7D402 roms/x.zip": which one, and the code.
        char step[16] = {};
        int err = 0, at = 0;
        unsigned rc = 0;
        if (std::sscanf(m_transfer.fault.c_str(), "%15s %d %x %n", step, &err, &rc, &at) == 3 && at > 0) {
            char code[64];
            std::snprintf(code, sizeof(code), "%s %d %04u-%04u", step, err, rc ? 2000 + (rc & 0x1FF) : 0, (rc >> 9) & 0x1FFF);
            why += "\n" + m_transfer.fault.substr(static_cast<std::size_t>(at)) + "\n" + t.tr("cards.send_code", "Code") + ": " + code;
        }
    }
    return why;
}

// What is sent, in words: "un juego", "una ROM", "5 juegos".
std::string CardsHomeActivity::transferWhat() const {
    auto& t = nxui::I18n::instance();
    const auto& tr = m_transfer;
    if (tr.several())
        return std::to_string(tr.batch) + " " + (tr.kind == 1 ? t.tr("cards.many_games", "games") : tr.kind == 2 ? t.tr("cards.many_roms", "ROMs")
                                               : tr.kind == 3 ? t.tr("cards.many_apps", "apps") : t.tr("cards.many_items", "items"));
    if (tr.files)
        return (tr.path.empty() ? ' ' : tr.path[0] | 0x20) == 'r' ? t.tr("cards.one_rom", "a ROM") : t.tr("cards.one_app", "an app");
    if (tr.partsHere == 2) return t.tr("cards.one_update", "an update");
    if (tr.partsHere == 4) return "DLC";
    return t.tr("cards.one_game", "a game");
}

std::string CardsHomeActivity::transferCount() const {
    const auto& tr = m_transfer;
    return !tr.several() || tr.batchAt < 1 ? std::string()
        : std::to_string(tr.batchAt) + " " + nxui::I18n::instance().tr("cards.of", "of") + " " + std::to_string(tr.batch);
}

void CardsHomeActivity::sayTransferEnd(const std::string& way, const std::string& error) {
    auto& t = nxui::I18n::instance();
    const bool sent = way == "send";
    const std::string name = m_transfer.name;
    DebugLog::log("[send] %s ended: %s", way.c_str(), error.empty() ? "done" : error.c_str());
    closeSendPanel(false);
    if (m_transfer.several()) {
        // Also after a cut: what came whole stays.
        if (!sent && m_transfer.ok > 0) readArrivals();
        const auto& tr = m_transfer;
        if (tr.ok > 0) {
            transferSound(sent ? Sfx::TransferSent : Sfx::TransferHere);
            notifyBuzz();
            showToast((sent ? t.tr("cards.send_done", "Sent") : t.tr("cards.receive_done", "Received")) + ": " + std::to_string(tr.ok) + " " +
                          t.tr("cards.of", "of") + " " + std::to_string(tr.batch - tr.had), "download");
        }
        std::string body;
        if (!error.empty() && error != "cancel" && (sent || (error != "rejected" && error != "noanswer" && error != "have")))
            body = transferReason(error, sent);
        else if (error == "cancel" && tr.ok == 0)
            showToast(t.tr("cards.send_cancelled", "Transfer canceled"));
        for (std::size_t i = 0; i < tr.missed.size() && i < 3; ++i)
            body = (i == 0 ? std::string() : body + "\n") + tr.missed[i].second + ": " + transferReason(tr.missed[i].first, sent);
        if (tr.failed > 3) body += "\n+" + std::to_string(tr.failed - 3);
        if (body.empty() && tr.partial)
            body = t.tr("cards.send_partial", "The update or some DLC could not be sent. Download them from the eShop on the other console.");
        if (body.empty())
            return;
        if (tr.ok == 0) m_audio.playSfx(Sfx::ToggleOff);
        if (m_userSelect && !m_userSelect->isActive()) {
            m_userSelect->show(sent ? t.tr("cards.send_not_sent", "Not sent") : t.tr("cards.send_not_received", "Not received"), body,
                               {{t.tr("button.ok", "OK"), []() {}, true}}, 0, {});
            focusManager().setFocus(m_userSelect.get());
        } else {
            showToast(body);
        }
        return;
    }
    if (!sent && !m_transfer.files) {
        if (error.empty()) m_incomingEndedAt = m_time; // until the console lists it
        else dropIncomingCard();
    }
    if (error.empty()) {
        transferSound(sent ? Sfx::TransferSent : Sfx::TransferHere);
        notifyBuzz();
        showToast((sent ? t.tr("cards.send_done", "Sent") : t.tr("cards.receive_done", "Received")) + ": " + name, "download");
        if (!sent) {
            // The row is by last use: what just arrived counts as that, or it
            // would go straight to the library.
            auto& config = m_core.config();
            m_arrival = {m_transfer.title, m_transfer.files ? kRoot + m_transfer.path : std::string(), name,
                         m_transfer.page, 0, m_transfer.named};
            config.noteOpened(m_transfer.title, config.nextLastOpenedAt());
            m_configSaveDirty = true;
            // A ribbon on what is new here; an update or DLC alone is not.
            if (!m_transfer.files && (m_transfer.partsHere & 1)) tieGift(m_transfer.title);
        }
        if (!sent && m_transfer.files) {
            m_catalog.refreshPageFiles(m_core.threadPool(), m_core.config());
        } else if (!sent) {
            m_catalog.refreshIcon(m_transfer.title);
            m_refreshQueued = true;
            m_refreshDelayFrames = 3;
        }
        if (m_transfer.partial && m_userSelect && !m_userSelect->isActive()) {
            m_userSelect->show(name, t.tr("cards.send_partial",
                                          "The update or some DLC could not be sent. Download them from the eShop on the other console."),
                               {{t.tr("button.ok", "OK"), []() {}, true}}, 0, {});
            focusManager().setFocus(m_userSelect.get());
        }
        return;
    }
    m_audio.playSfx(Sfx::ToggleOff);
    if (error == "cancel" || (!sent && (error == "rejected" || error == "noanswer" || error == "have"))) {
        if (error == "cancel") showToast(t.tr("cards.send_cancelled", "Transfer canceled"));
        return;
    }
    const std::string why = transferReason(error, sent);
    if (m_userSelect && !m_userSelect->isActive()) {
        m_audio.playSfx(Sfx::ModalShow);
        m_userSelect->show(sent ? t.tr("cards.send_not_sent", "Not sent") : t.tr("cards.send_not_received", "Not received"),
                           name + "\n\n" + why, {{t.tr("button.ok", "OK"), []() {}, true}}, 0, {});
        focusManager().setFocus(m_userSelect.get());
    } else {
        showToast(why);
    }
}

// HOME shows its row and nothing is over it or moving.
bool CardsHomeActivity::rowInSight() {
    return !(overlayActive() || m_sheet.isOpen() || m_musicSheet.isOpen() || m_newsSheet.isOpen() || m_moving || m_shareOpen ||
             m_libraryOpen || m_cardOptOpen || m_lock.isLocked() || m_launching || m_leaving || m_catalog.loading() || m_switchFade >= 0.f);
}

// Its pictures, name and tab, as on the other console.
void CardsHomeActivity::settleArrival(const Arrival& came, std::uint64_t id, int romPage) {
    auto& config = m_core.config();
    if (id != came.id)
        CardsArtSources::movePictures(came.id, id);
    // As it was on the other console, unless the owner of this one had said.
    if (came.named && !config.hasCustomTitle(id))
        config.setCustomTitle(id, came.name);
    if (came.page >= 0 && romPage < 0 && config.cards.movedPage(id) < 0)
        config.cards.setMovedPage(id, came.page);
    m_configSaveDirty = true;
    m_art.forget(id); // its pictures came too
    m_catalog.refreshIcon(id);
}

void CardsHomeActivity::readArrivals() {
    std::FILE* f = std::fopen(kArrived, "r");
    if (!f)
        return;
    char line[1024];
    while (std::fgets(line, sizeof(line), f)) {
        line[std::strcspn(line, "\r\n")] = 0;
        // title|parts|page|named|path|name
        std::vector<std::string> v;
        const char* p = line;
        for (int i = 0; i < 5; ++i) {
            const char* cut = std::strchr(p, '|');
            if (!cut) break;
            v.emplace_back(p, cut);
            p = cut + 1;
        }
        if (v.size() != 5)
            continue;
        Arrival a;
        a.id = std::strtoull(v[0].c_str(), nullptr, 16);
        a.page = std::atoi(v[2].c_str());
        a.named = v[3] == "1";
        a.path = v[4].empty() ? std::string() : kRoot + v[4];
        a.name = p;
        a.gift = !a.path.empty() || (std::atoi(v[1].c_str()) & 1) != 0;
        m_arrivals.push_back(std::move(a));
    }
    std::fclose(f);
    std::error_code ec;
    fs::remove(kArrived, ec);
    if (m_arrivals.empty())
        return;
    m_arrivalsAt = m_time;
    // Not seen in the row until they fall into it.
    for (const auto& a : m_arrivals)
        if (std::find(m_usbWaiting.begin(), m_usbWaiting.end(), a.id) == m_usbWaiting.end())
            m_usbWaiting.push_back(a.id);
    m_dropHeld = true;
    if (std::any_of(m_arrivals.begin(), m_arrivals.end(), [](const Arrival& a) { return !a.path.empty(); }))
        m_catalog.refreshPageFiles(m_core.threadPool(), m_core.config());
    if (std::any_of(m_arrivals.begin(), m_arrivals.end(), [](const Arrival& a) { return a.path.empty(); })) {
        m_refreshQueued = true;
        m_refreshDelayFrames = 3;
    }
    DebugLog::log("[send] %d arrived together", static_cast<int>(m_arrivals.size()));
}

// Once the console and the folders list them: each gets what came with it, and
// they fall together into the tab of the first one.
void CardsHomeActivity::pollArrivals() {
    if (m_arrivals.empty() || m_refreshQueued || m_catalog.scanningFiles() || m_catalog.loading() || m_time < m_usbBusyUntil)
        return;
    const auto& all = m_catalog.all();
    struct Found { const Arrival* a; std::uint64_t id; int romPage; std::string title, english; };
    std::vector<Found> found;
    for (const auto& a : m_arrivals) {
        CardsCatalog::FileCard file;
        if (!a.path.empty()) {
            if (m_catalog.findFile(a.path, file)) found.push_back({&a, file.id, file.romPage, file.title, file.title});
        } else if (const auto it = std::find_if(all.begin(), all.end(), [&a](const AppEntry& e) { return e.titleId == a.id; }); it != all.end()) {
            found.push_back({&a, a.id, -1, it->title, it->englishTitle});
        }
    }
    if (found.size() < m_arrivals.size() && m_time - m_arrivalsAt < 20.f)
        return; // the console lists a game a moment later
    if (!rowInSight() && !found.empty())
        return; // the owner is doing something else: later
    for (const auto& a : m_arrivals)
        std::erase(m_usbWaiting, a.id);
    m_dropHeld = false;
    if (found.empty()) {
        DebugLog::log("[send] what arrived is not listed");
        m_arrivals.clear();
        return;
    }
    auto& config = m_core.config();
    const auto shown = pages::shown(config.cards);
    int to = -1;
    std::vector<std::uint64_t> fall;
    for (const auto& c : found) {
        settleArrival(*c.a, c.id, c.romPage);
        const int page = c.romPage >= 0 ? c.romPage : homePage(c.id, c.title, c.english, c.a->path);
        if (to < 0 && std::find(shown.begin(), shown.end(), page) != shown.end()) to = page;
        if (page == to) fall.push_back(c.id);
        if (c.a->gift) tieGift(c.id);
    }
    // The first ones take the front of the row, in the order they were chosen;
    // the rest wait in the library, as with a drive.
    constexpr std::size_t kFront = 8;
    if (fall.size() > kFront) fall.resize(kFront);
    for (auto it = fall.rbegin(); it != fall.rend(); ++it)
        config.noteOpened(*it, config.nextLastOpenedAt());
    m_configSaveDirty = true;
    m_arrivals.clear();
    if (to < 0) {
        m_catalog.rebuild(config);
        return;
    }
    for (const auto id : fall)
        if (std::find(m_usbWaiting.begin(), m_usbWaiting.end(), id) == m_usbWaiting.end())
            m_usbWaiting.push_back(id);
    m_dropPage = to;
}

// What arrived is on its tab: HOME goes there, with the focus on it. It waits
// for the console (or the reading of the folders) to list it, and for the row
// to be in sight: nothing the owner is doing is closed.
void CardsHomeActivity::pollArrival() {
    auto& a = m_arrival;
    if (a.id == 0 || !rowInSight() || m_refreshQueued || m_catalog.scanningFiles() || (m_userSelect && m_userSelect->isActive()))
        return;
    auto& config = m_core.config();
    CardsCatalog::FileCard file;
    const auto& all = m_catalog.all();
    const auto game = a.path.empty() ? std::find_if(all.begin(), all.end(), [&a](const AppEntry& e) { return e.titleId == a.id; }) : all.end();
    if (a.path.empty() ? game == all.end() : !m_catalog.findFile(a.path, file)) {
        if (++a.frames > 30 * 60) { // never listed: it stays where it is
            DebugLog::log("[send] what arrived is not listed");
            a = {};
        }
        return;
    }
    const Arrival came = a;
    a = {};
    const std::uint64_t id = came.path.empty() ? came.id : file.id;
    settleArrival(came, id, file.romPage);
    config.noteOpened(id, config.nextLastOpenedAt());
    if (!came.path.empty())
        tieGift(id);
    const auto before = m_catalog.pageIds();
    m_catalog.rebuild(config); // also makes a tab that had nothing available
    const int page = file.romPage >= 0 ? file.romPage
                   : came.path.empty() ? homePage(id, game->title, game->englishTitle, {})
                                       : homePage(id, file.title, file.title, file.path);
    const auto shown = pages::shown(config.cards);
    const bool there = std::find(shown.begin(), shown.end(), page) != shown.end();
    DebugLog::log("[send] arrived %016llX, page %d%s", static_cast<unsigned long long>(id), page, there ? "" : " (hidden)");
    // Nothing moves when it is already in its place: its card came in when the
    // copy began and stays there.
    const bool same = page == m_page && before == m_catalog.pageIds();
    if (there && page != m_page)
        goToPage(page, 0);
    else
        beginReflow(before);
    const int at = there ? m_catalog.indexOf(id) : -1;
    const int was = m_selected;
    m_selected = at >= 0 ? at : std::clamp(m_selected, 0, std::max(0, m_catalog.count() - 1));
    if (!same)
        m_scroll = static_cast<float>(m_selected);
    if (!same || was != m_selected)
        m_detailChangedAt = m_time;
    if (at >= 0) m_topZone = m_panelZone = false;
}

// Written aside and renamed: the module never reads half a line.
void CardsHomeActivity::shareCommand(const std::string& line) {
    const std::string part = std::string(kCommand) + ".tmp";
    std::FILE* f = std::fopen(part.c_str(), "w");
    if (!f) return;
    std::fprintf(f, "%s\n", line.c_str());
    std::fclose(f);
    std::remove(kCommand);
    std::rename(part.c_str(), kCommand);
}

// After pollCartInstall: both use the same island, one at a time.
void CardsHomeActivity::pollTransfer() {
    auto& tr = m_transfer;
    if (m_transferList.valid() && m_transferList.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        const bool listed = m_transferList.get();
        if (tr.dropped) {
            std::error_code ec;
            fs::remove(kJob, ec);
            tr.asked = tr.dropped = false;
            tr.way.clear();
            showToast(nxui::I18n::instance().tr("cards.send_cancelled", "Transfer canceled"));
        } else if (listed) {
            shareCommand("send");
            if (std::FILE* f = std::fopen(kStart, "w")) std::fclose(f);
        } else {
            tr.asked = false;
            tr.way.clear();
            sayTransferEnd("send", "list");
        }
        tr.askedAt = m_time;
    }
    // With Receive on, the module listens for other consoles too.
    const bool listen = m_receiver && m_status.receiveListening;
    if (listen && m_time - m_transferTouchedAt > (m_transferSeen ? 90.f : 6.f)) {
        m_transferTouchedAt = m_time;
        std::error_code ec;
        fs::create_directories(kDir, ec);
        if (std::FILE* f = std::fopen(kStart, "w")) std::fclose(f);
    }
    if (m_transferListening && !listen && !transferActive()) {
        std::error_code ec;
        fs::remove(kStart, ec);
        shareCommand("quit");
    }
    m_transferListening = listen;
    // Receive is on and the module does not come up: other consoles do not see
    // this one. Said once, with why.
    if (static bool said = false; !said && listen && !m_transferSeen && !tr.asked && m_time - m_transferTouchedAt > 4.f) {
        if (const std::string code = transferStartError(); !code.empty()) {
            said = true;
            showToast(nxui::I18n::instance().tr("cards.receive_unseen", "Other consoles cannot find this one") + "  \u00B7  " + code, "wifi");
        }
    }
    if (m_time - tr.polledAt >= 0.5f && (listen || transferActive())) {
        tr.polledAt = m_time;
        readTransfer();
    }
    showIncomingCard();
    pollArrival();
    pollArrivals();
    if (m_incomingEndedAt >= 0.f && (!m_catalog.incoming() || m_time - m_incomingEndedAt > 30.f)) {
        m_incomingEndedAt = -1.f;
        dropIncomingCard(); // the console never listed it
    }
    // Not while its window is still looking or asking: that says it already.
    if (transferActive() && !tr.asked && !cartInstallActive() &&
        (tr.phase == "copying" || tr.phase == "paused" || tr.phase == "lost" || tr.phase == "finishing")) {
        m_status.installProgress = tr.total > 0 ? std::clamp(static_cast<float>(static_cast<double>(tr.done) / tr.total), 0.f, 1.f) : 0.f;
        const std::string count = transferCount();
        m_status.installLabel = transferLabel() + (count.empty() ? "" : " " + count);
        m_status.installSpeed.clear();
        if (tr.phase == "copying" && tr.speed > 0.05f) {
            char b[32];
            std::snprintf(b, sizeof(b), "  \u00B7  %.1f MB/s", static_cast<double>(tr.speed));
            m_status.installSpeed = b;
        }
        m_status.installFrom = CopyPlace::Console;
        m_status.installTo = tr.way == "receive" && tr.files ? CopyPlace::MicroSd : CopyPlace::Console;
        m_status.installPaused = tr.phase != "copying" && tr.phase != "finishing";
        m_status.installExpanded = true;
    }
}

// The module is there but no longer counts: nothing it shows will ever change.
// It is ended from outside, so this screen never waits for it.
bool CardsHomeActivity::transferStuck(unsigned long long beat) {
    auto& tr = m_transfer;
    if (tr.way.empty() || beat == 0 || beat != tr.beat || tr.beatAt < 0.f) {
        tr.beat = beat;
        tr.beatAt = m_time;
        return false;
    }
    // It works in silence for a while now and then, most of all at the end.
    const float most = tr.phase == "finishing" ? 240.f : tr.cancelAt >= 0.f && m_time - tr.cancelAt > 30.f ? 30.f : 120.f;
    if (m_time - tr.beatAt < most)
        return false;
    DebugLog::log("[send] the module does not answer (%s): ending it", tr.phase.c_str());
    if (std::FILE* f = std::fopen(kKill, "w")) std::fclose(f);
    std::error_code ec;
    fs::remove(kStatus, ec);
    const std::string way = tr.way;
    tr.way.clear();
    tr.phase.clear();
    tr.asked = tr.asking = tr.synced = false;
    tr.beatAt = tr.cancelAt = -1.f;
    closeReceivePanel();
    sayTransferEnd(way, "ended");
    return true;
}

void CardsHomeActivity::readTransfer() {
    auto& tr = m_transfer;
    std::FILE* f = std::fopen(kStatus, "r");
    if (!f) {
        // The module writes it apart and puts it in the place of the old one:
        // for a moment there is none, longer with the card busy copying. Only
        // when it stays away has the module gone (1.4 said so at once).
        if (tr.missingAt < 0.f) tr.missingAt = m_time;
        if (m_transferSeen && m_time - tr.missingAt < 5.f)
            return;
    } else {
        tr.missingAt = -1.f;
    }
    m_transferSeen = f != nullptr;
    if (!f) {
        closeReceivePanel();
        tr.asking = false;
        const bool lost = !tr.asked && !tr.way.empty(); // it was under way and the module is gone
        if (tr.asked && !m_transferList.valid() && m_time - tr.askedAt > 20.f) {
            tr.asked = false;
            tr.way.clear();
            sayTransferEnd("send", "start");
        }
        if (lost) {
            const std::string way = tr.way;
            tr.way.clear();
            sayTransferEnd(way, "ended");
        }
        if (!tr.asked) tr.synced = false;
        return;
    }
    std::string way, phase, error, last, name;
    unsigned serial = tr.serial;
    unsigned long long title = 0, done = 0, total = 0;
    long long need[2] = {}, room[2] = {};
    unsigned replaces = 0;
    bool files = false, partial = false, known = true, net = true, named = false;
    long long bytes[3] = {};
    unsigned dlc = 0, partsHere = 0, partsCan = 0;
    int page = -1;
    std::string with, path;
    std::vector<std::pair<std::string, std::string>> near, missed;
    int batch[6] = {0, 1, 0, 0, 0, 0};
    std::string fault;
    unsigned long long beat = 0;
    char line[700];
    while (std::fgets(line, sizeof(line), f)) {
        line[std::strcspn(line, "\r\n")] = 0;
        char* eq = std::strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        const std::string key = line;
        const char* v = eq + 1;
        if (key == "job") way = v;
        else if (key == "phase") phase = v;
        else if (key == "error") error = v;
        else if (key == "last") last = v;
        else if (key == "name") name = v;
        else if (key == "serial") serial = static_cast<unsigned>(std::strtoul(v, nullptr, 10));
        else if (key == "title") title = std::strtoull(v, nullptr, 16);
        else if (key == "done") done = std::strtoull(v, nullptr, 10);
        else if (key == "total") total = std::strtoull(v, nullptr, 10);
        else if (key == "need") std::sscanf(v, "%lld %lld", &need[0], &need[1]);
        else if (key == "room") std::sscanf(v, "%lld %lld", &room[0], &room[1]);
        else if (key == "replaces") replaces = static_cast<unsigned>(std::strtoul(v, nullptr, 10));
        else if (key == "files") files = *v == '1';
        else if (key == "partial") partial = *v == '1';
        else if (key == "state") net = std::strcmp(v, "nonet") != 0;
        else if (key == "with") with = v;
        else if (key == "parts") std::sscanf(v, "%lld %lld %lld %u %u %u", &bytes[0], &bytes[1], &bytes[2], &dlc, &partsHere, &partsCan);
        else if (key == "page") page = std::atoi(v);
        else if (key == "named") named = *v == '1';
        else if (key == "path") path = v;
        else if (key == "known") known = *v == '1';
        else if (key == "batch") std::sscanf(v, "%d %d %d %d %d %d", &batch[0], &batch[1], &batch[2], &batch[3], &batch[4], &batch[5]);
        else if (key == "fault") fault = v;
        else if (key == "beat") beat = std::strtoull(v, nullptr, 10);
        else if (key == "miss") {
            if (const char* sp = std::strchr(v, ' ')) missed.emplace_back(std::string(v, sp), sp + 1);
        }
        else if (key == "near" && std::strlen(v) > 33) near.emplace_back(std::string(v, 32), v + 33);
    }
    std::fclose(f);
    if (!way.empty() && transferStuck(beat))
        return;
    const bool ended = tr.synced && serial != tr.serial && (last == "send" || last == "receive");
    const bool gone = tr.asking && phase != "asking"; // answered there, or it gave up
    if (gone) {
        tr.asking = false;
        closeReceivePanel();
    }
    const bool fresh = !way.empty() && way != tr.way;
    if (way.empty() && !ended) {
        tr.synced = true;
        tr.serial = serial;
        if (!tr.asked) tr.way.clear();
        // Asked for and never taken: the module was busy with something else.
        else if (!m_transferList.valid() && m_time - tr.askedAt > 40.f) {
            tr.asked = false;
            tr.way.clear();
            sayTransferEnd("send", "busy");
        }
        return;
    }
    if (fresh) {
        tr.answered = false;
        tr.cardShown = false;
        tr.cancelAt = -1.f;
        tr.shown = 0.f;
        tr.askedAt = m_time;
    }
    tr.name = name;
    tr.title = title;
    tr.files = files;
    tr.partial = partial;
    tr.known = known;
    tr.with = with;
    tr.net = net;
    tr.near = std::move(near);
    tr.replaces = replaces;
    tr.named = named;
    tr.page = page;
    tr.path = path;
    tr.batchAt = batch[0];
    tr.batch = std::max(1, batch[1]);
    tr.kind = batch[2];
    tr.ok = batch[3];
    tr.had = batch[4];
    tr.failed = batch[5];
    tr.missed = std::move(missed);
    tr.fault = fault;
    tr.dlc = dlc;
    tr.partsHere = partsHere;
    tr.partsCan = partsCan;
    std::copy(bytes, bytes + 3, tr.partBytes);
    for (int i = 0; i < 2; ++i) { tr.need[i] = need[i]; tr.room[i] = room[i]; }
    tr.total = static_cast<long long>(total);
    tr.done = static_cast<long long>(done);
    tr.synced = true;
    tr.serial = serial;
    if (phase != "copying" || tr.speedAt < 0.f || tr.done < tr.speedFrom) {
        tr.speedFrom = tr.done;
        tr.speedAt = m_time;
        if (phase != "copying") tr.speed = 0.f;
    } else if (m_time - tr.speedAt >= 2.f) {
        tr.speed = static_cast<float>(static_cast<double>(tr.done - tr.speedFrom) / 1048576.0) / (m_time - tr.speedAt);
        tr.speedFrom = tr.done;
        tr.speedAt = m_time;
    }
    if (ended && way.empty()) {
        tr.asked = false;
        tr.way.clear();
        tr.phase.clear();
        sayTransferEnd(last, error);
        return;
    }
    tr.asked = false;
    tr.way = way;
    tr.phase = phase;
    if ((phase == "choosing" || phase == "parts") && !m_send.open && !overlayActive()) // the menu was closed meanwhile
        openSendPanel(title, name);
    else if (m_send.open && (phase == "copying" || phase == "paused"))
        closeSendPanel(false); // accepted: now its card says it
    if (phase == "asking" && !tr.answered)
        askTransfer();
}

#endif

} // namespace cards
