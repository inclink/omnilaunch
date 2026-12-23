// "My other Switch" (OmniLaunch-Mod, Ronda E): Settings > Internet. Pairs the
// owner's two consoles with a 6-digit code and measures the Wi-Fi between
// them. The network side is a system module of its own (projects/share); this
// screen talks to it through small files in config/OmniLaunch/share, and the
// daemon starts it. It runs while this screen is open, with Receive on, and
// while something is sent (CardsSendGame.cpp).

#include "cards/CardsHomeActivity.hpp"
#include "core/DebugLog.hpp"
#include <nxui/core/I18n.hpp>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <system_error>

namespace cards {

namespace {
constexpr const char* kDir = "sdmc:/config/OmniLaunch/share";
constexpr const char* kStart = "sdmc:/config/OmniLaunch/share/start";
constexpr const char* kCommand = "sdmc:/config/OmniLaunch/share/command.txt";
constexpr const char* kCommandTmp = "sdmc:/config/OmniLaunch/share/command.tmp";
constexpr const char* kStatus = "sdmc:/config/OmniLaunch/share/status.txt";
constexpr const char* kPairFile = "sdmc:/config/OmniLaunch/share/pair.bin";

void removeFile(const char* path) {
    std::error_code ec;
    std::filesystem::remove(path, ec);
}

void askStart() {
    if (FILE* f = std::fopen(kStart, "w"))
        std::fclose(f);
}

std::string speedText(long long kbps) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.1f MB/s", static_cast<double>(kbps) / 1000.0);
    return buf;
}
} // namespace

// The name in pair.bin: "PRM1", 16 bytes of id, 32 of name (projects/share).
std::string CardsHomeActivity::otherSwitchName() {
    char b[4 + 16 + 32 + 1] = {};
    FILE* f = std::fopen(kPairFile, "rb");
    if (!f)
        return {};
    const bool ok = std::fread(b, 1, sizeof(b) - 1, f) == sizeof(b) - 1 && std::memcmp(b, "PRM1", 4) == 0;
    std::fclose(f);
    return ok ? std::string(b + 20) : std::string();
}

void CardsHomeActivity::otherSwitchCommand(const std::string& line) {
    // Written apart and renamed: the module never reads half a line.
    if (FILE* f = std::fopen(kCommandTmp, "w")) {
        std::fprintf(f, "%s\n", line.c_str());
        std::fclose(f);
        removeFile(kCommand);
        std::rename(kCommandTmp, kCommand);
    }
}

