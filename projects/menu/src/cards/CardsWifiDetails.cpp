// CardsHomeActivity, Wi-Fi (3.1): the network in use (band, signal, addresses,
// NAT) and how a saved one is set (addresses, DNS, proxy, MTU), as Nintendo's
// "change settings". A page over the list of CardsWifi.cpp.

#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsWifiSheet.hpp"
#include "cards/CardsMotion.hpp"
#include "core/DebugLog.hpp"
#include "home/HomeCore.hpp"
#include <nxui/core/I18n.hpp>
#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace cards {

namespace {

enum Act {
    OpenSettings = 1, Measure, Remove, Band,
    Joins, IpMode, Ip, Mask, Gateway, DnsMode, Dns1, Dns2, Proxy, Server, Port, Login, User, Password, Mtu, Save,
};
constexpr float kPairTall = 54.f, kHeadTall = 34.f, kLineTall = 56.f, kLineGap = 8.f;
const nxui::Rect kArea{kList.x, kPanel.y + 104.f, kListW, kPanel.height - 104.f - 14.f}; // under the title

const char* wrongText(::wifi::Wrong w) {
    switch (w) {
    case ::wifi::Wrong::Ip: return "cards.wifi_bad_ip";
    case ::wifi::Wrong::Mask: return "cards.wifi_bad_mask";
    case ::wifi::Wrong::Gateway: return "cards.wifi_bad_gateway";
    case ::wifi::Wrong::Dns: return "cards.wifi_bad_dns";
    default: return "cards.wifi_bad_server";
    }
}

} // namespace

void CardsHomeActivity::openWifiDetails() {
    Wifi& w = *m_wifi;
    const auto here = std::find_if(w.snap.networks.begin(), w.snap.networks.end(), [](const ::wifi::Network& n) { return n.current; });
    if (here == w.snap.networks.end())
        return;
    if (here->ssid != w.target.ssid)
        w.forget();
    w.target = *here;
    w.page = w.shown = Wifi::Page::Details;
    w.line = 0;
    w.pageScroll = 0.f;
    w.finger.stop();
    w.lines.clear();
    w.noteAt = -100.f;
    w.control.inspect();
    m_audio.playSfx(Sfx::Activate);
}

// How w.target is set: read first, shown when it is here.
void CardsHomeActivity::openWifiSettings() {
    Wifi& w = *m_wifi;
    if (w.page == Wifi::Page::Settings) // back to it from a notice: as it was left
        return;
    if (!w.target.saved || !w.control.read(w.target)) {
        w.say(nxui::I18n::instance().tr("cards.wifi_busy", "One moment..."), m_time);
        return;
    }
    w.wantSettings = true;
    w.fromDetails = w.page == Wifi::Page::Details;
    m_audio.playSfx(Sfx::Activate);
}

void CardsHomeActivity::saveWifiSettings() {
    Wifi& w = *m_wifi;
    auto& t = nxui::I18n::instance();
    if (const auto wrong = ::wifi::check(w.settings); wrong != ::wifi::Wrong::No) {
        w.say(t.tr(wrongText(wrong), "Check the settings"), m_time);
        m_audio.playSfx(Sfx::ToggleOff);
        return;
    }
    if (!w.control.configure(w.target, w.settings)) {
        w.say(t.tr("cards.wifi_busy", "One moment..."), m_time);
        return;
    }
    w.saving = true;
    w.mode = w.askShows = Wifi::Mode::Connecting;
    w.noteAt = -100.f;
    m_audio.playSfx(Sfx::ModalShow);
}

void CardsHomeActivity::leaveWifiPage() {
    Wifi& w = *m_wifi;
    // From the settings to what opened them.
    w.page = w.page == Wifi::Page::Settings && w.fromDetails ? Wifi::Page::Details : Wifi::Page::List;
    if (w.page != Wifi::Page::List) w.shown = w.page;
    w.line = 0;
    w.pageScroll = 0.f;
    w.finger.stop();
    m_audio.playSfx(Sfx::ModalHide);
}

