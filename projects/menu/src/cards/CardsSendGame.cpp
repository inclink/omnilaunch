// Sending a game, a ROM or a homebrew to the owner's other console (Ronda 84):
// the + menu of a card. The module of "My other Switch" (projects/share) does
// it; this side says what to send, asks when something arrives and shows how it
// goes, in the same island as an installation. The other console listens while
// Receive is on there (or its "My other Switch" screen is open). No pairing is
// needed (Ronda 85): Receive on one, + on the other. The first time, the other
// one always asks.

#include "cards/CardsHomeActivity.hpp"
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
constexpr const char* kJob = "sdmc:/config/OmniLaunch/share/job.txt";
constexpr const char* kStartError = "sdmc:/config/OmniLaunch/share/start_error.txt";
constexpr const char* kRoot = "sdmc:/";
constexpr long long kSpare = 64ll << 20; // left free, as the module does
constexpr std::size_t kMaxFiles = 4000;

std::string sizeText(long long bytes) {
    char b[32];
    if (bytes >= 1ll << 30) std::snprintf(b, sizeof(b), "%.1f GB", static_cast<double>(bytes) / (1ll << 30));
    else if (bytes >= 1ll << 20) std::snprintf(b, sizeof(b), "%.1f MB", static_cast<double>(bytes) / (1ll << 20));
    else std::snprintf(b, sizeof(b), "%.0f KB", std::max(1.0, static_cast<double>(bytes) / 1024.0));
    return b;
}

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

#ifdef SWITCHU_MENU

// In the + menu of every card that is a game, a ROM or a homebrew.
bool CardsHomeActivity::canOfferSend(const CardEntry& card) const {
    if (card.system || card.needsDownload)
        return false;
    if (card.isRom || card.isHomebrew)
        return !fromRoot(card.isRom ? card.romPath : card.homebrewPath).empty();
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
    const std::string title = card.app.title;
    const std::string path = card.isRom ? card.romPath : files ? card.homebrewPath : std::string();
    const bool rom = card.isRom;
    // The tab, only when it is not its own; the name, only when it was written.
    int page = -1;
    if (!rom) {
        page = homePage(titleId, title, card.app.englishTitle, path);
        if (page == naturalPage(titleId, title, card.app.englishTitle, path)) page = -1;
    }
    startSend(titleId, title, path, rom, page, m_core.config().hasCustomTitle(titleId));
    openSendPanel(titleId, title);
}