void CardsHomeActivity::openOtherSwitchSheet() {
    using Row = CardsSheet::Row;
    auto& tr = nxui::I18n::instance();
    std::error_code ec;
    std::filesystem::create_directories(kDir, ec);
    if (!transferActive()) {
        removeFile(kCommand);
        removeFile(kStatus);
    }
    askStart();
    m_other = {};
    m_other.open = true;
    m_other.peer = otherSwitchName();
    m_other.askedAt = m_time;
    m_other.polledAt = m_time;

    CardsSheet::Section s{tr.tr("cards.other_title", "My other Switch"), {}, "wifi", nxui::Color(0.08f, 0.72f, 0.65f)};
    // Nothing is sent before the module answers.
    auto ready = [this]() {
        const bool ok = m_other.state == "ready" || m_other.state == "showing";
        if (!ok) {
            auto& t = nxui::I18n::instance();
            showToast(m_other.state == "nonet" ? t.tr("cards.other_no_wifi", "Connect to a Wi-Fi network")
                                               : t.tr("cards.other_wait", "One moment..."), "wifi");
        }
        return ok;
    };
    Row state;
    state.label = tr.tr("cards.other_paired", "Paired console");
    state.detail = tr.tr("cards.other_paired_desc", "Open this screen on both consoles, on the same Wi-Fi");
    state.value = [this]() { return otherSwitchStateText(); };
    s.rows.push_back(std::move(state));
    Row show;
    show.label = tr.tr("cards.other_show", "Show a code");
    show.detail = tr.tr("cards.other_show_desc", "Type it on the other console");
    show.value = [this]() {
        const std::string& c = m_other.code;
        return c.size() == 6 ? c.substr(0, 3) + " " + c.substr(3) : std::string();
    };
    show.onA = [this, ready]() {
        if (ready())
            otherSwitchCommand(m_other.code.empty() ? "show" : "hide");
    };
    s.rows.push_back(std::move(show));
    Row type;
    type.label = tr.tr("cards.other_type", "Type the code");
    type.detail = tr.tr("cards.other_type_desc", "The 6 digits on the other console");
    type.onA = [this, ready]() {
        if (!ready())
            return;
        auto& t = nxui::I18n::instance();
        requestText(t.tr("cards.other_type", "Type the code"),
                    t.tr("cards.other_type_desc", "The 6 digits on the other console"), std::string(),
                    [this](const std::string& typed) {
                        std::string code;
                        for (const char c : typed)
                            if (c >= '0' && c <= '9')
                                code += c;
                        if (code.size() != 6) {
                            if (!typed.empty())
                                showToast(nxui::I18n::instance().tr("cards.other_six", "The code has 6 digits"), "wifi");
                            return;
                        }
                        otherSwitchCommand("join " + code);
                    });
    };
    s.rows.push_back(std::move(type));
    Row speed;
    speed.label = tr.tr("cards.other_speed", "Test the speed");
    speed.detail = tr.tr("cards.other_speed_desc", "Length: 8 seconds");
    speed.value = [this]() { return m_other.kbps > 0 ? speedText(m_other.kbps) : std::string(); };
    speed.onA = [this, ready]() {
        if (!ready())
            return;
        if (m_other.peer.empty())
            showToast(nxui::I18n::instance().tr("cards.other_pair_first", "Pair the consoles first"), "wifi");
        else
            otherSwitchCommand("speed");
    };
    s.rows.push_back(std::move(speed));
    Row forget;
    forget.label = tr.tr("cards.other_forget", "Forget the other console");
    forget.detail = tr.tr("cards.other_forget_desc", "A new code is needed to pair it again");
    forget.onA = [this]() {
        if (m_other.peer.empty())
            return;
        removeFile(kPairFile); // also when the module is not running
        m_other.peer.clear();
        m_other.forgetting = true;
        otherSwitchCommand("forget");
        showToast(nxui::I18n::instance().tr("cards.other_forgotten", "Console forgotten"), "wifi");
    };
    s.rows.push_back(std::move(forget));
    if (transferActive()) { // also from the console that receives
        Row stop;
        stop.label = tr.tr("cards.send_stop_any", "Stop the transfer");
        stop.value = [this]() { return transferActive() ? transferLabel() : std::string(); };
        stop.onA = [this]() {
            if (transferActive()) cancelTransfer();
        };
        s.rows.push_back(std::move(stop));
    }
    std::vector<CardsSheet::Section> sections;
    sections.push_back(std::move(s));
    openSubSheet(tr.tr("cards.other_title", "My other Switch"), std::move(sections));
}

std::string CardsHomeActivity::otherSwitchStateText() const {
    auto& t = nxui::I18n::instance();
    if (m_other.failed) return t.tr("cards.other_failed", "Could not start. Restart the console");
    if (m_other.state.empty()) return t.tr("cards.other_starting", "Starting...");
    if (m_other.state == "nonet") return t.tr("cards.other_nonet", "No Wi-Fi");
    if (m_other.state == "joining") return t.tr("cards.other_joining", "Looking for the other console...");
    if (m_other.state == "pairing") return t.tr("cards.other_pairing", "Pairing...");
    if (m_other.state == "speed") return t.tr("cards.other_measuring", "Measuring...");
    if (m_other.peer.empty()) return t.tr("cards.other_none", "None");
    return m_other.peer + "  ·  " +
           (m_other.online ? t.tr("cards.other_online", "Nearby") : t.tr("cards.other_offline", "Not seen"));
}