void CardsHomeActivity::buildWifiLines() {
    Wifi& w = *m_wifi;
    auto& t = nxui::I18n::instance();
    using L = Wifi::Line;
    auto& ls = w.lines;
    ls.clear();
    const auto yes = [&](bool on) { return on ? t.tr("cards.on", "On") : t.tr("cards.off", "Off"); };
    const auto pair = [&](std::string a, std::string av, std::string b, std::string bv) {
        L l{L::Pair, std::move(a), std::move(av), std::move(b), std::move(bv)};
        l.tall = kPairTall;
        ls.push_back(std::move(l));
    };
    const auto head = [&](std::string a) {
        L l{L::Head, std::move(a), {}, {}, {}};
        l.tall = kHeadTall;
        ls.push_back(std::move(l));
    };
    const auto row = [&](int act, std::string a, std::string v = {}) -> L& {
        L l{L::Row, std::move(a), std::move(v), {}, {}};
        l.act = act;
        l.tall = kLineTall;
        ls.push_back(std::move(l));
        return ls.back();
    };
    if (w.shown == Wifi::Page::Details) {
        const ::wifi::Details& d = w.snap.details;
        const bool ready = d.id > 0 && d.known && d.ssid == w.target.ssid;
        const std::string wait = "...";
        const auto ip = [&](const ::wifi::Ip& a) { return !ready ? wait : a == ::wifi::Ip{} ? std::string("-") : ::wifi::ipText(a); };
        // The band: from the access point itself; or from the search, where one
        // name may be on both.
        std::string band = wait;
        int channel = ready ? d.channel : 0;
        if (channel == 0 && w.target.on24 != w.target.on5) channel = w.target.channel;
        if (channel > 0)
            band = std::string(channel > 14 ? "5 GHz" : "2.4 GHz") + "  \u00B7  " + t.tr("cards.wifi_channel", "channel") + " " + std::to_string(channel);
        else if (w.target.on24 && w.target.on5)
            band = "2.4 / 5 GHz";
        else if (ready)
            band = t.tr("cards.wifi_unknown", "Not available");
        const int rssi = ready && d.rssi < 0 ? d.rssi : w.target.rssi;
        const std::string how = rssi >= -55 ? t.tr("cards.wifi_signal_best", "Excellent") : rssi >= -67 ? t.tr("cards.wifi_signal_good", "Good")
                              : rssi >= -75 ? t.tr("cards.wifi_signal_fair", "Fair") : t.tr("cards.wifi_signal_weak", "Weak");
        std::string nat = wait;
        if (ready && !d.measuring) {
            using K = ::nat::Kind;
            nat = d.nat.kind == K::Open ? t.tr("cards.nat_a", "Type A, open") : d.nat.kind == K::Moderate ? t.tr("cards.nat_b", "Type B, normal")
                : d.nat.kind == K::Strict ? t.tr("cards.nat_d", "Type D, strict") : d.nat.kind == K::Blocked ? t.tr("cards.nat_f", "Type F, blocked")
                                          : t.tr("cards.wifi_unknown", "Not available");
        } else if (ready) {
            nat = t.tr("cards.nat_measuring", "Measuring...");
        }
        pair(t.tr("cards.wifi_band", "Band"), band, t.tr("cards.wifi_signal", "Signal"), how + "  (" + std::to_string(rssi) + " dBm)");
        pair("Internet", !ready ? wait : d.online ? t.tr("cards.wifi_online", "Connected") : t.tr("cards.wifi_offline", "No access"),
             t.tr("cards.wifi_nat", "NAT type"), nat);
        pair(t.tr("cards.net_ip", "IP address"), ip(d.ip), t.tr("cards.wifi_public", "Public IP"),
             !ready || d.measuring ? wait : d.nat.address.empty() ? std::string("-") : d.nat.address);
        pair(t.tr("cards.wifi_gateway", "Gateway"), ip(d.gateway), t.tr("cards.wifi_mask", "Subnet mask"), ip(d.mask));
        pair(t.tr("cards.wifi_dns1", "Primary DNS"), ip(d.dns1), t.tr("cards.wifi_dns2", "Secondary DNS"), ip(d.dns2));
        pair(t.tr("cards.wifi_mac", "MAC address"), !ready ? wait : d.mac.empty() ? std::string("-") : d.mac, "Proxy  \u00B7  MTU",
             !ready ? wait : yes(d.proxy) + "  \u00B7  " + std::to_string(d.mtu));
        // The other band (4.2). From 5 GHz back, only where there is somewhere to go.
        const bool on5 = channel > 14;
        if (channel > 0 && (!on5 || ::wifi::otherBand(w.snap.networks, w.target, false) >= 0)) {
            const int to = ::wifi::otherBand(w.snap.networks, w.target, !on5);
            row(Band, on5 ? t.tr("cards.wifi_to_24", "Switch to 2.4 GHz") : t.tr("cards.wifi_to_5", "Switch to 5 GHz"),
                to >= 0 ? w.snap.networks[static_cast<std::size_t>(to)].name
                        : w.target.on5 ? t.tr("cards.wifi_same_name", "Same name") : t.tr("cards.wifi_no_5", "Not found")).opens = to >= 0;
        }
        if (w.target.saved)
            row(OpenSettings, t.tr("cards.wifi_settings", "Network settings"), t.tr("cards.wifi_settings_what", "IP, DNS, proxy, MTU")).opens = true;
        row(Measure, t.tr("cards.wifi_measure", "Measure again"));
        if (w.target.saved)
            row(Remove, t.tr("cards.wifi_remove", "Delete network")).danger = true;
    } else {
        const ::wifi::Settings& s = w.settings;
        const auto mode = [&](bool automatic) { return automatic ? t.tr("cards.wifi_auto", "Automatic") : t.tr("cards.wifi_manual", "Manual"); };
        const auto shown = [&](const ::wifi::Ip& a) { return a == ::wifi::Ip{} ? std::string("-") : ::wifi::ipText(a); };
        const auto text = [](const std::string& v) { return v.empty() ? std::string("-") : v; };
        row(Joins, t.tr("cards.wifi_joins", "Connect automatically"), yes(s.joins));
        head(t.tr("cards.wifi_group_ip", "IP address"));
        row(IpMode, t.tr("cards.wifi_ip_mode", "IP settings"), mode(s.autoIp));
        if (!s.autoIp) {
            row(Ip, t.tr("cards.net_ip", "IP address"), shown(s.ip)).opens = true;
            row(Mask, t.tr("cards.wifi_mask", "Subnet mask"), shown(s.mask)).opens = true;
            row(Gateway, t.tr("cards.wifi_gateway", "Gateway"), shown(s.gateway)).opens = true;
        }
        head("DNS");
        row(DnsMode, t.tr("cards.wifi_dns_mode", "DNS settings"), mode(s.autoDns));
        if (!s.autoDns) {
            row(Dns1, t.tr("cards.wifi_dns1", "Primary DNS"), shown(s.dns1)).opens = true;
            row(Dns2, t.tr("cards.wifi_dns2", "Secondary DNS"), shown(s.dns2)).opens = true;
        }
        head("Proxy");
        row(Proxy, t.tr("cards.wifi_proxy", "Proxy server"), yes(s.proxy));
        if (s.proxy) {
            row(Server, t.tr("cards.wifi_server", "Server"), text(s.server)).opens = true;
            row(Port, t.tr("cards.wifi_port", "Port"), std::to_string(s.port)).opens = true;
            row(Login, t.tr("cards.wifi_login", "Sign-in"), yes(s.login));
            if (s.login) {
                row(User, t.tr("cards.wifi_user", "User"), text(s.user)).opens = true;
                row(Password, t.tr("cards.wifi_password", "Password"), s.password.empty() ? "-" : std::string(8, '*')).opens = true;
            }
        }
        head(t.tr("cards.wifi_group_more", "Other"));
        row(Mtu, "MTU", std::to_string(s.mtu)).opens = true;
        row(Save, t.tr("button.save", "Save")).strong = true;
    }
    float y = 0.f;
    for (auto& l : ls) {
        l.y = y;
        y += l.tall + kLineGap;
    }
    const int n = static_cast<int>(ls.size());
    w.line = std::clamp(w.line, 0, std::max(0, n - 1));
    for (int i = w.line; i < n; ++i) // never on a title
        if (ls[static_cast<std::size_t>(i)].kind == L::Row) { w.line = i; break; }
}