void CardsHomeActivity::startSend(std::uint64_t titleId, const std::string& title, const std::string& path, bool rom,
                                  int page, bool named) {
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
    m_transfer.title = titleId;
    m_transfer.name = title;
    m_audio.playSfx(Sfx::ConfirmPositive);
    // Listing a big folder takes a while: not on this thread.
    m_transferList = std::async(std::launch::async, [titleId, title, path, rom, page, named]() {
        std::error_code ec;
        fs::create_directories(kDir, ec);
        std::vector<std::string> files;
        if (!path.empty()) {
            if (rom) addRom(path, files);
            else addHomebrew(path, files);
            if (files.empty() || files.size() > kMaxFiles)
                return false;
        }
        std::FILE* f = std::fopen(kJob, "w");
        if (!f)
            return false;
        std::string name = title;
        for (char& c : name)
            if (static_cast<unsigned char>(c) < 0x20) c = ' ';
        if (path.empty()) std::fprintf(f, "game %016llx\n", static_cast<unsigned long long>(titleId));
        else std::fprintf(f, "files\ntitle %016llx\n", static_cast<unsigned long long>(titleId));
        std::fprintf(f, "name %.250s\n", name.c_str());
        for (const auto& p : files)
            std::fprintf(f, "file %s\n", fromRoot(p).c_str());
        for (const auto& [there, here] : CardsArtSources::picturesOf(titleId))
            std::fprintf(f, "art %s|%s\n", there.c_str(), here.c_str());
        if (page >= 0) std::fprintf(f, "page %d\n", page);
        if (named) std::fprintf(f, "named 1\n");
        return std::fclose(f) == 0;
    });
    DebugLog::log("[send] asked %016llX", static_cast<unsigned long long>(titleId));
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
    otherSwitchCommand("cancel");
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
        otherSwitchCommand("reject");
        tr.answered = true;
        return;
    }
    // The first time from a console, always asked: it installs programs here.
    if (m_core.config().receiveAutoAccept && tr.known && tr.replaces == 0) {
        const bool toMemory = !tr.files && memory && (m_core.config().cartInstallTarget == 4 || !sd);
        otherSwitchCommand(tr.files ? "accept 0" : toMemory ? "accept 4" : "accept 5");
        tr.answered = true;
        m_audio.playSfx(Sfx::Activate);
        notifyBuzz();
        showToast(t.tr("cards.receive_receiving", "Receiving from") + " " + tr.with, "download");
        return;
    }
    if (!m_userSelect || m_userSelect->isActive())
        return; // after the one on screen
    auto answer = [this](const char* what) {
        m_transfer.asking = false;
        otherSwitchCommand(what);
    };
    std::string body = tr.with + " " + t.tr("cards.receive_wants", "wants to send you") + ":\n" + tr.name +
                       "  (" + sizeText(tr.total) + ")";
    if (tr.replaces > 0)
        body += "\n\n" + t.tr("cards.send_replaces", "Files that will be replaced") + ": " + std::to_string(tr.replaces);
    std::vector<OverlayDialog::ButtonDef> buttons;
    buttons.push_back({t.tr("cards.receive_reject", "Decline"), [answer]() { answer("reject"); }, true});
    int first = 1;
    if (tr.files) {
        buttons.push_back({t.tr("cards.receive_accept", "Accept"), [answer]() { answer("accept 0"); }, true});
    } else {
        // What of it comes, when it is not the game alone.
        if (tr.partsHere != 1 && tr.partsHere != 0) {
            std::string what;
            const auto add = [&what](const std::string& s) { what += (what.empty() ? "" : ", ") + s; };
            if (tr.partsHere & 1) add(t.tr("cards.send_part_base", "Base game"));
            if (tr.partsHere & 2) add(t.tr("cards.send_part_update", "Update"));
            if (tr.partsHere & 4) add(tr.dlc > 1 ? std::to_string(tr.dlc) + " DLC" : std::string("DLC"));
            body += "\n" + what;
        }
        body += "\n" + t.tr("cards.send_no_saves", "Save data is not included.");
        body += "\n\n" + t.tr("cards.send_where", "Where do you want to install it?");
        if (sd)
            buttons.push_back({t.tr("cards.install_sd", "micro SD card"), [answer]() { answer("accept 5"); }, true});
        if (memory) {
            if (sd && m_core.config().cartInstallTarget == 4) first = 2;
            buttons.push_back({t.tr("cards.install_nand", "System memory"), [answer]() { answer("accept 4"); }, true});
        }
    }
    tr.asking = tr.answered = true;
    m_audio.playSfx(Sfx::ModalShow);
    notifyBuzz();
    m_userSelect->show(t.tr("cards.send_incoming", "From another Switch"), body, std::move(buttons), first,
                       [answer]() { answer("reject"); });
    focusManager().setFocus(m_userSelect.get());
}