void CardsHomeActivity::pollOtherSwitch() {
    if (!m_other.open)
        return;
    if (!m_sheet.isOpen() || m_sheet.title() != m_subSheetTitle ||
        m_subSheetTitle != nxui::I18n::instance().tr("cards.other_title", "My other Switch")) {
        // With Receive on it goes on listening; and it never stops halfway.
        if (!m_transferListening && !transferActive()) {
            removeFile(kStart);
            otherSwitchCommand("quit");
        }
        m_other = {};
        return;
    }
    if (m_time - m_other.polledAt < 0.5f)
        return;
    m_other.polledAt = m_time;
    FILE* f = std::fopen(kStatus, "r");
    if (!f && m_other.synced) { // being replaced, or gone (see readTransfer)
        if (m_other.missingAt < 0.f) m_other.missingAt = m_time;
        if (m_time - m_other.missingAt < 5.f)
            return;
    }
    m_other.missingAt = -1.f;
    if (!f) {
        // Not up yet, or ended (sleep): ask again, a few times.
        m_other.state.clear();
        m_other.code.clear();
        m_other.online = false;
        m_other.synced = false;
        if (!m_other.failed && m_time - m_other.askedAt > 8.f) {
            if (++m_other.asks >= 3) {
                m_other.failed = true;
                removeFile(kStart);
                DebugLog::log("[other-switch] the module did not start");
            } else {
                m_other.askedAt = m_time;
                askStart();
            }
        }
        return;
    }
    OtherSwitch next = m_other;
    char line[128];
    unsigned serial = m_other.serial;
    std::string error, last;
    while (std::fgets(line, sizeof(line), f)) {
        line[std::strcspn(line, "\r\n")] = 0;
        char* eq = std::strchr(line, '=');
        if (!eq)
            continue;
        *eq = 0;
        const std::string key = line, value = eq + 1;
        if (key == "state") next.state = value;
        else if (key == "code") next.code = value;
        else if (key == "peer") next.peer = value;
        else if (key == "online") next.online = value == "1";
        else if (key == "kbps") next.kbps = std::atoll(value.c_str());
        else if (key == "error") error = value;
        else if (key == "last") last = value;
        else if (key == "serial") serial = static_cast<unsigned>(std::strtoul(value.c_str(), nullptr, 10));
    }
    std::fclose(f);
    next.failed = false;
    next.asks = 0;
    next.askedAt = m_time;
    // The first reading only tells where the module is.
    const bool ended = m_other.synced && serial != m_other.serial;
    next.synced = true;
    next.serial = serial;
    if (next.forgetting) {
        if (next.peer.empty()) next.forgetting = false;
        else next.peer.clear(); // the module has not read it yet
    }
    m_other = std::move(next);
    if (!ended || last == "forget" || last == "send" || last == "receive") // CardsSendGame.cpp says those
        return;
    auto& t = nxui::I18n::instance();
    if (error.empty()) {
        if (last == "pair") {
            m_audio.playSfx(Sfx::ConfirmPositive);
            showToast(t.tr("cards.other_done", "Paired with") + " " + m_other.peer, "wifi");
        } else if (last == "speed") {
            m_audio.playSfx(Sfx::ConfirmPositive);
            showToast(t.tr("cards.other_speed_result", "Speed between the consoles:") + " " + speedText(m_other.kbps), "wifi");
        }
        return;
    }
    m_audio.playSfx(Sfx::ToggleOff);
    DebugLog::log("[other-switch] %s", error.c_str());
    showToast(error == "badcode"  ? t.tr("cards.other_e_code", "Wrong code. Use the new code")
            : error == "version"  ? t.tr("cards.other_e_version", "Both consoles need the same build")
            : error == "unpaired" ? t.tr("cards.other_e_unpaired", "Pair the consoles again")
            : error == "refused"  ? t.tr("cards.other_e_refused", "The other console is not showing a code")
                                  : t.tr("cards.other_e_network", "The other console was not found"),
              "wifi");
}

} // namespace cards