float CardsHomeActivity::wifiPageMost() const {
    const auto& ls = m_wifi->lines;
    return ls.empty() ? 0.f : std::max(0.f, ls.back().y + ls.back().tall + 6.f - kArea.height);
}

void CardsHomeActivity::updateWifiPage(float dt) {
    Wifi& w = *m_wifi;
    if (w.snap.settingsId != w.settingsId) { // how it is set has arrived
        w.settingsId = w.snap.settingsId;
        if (w.wantSettings) {
            w.wantSettings = false;
            if (w.snap.settingsOk) {
                w.settings = w.settingsWere = w.snap.settings;
                w.page = w.shown = Wifi::Page::Settings;
                w.line = 0;
                w.pageScroll = 0.f;
                w.finger.stop();
            } else {
                w.say(nxui::I18n::instance().tr("cards.wifi_settings_unread", "The settings could not be read"), m_time);
                m_audio.playSfx(Sfx::ToggleOff);
            }
        }
    }
    if (w.page == Wifi::Page::List)
        return;
    if (w.page == Wifi::Page::Details) // lost, or another one now
        if (std::none_of(w.snap.networks.begin(), w.snap.networks.end(), [&w](const ::wifi::Network& n) { return n.current && n.ssid == w.target.ssid; }) &&
            w.snap.busy == ::wifi::Busy::No && w.mode == Wifi::Mode::Browse) {
            w.page = Wifi::Page::List;
            return;
        }
    buildWifiLines();
    const float most = wifiPageMost();
    if (w.freeScroll) {
        w.finger.glide(dt, w.pageScroll, most);
        return;
    }
    float to = std::clamp(w.pageScroll, 0.f, most);
    if (!w.lines.empty()) {
        const auto& l = w.lines[static_cast<std::size_t>(w.line)];
        const auto first = std::find_if(w.lines.begin(), w.lines.end(), [](const Wifi::Line& x) { return x.kind == Wifi::Line::Row; });
        // What is above the first row (the details) shows with it if it fits.
        const float top = first != w.lines.end() && &*first == &l && l.y + l.tall <= kArea.height ? 0.f : l.y - 44.f;
        to = std::min(std::max(to, l.y + l.tall + 14.f - kArea.height), std::max(0.f, top));
        to = std::clamp(to, 0.f, most);
    }
    w.pageScroll += (to - w.pageScroll) * (1.f - std::exp(-dt * 16.f));
}