void CardsHomeActivity::sayTransferEnd(const std::string& way, const std::string& error) {
    auto& t = nxui::I18n::instance();
    const bool sent = way == "send";
    const std::string name = m_transfer.name;
    DebugLog::log("[send] %s ended: %s", way.c_str(), error.empty() ? "done" : error.c_str());
    closeSendPanel(false);
    if (!sent && !m_transfer.files) {
        if (error.empty()) m_incomingEndedAt = m_time; // until the console lists it
        else dropIncomingCard();
    }
    if (error.empty()) {
        m_audio.playSfx(Sfx::ConfirmPositive);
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
        }
        if (!sent && m_transfer.files) {
            m_catalog.refreshPageFiles(m_core.threadPool(), m_core.config());
        } else if (!sent) {
            m_catalog.dropIcon(m_transfer.title);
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
    else if (error == "nonet") why = t.tr("cards.other_no_wifi", "Connect to a Wi-Fi network");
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
    else if (error == "unpaired") why = t.tr("cards.other_e_unpaired", "Pair the consoles again");
    else if (error == "version") why = t.tr("cards.other_e_version", "Both consoles need the same build");
    else if (error == "path") why = t.tr("cards.send_e_path", "Only files in the roms and switch folders can be sent.");
    else if (error == "fat32") why = t.tr("cards.send_e_fat32", "The micro SD card of the other console is FAT32: files over 4 GB do not fit.");
    else if (error == "busy") why = t.tr("cards.send_e_busy", "The other console is busy. Try again.");
    else why = t.tr("cards.send_e_failed", "The transfer could not be completed.") + " (" + error + ")";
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
    if (id != came.id)
        CardsArtSources::movePictures(came.id, id);
    // As it was on the other console, unless the owner of this one had said.
    if (came.named && !config.hasCustomTitle(id))
        config.setCustomTitle(id, came.name);
    if (came.page >= 0 && file.romPage < 0 && config.cards.movedPage(id) < 0)
        config.cards.setMovedPage(id, came.page);
    config.noteOpened(id, config.nextLastOpenedAt());
    m_configSaveDirty = true;
    m_art.invalidate(); // its pictures came too
    m_catalog.dropIcon(id);
    const auto before = m_catalog.pageIds();
    m_catalog.rebuild(config); // also makes a tab that had nothing available
    const int page = file.romPage >= 0 ? file.romPage
                   : came.path.empty() ? homePage(id, game->title, game->englishTitle, {})
                                       : homePage(id, file.title, file.title, file.path);
    const auto shown = pages::shown(config.cards);
    const bool there = std::find(shown.begin(), shown.end(), page) != shown.end();
    DebugLog::log("[send] arrived %016llX, page %d%s", static_cast<unsigned long long>(id), page, there ? "" : " (hidden)");
    if (there && page != m_page)
        goToPage(page, 0);
    else
        beginReflow(before);
    const int at = there ? m_catalog.indexOf(id) : -1;
    m_selected = at >= 0 ? at : std::clamp(m_selected, 0, std::max(0, m_catalog.count() - 1));
    m_scroll = static_cast<float>(m_selected);
    m_detailChangedAt = m_time;
    if (at >= 0) m_topZone = m_panelZone = false;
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
            otherSwitchCommand("send");
            if (std::FILE* f = std::fopen(kStart, "w")) std::fclose(f);
        } else {
            tr.asked = false;
            tr.way.clear();
            sayTransferEnd("send", "read");
        }
        tr.askedAt = m_time;
    }
    if (tr.pairAt < 0.f || m_time - tr.pairAt > 5.f) { // one small file, now and then
        tr.pairAt = m_time;
        m_transferPaired = !otherSwitchName().empty();
    }
    // With Receive on, the module listens for other consoles too.
    const bool listen = m_receiver && m_status.receiveListening;
    if (listen && m_time - m_transferTouchedAt > (m_transferSeen ? 90.f : 6.f)) {
        m_transferTouchedAt = m_time;
        std::error_code ec;
        fs::create_directories(kDir, ec);
        if (std::FILE* f = std::fopen(kStart, "w")) std::fclose(f);
    }
    if (m_transferListening && !listen && !m_other.open && !transferActive()) {
        std::error_code ec;
        fs::remove(kStart, ec);
        otherSwitchCommand("quit");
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
    if (m_time - tr.polledAt >= 0.5f && (m_transferPaired || listen || transferActive())) {
        tr.polledAt = m_time;
        readTransfer();
    }
    showIncomingCard();
    pollArrival();
    if (m_incomingEndedAt >= 0.f && (!m_catalog.incoming() || m_time - m_incomingEndedAt > 30.f)) {
        m_incomingEndedAt = -1.f;
        dropIncomingCard(); // the console never listed it
    }
    // Not while its window is still looking or asking: that says it already.
    if (transferActive() && !tr.asked && !cartInstallActive() &&
        (tr.phase == "copying" || tr.phase == "paused" || tr.phase == "lost" || tr.phase == "finishing")) {
        m_status.installProgress = tr.total > 0 ? std::clamp(static_cast<float>(static_cast<double>(tr.done) / tr.total), 0.f, 1.f) : 0.f;
        m_status.installLabel = transferLabel();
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
        if (tr.asking && m_userSelect) m_userSelect->hide();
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
    std::vector<std::pair<std::string, std::string>> near;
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
        else if (key == "near" && std::strlen(v) > 33) near.emplace_back(std::string(v, 32), v + 33);
    }
    std::fclose(f);
    const bool ended = tr.synced && serial != tr.serial && (last == "send" || last == "receive");
    const bool gone = tr.asking && phase != "asking"; // answered there, or it gave up
    if (gone) {
        tr.asking = false;
        if (m_userSelect && m_userSelect->isActive()) m_userSelect->hide();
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