// One of the numbers or words of the settings, typed.
void CardsHomeActivity::typeWifiSetting(int act) {
    Wifi& w = *m_wifi;
    auto& t = nxui::I18n::instance();
    const ::wifi::Settings& s = w.settings;
    const auto ip = [](const ::wifi::Ip& a) { return a == ::wifi::Ip{} ? std::string() : ::wifi::ipText(a); };
    std::string label, was;
    int most = 15;
    switch (act) {
    case Ip: was = ip(s.ip); break;
    case Mask: was = ip(s.mask); break;
    case Gateway: was = ip(s.gateway); break;
    case Dns1: was = ip(s.dns1); break;
    case Dns2: was = ip(s.dns2); break;
    case Server: was = s.server; most = 99; break;
    case Port: was = std::to_string(s.port); most = 5; break;
    case User: was = s.user; most = 31; break;
    case Password: was = s.password; most = 31; break;
    default: was = std::to_string(s.mtu); most = 4; break;
    }
    label = w.lines[static_cast<std::size_t>(w.line)].label;
    w.typing = true;
    requestText(label, act <= Dns2 ? t.tr("cards.wifi_ip_guide", "Four numbers with dots: 192.168.1.10") : label, was, [this, act](const std::string& v) {
        if (!wifiOpen())
            return;
        Wifi& x = *m_wifi;
        ::wifi::Settings& to = x.settings;
        bool good = true;
        const auto number = [&](int low, int high, int& out) {
            const int n = !v.empty() && v.size() <= 5 && v.find_first_not_of("0123456789") == std::string::npos ? std::atoi(v.c_str()) : -1;
            good = n >= low && n <= high;
            if (good) out = n;
        };
        const auto address = [&](::wifi::Ip& out, bool mayBeEmpty = false) {
            if (mayBeEmpty && v.empty()) { out = {}; return; }
            ::wifi::Ip n{};
            good = ::wifi::readIp(v, n);
            if (good) out = n;
        };
        switch (act) {
        case Ip: address(to.ip); break;
        case Mask: address(to.mask); good = good && ::wifi::validMask(to.mask); break;
        case Gateway: address(to.gateway); break;
        case Dns1: address(to.dns1); break;
        case Dns2: address(to.dns2, true); break;
        case Server: to.server = v; break;
        case Port: number(1, 65535, to.port); break;
        case User: to.user = v; break;
        case Password: to.password = v; break;
        default: number(576, 1500, to.mtu); break;
        }
        if (!good) {
            x.say(nxui::I18n::instance().tr(act == Mtu ? "cards.wifi_bad_mtu" : act == Port ? "cards.wifi_bad_port" : act == Mask ? "cards.wifi_bad_mask" : "cards.wifi_bad_ip",
                                            "That value is not valid"), m_time);
            m_audio.playSfx(Sfx::ToggleOff);
        }
    }, most);
}

void CardsHomeActivity::runWifiLine(int index) {
    Wifi& w = *m_wifi;
    if (index < 0 || index >= static_cast<int>(w.lines.size()) || w.lines[static_cast<std::size_t>(index)].kind != Wifi::Line::Row)
        return;
    auto& t = nxui::I18n::instance();
    ::wifi::Settings& s = w.settings;
    const auto& d = w.snap.details;
    const auto flip = [&](bool& on) {
        on = !on;
        m_audio.playSfx(on ? Sfx::ThemeToggle : Sfx::ToggleOff);
    };
    const int act = w.lines[static_cast<std::size_t>(index)].act;
    switch (act) {
    case OpenSettings: openWifiSettings(); break;
    case Band: {
        const int channel = d.known && d.ssid == w.target.ssid && d.channel > 0 ? d.channel : w.target.channel;
        const int to = ::wifi::otherBand(w.snap.networks, w.target, channel <= 14);
        if (to >= 0) {
            w.page = Wifi::Page::List;
            w.focus = to;
            chooseWifi(to);
            return;
        }
        w.title = t.tr("cards.wifi_to_5", "Switch to 5 GHz");
        w.why = w.target.on5 ? t.tr("cards.wifi_same_name_why", "Both bands share a name: the console chooses")
                             : t.tr("cards.wifi_no_5_why", "There is no 5 GHz network from this router nearby");
        w.items = {{t.tr("button.ok", "OK"), Wifi::ActClose}};
        w.item = 0;
        w.mode = w.askShows = Wifi::Mode::Failed;
        m_audio.playSfx(Sfx::ModalShow);
        break;
    }
    case Measure:
        if (w.control.inspect()) m_audio.playSfx(Sfx::Activate);
        break;
    case Remove: // asks first: it is the one in use
        w.title = w.target.name;
        w.why = t.tr("cards.wifi_remove_why", "The console will disconnect and forget its password");
        w.items = {{t.tr("cards.wifi_remove", "Delete network"), Wifi::ActRemove}, {t.tr("button.cancel", "Cancel"), Wifi::ActClose}};
        w.item = 1;
        w.mode = w.askShows = Wifi::Mode::Failed;
        m_audio.playSfx(Sfx::ModalShow);
        break;
    case Joins: flip(s.joins); break;
    case Proxy: flip(s.proxy); break;
    case Login: flip(s.login); break;
    case IpMode:
        flip(s.autoIp);
        // To begin with, what it has now by itself.
        if (!s.autoIp && s.ip == ::wifi::Ip{} && w.target.current && d.known && d.ssid == w.target.ssid) {
            s.ip = d.ip;
            s.mask = d.mask;
            s.gateway = d.gateway;
        }
        break;
    case DnsMode:
        flip(s.autoDns);
        if (!s.autoDns && s.dns1 == ::wifi::Ip{} && w.target.current && d.known && d.ssid == w.target.ssid) {
            s.dns1 = d.dns1;
            s.dns2 = d.dns2;
        }
        break;
    case Save: saveWifiSettings(); break;
    default:
        m_audio.playSfx(Sfx::Activate);
        typeWifiSetting(act);
        break;
    }
    if (w.page != Wifi::Page::List) buildWifiLines();
}

void CardsHomeActivity::handleWifiPage(nxui::Input& in) {
    using B = nxui::Button;
    Wifi& w = *m_wifi;
    auto& t = nxui::I18n::instance();
    const float tx = in.touchX(), ty = in.touchY(), most = wifiPageMost();
    const auto back = [&]() {
        if (w.page == Wifi::Page::Settings && !(w.settings == w.settingsWere)) {
            w.title = t.tr("cards.wifi_settings_unsaved", "Unsaved changes");
            w.why = w.target.name;
            w.items = {{t.tr("button.save", "Save"), Wifi::ActKeep}, {t.tr("cards.wifi_settings_drop", "Discard changes"), Wifi::ActDrop},
                       {t.tr("button.cancel", "Cancel"), Wifi::ActClose}};
            w.item = 0;
            w.mode = w.askShows = Wifi::Mode::Failed;
            m_audio.playSfx(Sfx::ModalShow);
            return;
        }
        leaveWifiPage();
    };
    if (in.touchDown()) {
        w.finger.stop();
        if (kPanel.contains(tx, ty)) w.finger.down(ty, m_time);
    } else if (in.isTouching() && w.finger.drag(ty, m_time, w.pageScroll, most)) {
        w.freeScroll = true;
    }
    if (in.touchUp()) {
        if (w.finger.up(m_time))
            return;
        if (!kPanel.contains(tx, ty) || (tx < kList.x + 70.f && ty < kArea.y)) { // outside, or the arrow
            back();
            return;
        }
        if (!kArea.contains(tx, ty))
            return;
        for (int i = 0; i < static_cast<int>(w.lines.size()); ++i) {
            const auto& l = w.lines[static_cast<std::size_t>(i)];
            const float y = kArea.y + l.y - w.pageScroll;
            if (l.kind == Wifi::Line::Row && ty >= y && ty <= y + l.tall) {
                w.line = i;
                runWifiLine(i);
                return;
            }
        }
        return;
    }
    const bool up = in.isStep(B::DUp) || in.isStep(B::LStickU), down = in.isStep(B::DDown) || in.isStep(B::LStickD);
    const bool side = in.isDown(B::DLeft) || in.isDown(B::DRight) || in.isDown(B::LStickL) || in.isDown(B::LStickR);
    if (up || down || side || in.isDown(B::A)) {
        w.freeScroll = false;
        w.finger.stop();
    }
    if (up || down) {
        const int step = down ? 1 : -1, n = static_cast<int>(w.lines.size());
        for (int i = w.line + step; i >= 0 && i < n; i += step)
            if (w.lines[static_cast<std::size_t>(i)].kind == Wifi::Line::Row) {
                w.line = i;
                w.noteAt = -100.f;
                m_audio.playSfx(Sfx::Navigate);
                break;
            }
    }
    if (in.isDown(B::B)) {
        back();
    } else if (in.isDown(B::X) && w.page == Wifi::Page::Settings) {
        saveWifiSettings();
    } else if (in.isDown(B::A)) {
        runWifiLine(w.line);
    } else if (side && !w.lines.empty()) { // a switch also flips to the sides
        const int act = w.lines[static_cast<std::size_t>(w.line)].act;
        if (act == Joins || act == IpMode || act == DnsMode || act == Proxy || act == Login)
            runWifiLine(w.line);
    }
}

void CardsHomeActivity::drawWifiPage(nxui::Renderer& ren, float a, float k, float rise) {
    Wifi& w = *m_wifi;
    auto& t = nxui::I18n::instance();
    auto& tf = m_chrome.titleFont();
    auto& lf = m_chrome.labelFont();
    auto& sf = m_chrome.smallFont();
    const nxui::Color white = CardsChrome::kWhite;
    const float al = a * k, dx = 46.f * (1.f - k);
    const float pulse = 0.8f + 0.2f * std::sin(m_time * 5.f);
    const float top = kPanel.y + rise;
    // Its name, with an arrow back for the finger.
    const nxui::Vec2 arrow{kList.x + 14.f + dx, top + 48.f};
    ren.drawCircle(arrow, 19.f, {1.f, 1.f, 1.f, 0.10f * al}, 32);
    ren.drawLine({arrow.x + 3.f, arrow.y - 7.f}, {arrow.x - 4.f, arrow.y}, white.withAlpha(0.9f * al), 2.6f);
    ren.drawLine({arrow.x - 4.f, arrow.y}, {arrow.x + 3.f, arrow.y + 7.f}, white.withAlpha(0.9f * al), 2.6f);
    const bool details = w.shown == Wifi::Page::Details;
    m_chrome.textMarquee(ren, tf, w.target.name, kList.x + 46.f + dx, top + 48.f, kListW - 50.f, white.withAlpha(al));
    const std::string kind = w.target.auth == 6 ? "WPA2" : w.target.auth == 4 ? "WPA" : w.target.locked ? t.tr("cards.wifi_locked", "With password") : t.tr("cards.wifi_open", "No password");
    const std::string line = m_time - w.noteAt < kNoteFor ? w.note
                           : details ? t.tr("cards.wifi_current", "Connected") + "  \u00B7  " + kind : t.tr("cards.wifi_settings", "Network settings");
    m_chrome.textMarquee(ren, sf, line, kList.x + dx, top + 84.f, kListW, nxui::Color(0.80f, 0.83f, 0.90f, 0.9f * al));

    const nxui::Rect area{kArea.x, kArea.y + rise, kArea.width, kArea.height};
    ren.pushClipRect({area.x - 8.f, area.y - 5.f, area.width + 16.f, area.height + 5.f});
    for (int i = 0; i < static_cast<int>(w.lines.size()); ++i) {
        const auto& l = w.lines[static_cast<std::size_t>(i)];
        const nxui::Rect r{area.x + dx, area.y + l.y - w.pageScroll, area.width, l.tall};
        if (r.bottom() < area.y - 6.f || r.y > area.bottom()) continue;
        const float cy = r.y + r.height * 0.5f;
        if (l.kind == Wifi::Line::Head) {
            m_chrome.textMid(ren, sf, l.label, r.x + 6.f, r.bottom() - 13.f, white.withAlpha(0.55f * al));
            continue;
        }
        if (l.kind == Wifi::Line::Pair) {
            const float half = (r.width - 10.f) * 0.5f;
            for (int side = 0; side < 2; ++side) {
                const nxui::Rect b{r.x + (half + 10.f) * static_cast<float>(side), r.y, half, r.height};
                ren.drawRoundedRect(b, {1.f, 1.f, 1.f, 0.06f * al}, 16.f);
                m_chrome.textMid(ren, sf, m_chrome.fit(sf, side ? l.label2 : l.label, half - 32.f), b.x + 16.f, b.y + 17.f, white.withAlpha(0.55f * al));
                m_chrome.textMarquee(ren, sf, side ? l.value2 : l.value, b.x + 16.f, b.y + 38.f, half - 32.f, white.withAlpha(al));
            }
            continue;
        }
        const bool sel = w.line == i && !w.freeScroll;
        if (l.strong) ren.drawRoundedRect(r, CardsChrome::accent(0.85f * al), 18.f);
        else ren.drawRoundedRect(r, {1.f, 1.f, 1.f, (sel ? 0.18f : 0.07f) * al}, 18.f);
        if (sel)
            ren.drawRoundedRectOutline(r.expanded(2.f), l.strong ? white.withAlpha(pulse * al) : CardsChrome::accent(pulse * al), 20.f, 2.5f);
        const nxui::Color ink = l.danger ? nxui::Color(1.f, 0.45f, 0.45f, al) : white.withAlpha(al);
        if (l.strong) {
            m_chrome.textMid(ren, lf, l.label, r.x + (r.width - lf.measure(l.label).x) * 0.5f, cy, ink);
            continue;
        }
        float end = r.right() - 20.f;
        if (l.opens) { // ›
            ren.drawLine({end - 6.f, cy - 6.f}, {end, cy}, white.withAlpha(0.5f * al), 2.2f);
            ren.drawLine({end, cy}, {end - 6.f, cy + 6.f}, white.withAlpha(0.5f * al), 2.2f);
            end -= 20.f;
        }
        const float labelW = lf.measure(l.label).x;
        if (!l.value.empty()) {
            const std::string v = m_chrome.fit(sf, l.value, std::max(80.f, end - r.x - 44.f - labelW));
            m_chrome.textMid(ren, sf, v, end - sf.measure(v).x, cy, white.withAlpha(0.68f * al));
        }
        m_chrome.textMid(ren, lf, l.label, r.x + 20.f, cy, ink);
    }
    ren.popClipRect();
    if (const float most = wifiPageMost(); most > 1.f) { // how far down
        const float tall = area.height * area.height / (area.height + most);
        const float y = area.y + (area.height - 10.f - tall) * std::clamp(w.pageScroll / most, 0.f, 1.f);
        ren.drawRoundedRect({area.right() + 10.f, y, 4.f, tall}, {1.f, 1.f, 1.f, 0.30f * al}, 2.f);
    }
}

} // namespace cards
