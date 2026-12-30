// CardsHomeActivity, Wi-Fi (OmniLaunch-Mod): the networks around, their
// password, and connecting. It opens over the HOME, without leaving the menu;
// the network in use and how a saved one is set, in CardsWifiDetails.cpp (3.1).
// What it does not cover (hidden networks, a page to sign in) stays in
// Nintendo's screen, in Ajustes › Internet. The work: core/WifiControl.

#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsWifiSheet.hpp"
#include "cards/CardsMotion.hpp"
#include "cards/CardsPages.hpp"
#include "core/ButtonGlyph.hpp"
#include "core/DebugLog.hpp"
#include "core/WifiControl.hpp"
#include "home/HomeCore.hpp"
#include "home/HomeFrontend.hpp"
#include <nxui/core/I18n.hpp>
#include <nxui/core/ThreadPool.hpp>
#include <algorithm>
#include <cmath>

namespace cards {

bool CardsHomeActivity::wifiOpen() const { return m_wifi && m_wifi->open; }

void CardsHomeActivity::openWifi(bool fromSettings) {
    if (wifiOpen())
        return;
    nxui::ThreadPool* pool = &m_core.threadPool();
    m_wifi = std::make_shared<Wifi>([pool](std::function<void()> work) {
        if (!pool->acceptingTasks())
            return false;
        try {
            (void)pool->submit(std::move(work));
            return true;
        } catch (...) {
            return false;
        }
    });
    m_wifi->open = true;
    m_wifi->back = fromSettings;
    m_wifi->control.search();
    m_wifi->snap = m_wifi->control.now();
    m_waitRelease = true;
    m_popupBackdropValid = false;
    m_audio.playSfx(Sfx::ModalShow);
}

void CardsHomeActivity::closeWifi(bool back) {
    if (!wifiOpen())
        return;
    Wifi& w = *m_wifi;
    w.control.cancel(); // a connection half done is left as it was
    w.forget();
    w.mode = Wifi::Mode::Browse;
    w.open = false;
    m_waitRelease = true;
    m_netStateNext = 0.f; // the signal at the top, soon
    if (back) {
        m_audio.playSfx(Sfx::ModalHide);
        if (w.back)
            reopenSettings();
    }
}

void CardsHomeActivity::askWifiPassword() {
    Wifi& w = *m_wifi;
    auto& t = nxui::I18n::instance();
    w.typing = true;
    w.mode = Wifi::Mode::Browse;
    requestText(w.target.name, t.tr("cards.wifi_password", "Password"), w.typed, [this](const std::string& v) {
        if (!wifiOpen())
            return;
        Wifi& x = *m_wifi;
        x.typed = v;
        if (!::wifi::validPassword(v)) {
            x.say(nxui::I18n::instance().tr("cards.wifi_short", "The password has at least 8 characters"), m_time);
            m_audio.playSfx(Sfx::ToggleOff);
            return;
        }
        startWifiConnect(v);
    }, 64);
}

void CardsHomeActivity::startWifiConnect(const std::string& password) {
    Wifi& w = *m_wifi;
    if (!w.control.connect(w.target, password)) {
        w.say(nxui::I18n::instance().tr("cards.wifi_busy", "One moment..."), m_time);
        return;
    }
    w.mode = w.askShows = Wifi::Mode::Connecting;
    w.noteAt = -100.f;
    m_audio.playSfx(Sfx::ModalShow);
}

void CardsHomeActivity::chooseWifi(int row) {
    Wifi& w = *m_wifi;
    if (row < 0 || row >= w.count())
        return;
    auto& t = nxui::I18n::instance();
    const ::wifi::Network& n = w.snap.networks[static_cast<std::size_t>(row)];
    if (n.current) {
        openWifiDetails();
        return;
    }
    if (!n.supported) {
        w.say(t.tr("cards.wifi_unsupported", "This network is not supported"), m_time);
        m_audio.playSfx(Sfx::ToggleOff);
        return;
    }
    if (w.snap.busy != ::wifi::Busy::No) { // the search is about to end
        w.say(t.tr("cards.wifi_busy", "One moment..."), m_time);
        return;
    }
    if (n.ssid != w.target.ssid)
        w.forget();
    w.target = n;
    if (n.locked && !n.saved) {
        m_audio.playSfx(Sfx::Activate);
        askWifiPassword();
    } else {
        startWifiConnect({});
    }
}

// One already saved: what can be done with it (X, or A on the one in use).
void CardsHomeActivity::showWifiOptions(int row) {
    Wifi& w = *m_wifi;
    if (row < 0 || row >= w.count())
        return;
    auto& t = nxui::I18n::instance();
    const ::wifi::Network& n = w.snap.networks[static_cast<std::size_t>(row)];
    if (!n.saved && !n.current)
        return;
    if (n.current) {
        openWifiDetails();
        return;
    }
    if (w.snap.busy != ::wifi::Busy::No) {
        w.say(t.tr("cards.wifi_busy", "One moment..."), m_time);
        return;
    }
    if (n.ssid != w.target.ssid)
        w.forget();
    w.target = n;
    w.title = n.name;
    w.why = (n.current ? t.tr("cards.wifi_current", "Connected") : t.tr("cards.wifi_saved", "Saved")) + "  \u00B7  " +
            (n.auth == 6 ? std::string("WPA2") : n.auth == 4 ? std::string("WPA") : n.locked ? t.tr("cards.wifi_locked", "With password")
                                                                                    : t.tr("cards.wifi_open", "No password"));
    w.items.clear();
    if (!n.current)
        w.items.push_back({t.tr("cards.wifi_connect", "Connect"), Wifi::ActConnect});
    if (n.saved) {
        w.items.push_back({t.tr("cards.wifi_settings", "Network settings"), Wifi::ActSettings});
        w.items.push_back({t.tr("cards.wifi_remove", "Delete network"), Wifi::ActRemove});
    }
    w.items.push_back({t.tr("button.cancel", "Cancel"), Wifi::ActClose});
    w.item = n.current ? static_cast<int>(w.items.size()) - 1 : 0;
    w.mode = w.askShows = Wifi::Mode::Failed;
    m_audio.playSfx(Sfx::ModalShow);
}

void CardsHomeActivity::runWifiButton(int button) {
    (void)button; // only one: search again, or turn Wi-Fi on
    Wifi& w = *m_wifi;
    if (w.snap.busy == ::wifi::Busy::Searching)
        return;
    if (w.control.search(!w.snap.radio))
        m_audio.playSfx(Sfx::Activate);
}

void CardsHomeActivity::runWifiAsk(int item) {
    Wifi& w = *m_wifi;
    if (item < 0 || item >= static_cast<int>(w.items.size()))
        return;
    switch (w.items[static_cast<std::size_t>(item)].act) {
    case Wifi::ActPassword:
        m_audio.playSfx(Sfx::Activate);
        askWifiPassword();
        break;
    case Wifi::ActConnect:
        w.mode = Wifi::Mode::Browse;
        startWifiConnect({});
        break;
    case Wifi::ActSettings:
    case Wifi::ActBackToSettings:
        w.mode = Wifi::Mode::Browse;
        openWifiSettings();
        break;
    case Wifi::ActKeep:
        w.mode = Wifi::Mode::Browse;
        saveWifiSettings();
        break;
    case Wifi::ActDrop:
        w.mode = Wifi::Mode::Browse;
        leaveWifiPage();
        break;
    case Wifi::ActAutomatic: { // as a network just added
        w.mode = Wifi::Mode::Browse;
        const bool joins = w.settings.joins;
        w.settings = {};
        w.settings.joins = joins;
        saveWifiSettings();
        break;
    }
    case Wifi::ActRemove:
        w.mode = Wifi::Mode::Browse;
        w.page = Wifi::Page::List;
        if (w.control.remove(w.target))
            m_audio.playSfx(Sfx::Activate);
        break;
    default:
        w.mode = Wifi::Mode::Browse;
        m_audio.playSfx(Sfx::ModalHide);
        break;
    }
}

void CardsHomeActivity::endWifiConnect() {
    Wifi& w = *m_wifi;
    auto& t = nxui::I18n::instance();
    using F = ::wifi::Failure;
    w.mode = Wifi::Mode::Browse;
    m_netStateNext = 0.f;
    const bool saving = w.saving;
    w.saving = false;
    if (w.snap.cancelled)
        return;
    if (w.snap.failure == F::None && saving) {
        w.settingsWere = w.settings;
        w.say(t.tr("cards.wifi_settings_saved", "Settings saved"), m_time);
        m_audio.playSfx(Sfx::ConfirmPositive);
        leaveWifiPage();
        w.control.inspect();
        return;
    }
    if (w.snap.failure == F::None) {
        w.forget();
        w.say(t.tr("cards.wifi_connected_to", "Connected to") + " " + w.target.name, m_time);
        w.focus = 0; // it goes first now
        m_audio.playSfx(Sfx::ConfirmPositive);
        return;
    }
    const F f = w.snap.failure;
    w.title = t.tr("cards.wifi_failed", "Could not connect");
    const bool password = !saving && w.target.locked && (f == F::Password || f == F::TimeOut || f == F::Other);
    w.why = f == F::Password && w.target.locked ? t.tr("cards.wifi_bad_password", "Check the password")
          : f == F::Portal ? t.tr("cards.wifi_portal", "This network asks you to sign in")
          : f == F::NoInternet ? t.tr("cards.wifi_no_internet", "This network has no internet access")
          : f == F::TimeOut ? t.tr("cards.wifi_timeout", "The network is not responding")
          : f == F::Save ? t.tr("cards.wifi_not_saved", "The network could not be saved")
                         : t.tr("cards.wifi_failed_why", "Try again closer to the router");
    if (!w.snap.failedCode.empty())
        w.why += "  ·  " + w.snap.failedCode;
    w.items.clear();
    if (saving && f != F::Save) { // saved, but it does not connect like that
        w.title = t.tr("cards.wifi_settings_fail", "It does not connect with these settings");
        w.items.push_back({t.tr("cards.wifi_settings_review", "Review settings"), Wifi::ActBackToSettings});
        w.items.push_back({t.tr("cards.wifi_settings_auto", "Set all to automatic"), Wifi::ActAutomatic});
    }
    if (password)
        w.items.push_back({t.tr("cards.wifi_type", "Enter the password"), Wifi::ActPassword});
    w.items.push_back({password || saving ? t.tr("button.cancel", "Cancel") : t.tr("button.ok", "OK"), Wifi::ActClose});
    w.item = 0;
    w.mode = w.askShows = Wifi::Mode::Failed;
    m_audio.playSfx(Sfx::ToggleOff);
}

void CardsHomeActivity::updateWifi(float dt) {
    if (!m_wifi)
        return;
    Wifi& w = *m_wifi;
    if (!w.open) {
        if (w.in <= 0.f)
            m_wifi.reset(); // faded out
        return;
    }
    if (w.typing && !(m_text && m_text->isActive())) {
        w.typing = false;
        m_waitRelease = true; // the press that closed the keyboard
    }
    w.snap = w.control.now();
    if (w.snap.listId != w.listId) {
        // The same network stays chosen, wherever it is now.
        const int n = w.count();
        const bool first = w.listId == 0;
        w.listId = w.snap.listId;
        w.listAt = m_time;
        if (first || w.focus >= w.focusCount) {
            const int button = first ? 0 : w.focus - w.focusCount;
            w.focus = first ? 0 : n + button;
        } else {
            const auto it = std::find_if(w.snap.networks.begin(), w.snap.networks.end(),
                                         [&w](const ::wifi::Network& x) { return x.ssid == w.focusSsid; });
            w.focus = it != w.snap.networks.end() ? static_cast<int>(it - w.snap.networks.begin())
                                                  : std::min(w.focus, std::max(0, n - 1));
        }
    }
    w.focusCount = w.count();
    if (w.snap.endedId != w.endedId) {
        w.endedId = w.snap.endedId;
        if (w.mode == Wifi::Mode::Connecting)
            endWifiConnect();
    }
    if (w.snap.removedId != w.removedId) {
        w.removedId = w.snap.removedId;
        auto& t = nxui::I18n::instance();
        const bool ok = w.snap.failure == ::wifi::Failure::None;
        w.forget();
        w.say(ok ? t.tr("cards.wifi_removed", "Network deleted") : t.tr("cards.wifi_not_removed", "The network could not be deleted"), m_time);
        m_audio.playSfx(ok ? Sfx::ConfirmPositive : Sfx::ToggleOff);
        m_netStateNext = 0.f;
    }
    w.focusSsid = w.focus < w.count() ? w.snap.networks[static_cast<std::size_t>(w.focus)].ssid : std::string();
    updateWifiPage(dt);
    if (w.page != Wifi::Page::List)
        return;
    if (w.freeScroll) {
        w.finger.glide(dt, w.scroll, w.maxScroll());
    } else {
        float to = std::clamp(w.scroll, 0.f, w.maxScroll());
        if (w.focus < w.count()) {
            const float top = static_cast<float>(w.focus) * kRowStep;
            to = std::clamp(to, std::min(top + kRowStep - kList.height, w.maxScroll()), top);
            to = std::clamp(to, 0.f, w.maxScroll());
        }
        w.scroll += (to - w.scroll) * (1.f - std::exp(-dt * 16.f));
    }
}

void CardsHomeActivity::handleWifiInput(nxui::Input& in) {
    using B = nxui::Button;
    using Mode = Wifi::Mode;
    const auto keep = m_wifi; // closing may let go of it
    Wifi& w = *keep;
    if (w.typing)
        return; // the keyboard has the controller
    if (m_waitRelease) {
        if (!home::anyInputHeld(in))
            m_waitRelease = false;
        return;
    }
    const bool up = in.isStep(B::DUp) || in.isStep(B::LStickU), down = in.isStep(B::DDown) || in.isStep(B::LStickD);
    const bool left = in.isStep(B::DLeft) || in.isStep(B::LStickL), right = in.isStep(B::DRight) || in.isStep(B::LStickR);
    const bool tap = in.touchUp();
    const float tx = in.touchX(), ty = in.touchY();

    if (w.mode == Mode::Connecting) {
        if (in.isDown(B::B) || (tap && askButton(0, 1, true).contains(tx, ty))) {
            w.control.cancel();
            w.mode = Mode::Browse;
            m_audio.playSfx(Sfx::ModalHide);
        }
        return;
    }
    if (w.mode == Mode::Failed) {
        const int n = static_cast<int>(w.items.size());
        if (tap) {
            for (int i = 0; i < n; ++i)
                if (askButton(i, n).contains(tx, ty)) {
                    runWifiAsk(i);
                    return;
                }
            return;
        }
        if (const int to = w.item + (down ? 1 : up ? -1 : 0); to != w.item && to >= 0 && to < n) {
            w.item = to;
            m_audio.playSfx(Sfx::Navigate);
        }
        if (in.isDown(B::B))
            runWifiAsk(n - 1);
        else if (in.isDown(B::A))
            runWifiAsk(w.item);
        return;
    }

    if (w.page != Wifi::Page::List) {
        handleWifiPage(in);
        return;
    }

    // A finger moves the list, or chooses if it did not move.
    if (in.touchDown()) {
        w.finger.stop();
        if (kList.contains(tx, ty)) w.finger.down(ty, m_time);
    } else if (in.isTouching() && w.finger.drag(ty, m_time, w.scroll, w.maxScroll())) {
        w.freeScroll = true;
    }
    if (tap) {
        if (w.finger.up(m_time))
            return;
        if (kList.contains(tx, ty))
            for (int i = 0; i < w.count(); ++i)
                if (w.rowRect(i).contains(tx, ty)) {
                    w.focus = i;
                    chooseWifi(i);
                    return;
                }
        if (w.button.contains(tx, ty)) {
            w.focus = w.count();
            runWifiButton(0);
            return;
        }
        if (!kPanel.contains(tx, ty))
            closeWifi(true);
        return;
    }

    (void)left;
    (void)right;
    const int n = w.count();
    int to = w.focus;
    if (w.focus < n) {
        // Up from the first network: the search button at the top. Held, it
        // stops at the first one.
        if (up && w.focus == 0 && !in.isRepeating())
            to = n;
        else
            to = std::clamp(w.focus + (down ? 1 : up ? -1 : 0), 0, n - 1);
    } else if (down && n > 0) {
        to = 0;
    }
    if (up || down || left || right || in.isDown(B::A) || in.isDown(B::X)) {
        w.freeScroll = false; // the buttons take the list back
        w.finger.stop();
    }
    if (to != w.focus) {
        w.focus = to;
        w.noteAt = -100.f;
        m_audio.playSfx(Sfx::Navigate);
    }
    if (in.isDown(B::B)) {
        closeWifi(true);
    } else if (in.isDown(B::Y)) {
        runWifiButton(0); // search again from anywhere
    } else if (in.isDown(B::X)) {
        showWifiOptions(w.focus);
    } else if (in.isDown(B::A)) {
        if (w.focus < n)
            chooseWifi(w.focus);
        else
            runWifiButton(w.focus - n);
    }
}

// The networks around, and the search button.
void CardsHomeActivity::drawWifiList(nxui::Renderer& ren, float a, float rise) {
    Wifi& w = *m_wifi;
    auto& t = nxui::I18n::instance();
    auto& tf = m_chrome.titleFont();
    auto& lf = m_chrome.labelFont();
    auto& sf = m_chrome.smallFont();
    const nxui::Color white = CardsChrome::kWhite;
    const float pulse = 0.8f + 0.2f * std::sin(m_time * 5.f);
    auto lowered = [rise](nxui::Rect r) { r.y += rise; return r; };
    auto centred = [&](nxui::Font& f, const std::string& s, float cx, float cy, const nxui::Color& c) {
        m_chrome.textMid(ren, f, s, cx - f.measure(s).x * 0.5f, cy, c);
    };
    auto waves = [&](float cx, float cy, float size, float alpha) {
        static constexpr const char* kSteps[] = {"wifi0", "wifi1", "wifi2", "wifi3"};
        m_chrome.icon(ren, kSteps[static_cast<int>(std::max(m_time, 0.f) * 2.6f) % 4], cx, cy, size, white.withAlpha(alpha));
    };
    const nxui::Rect panel = lowered(kPanel);
    const float middle = panel.x + panel.width * 0.5f;

    const bool searching = w.snap.busy == ::wifi::Busy::Searching;
    m_chrome.textMid(ren, tf, "Wi-Fi", kList.x, panel.y + 48.f, white.withAlpha(a));
    const std::string line = m_time - w.noteAt < kNoteFor ? w.note
                           : searching ? t.tr("cards.wifi_searching", "Searching for networks...")
                           : std::none_of(w.snap.networks.begin(), w.snap.networks.end(), [](const auto& net) { return net.on5; })
                               ? t.tr("cards.wifi_hint_5", "Missing a 5 GHz network? On the router, use a channel from 36 to 48")
                                       : t.tr("cards.wifi_hint", "Select a network");
    if (w.count() == 0 && w.snap.searched && !searching && m_time - w.noteAt >= kNoteFor) {
        // the middle of the screen already says it
    } else {
        m_chrome.textMarquee(ren, sf, line, kList.x, panel.y + 84.f, kList.width, nxui::Color(0.80f, 0.83f, 0.90f, 0.9f * a));
    }

    const int n = w.count();
    if (n == 0) {
        if (searching || !w.snap.searched) {
            waves(middle, panel.y + 250.f, 96.f, 0.85f * a);
        } else {
            m_chrome.icon(ren, "wifi_off", middle, panel.y + 210.f, 92.f, white.withAlpha(0.45f * a));
            centred(sf, !w.snap.radio ? t.tr("cards.wifi_off", "Wi-Fi is off")
                        : w.snap.searchFailed ? t.tr("cards.wifi_search_failed", "The search could not be done")
                                              : t.tr("cards.wifi_none", "No networks found"),
                    middle, panel.y + 290.f, white.withAlpha(0.65f * a));
        }
    } else {
        const nxui::Rect list = lowered(kList);
        const float came = std::clamp((m_time - w.listAt) / 0.25f, 0.f, 1.f);
        const float la = a * (0.4f + 0.6f * came);
        ren.pushClipRect({list.x - 6.f, list.y - 6.f, list.width + 12.f, list.height + 6.f});
        for (int i = 0; i < n; ++i) {
            const nxui::Rect r = lowered(w.rowRect(i));
            if (r.bottom() < list.y - 6.f || r.y > list.bottom())
                continue;
            const auto& net = w.snap.networks[static_cast<std::size_t>(i)];
            const bool sel = w.focus == i;
            const float ra = la * (net.supported ? 1.f : 0.45f);
            ren.drawRoundedRect(r, {1.f, 1.f, 1.f, (sel ? 0.18f : 0.07f) * la}, 18.f);
            if (sel)
                ren.drawRoundedRectOutline(r.expanded(2.f), CardsChrome::accent(pulse * la), 20.f, 2.5f);
            const float cy = r.y + r.height * 0.5f;
            static constexpr const char* kBars[] = {"wifi0", "wifi1", "wifi2", "wifi3"};
            m_chrome.icon(ren, kBars[std::clamp(net.bars, 0, 3)], r.right() - 38.f, cy - 2.f, 32.f, white.withAlpha(ra));
            if (net.locked)
                m_chrome.icon(ren, "lock", r.right() - 80.f, cy, 22.f, white.withAlpha(0.75f * ra));
            float end = r.right() - 110.f;
            const std::string tag = net.current ? t.tr("cards.wifi_current", "Connected")
                                  : !net.supported ? t.tr("cards.wifi_no", "Not supported")
                                  : net.saved ? t.tr("cards.wifi_saved", "Saved") : std::string();
            // Its band, when the search said it.
            const std::string band = net.on24 && net.on5 ? "2.4 / 5 GHz" : net.on5 ? "5 GHz" : net.on24 ? "2.4 GHz" : "";
            if (!band.empty()) {
                end -= sf.measure(band).x;
                m_chrome.textMid(ren, sf, band, end, cy, white.withAlpha(0.45f * ra));
                end -= 20.f;
            }
            if (!tag.empty()) {
                end -= sf.measure(tag).x;
                m_chrome.textMid(ren, sf, tag, end, cy,
                                 net.current ? nxui::Color(0.45f, 1.f, 0.55f, la) : white.withAlpha(0.60f * la));
                end -= 20.f;
            }
            m_chrome.textMid(ren, lf, m_chrome.fit(lf, net.name, end - r.x - 22.f), r.x + 22.f, cy, white.withAlpha(ra));
        }
        ren.popClipRect();
        if (w.maxScroll() > 0.f) { // how far down
            const float tall = list.height * list.height / (static_cast<float>(n) * kRowStep);
            const float y = list.y + (list.height - 8.f - tall) * std::clamp(w.scroll / w.maxScroll(), 0.f, 1.f);
            ren.drawRoundedRect({list.right() + 10.f, y, 4.f, tall}, {1.f, 1.f, 1.f, 0.30f * a}, 2.f);
        }
    }

    // Search again: a small pill by the title, its arrow turning while it
    // looks. With Wi-Fi off it becomes "Turn on Wi-Fi", under the message.
    {
        const bool off = !w.snap.radio && !searching;
        const std::string label = off ? t.tr("cards.wifi_turn_on", "Turn on Wi-Fi") : t.tr("button.search", "Search");
        w.button = buttonRect(sf, label, off);
        const nxui::Rect r = lowered(w.button);
        const bool sel = w.focus == n;
        const float dim = searching ? 0.55f : 1.f;
        ren.drawRoundedRect(r, {1.f, 1.f, 1.f, (sel ? 0.20f : 0.09f) * a}, r.height * 0.5f);
        if (sel)
            ren.drawRoundedRectOutline(r.expanded(3.f), CardsChrome::accent(pulse * a), r.height * 0.5f + 3.f, 2.5f);
        const float cy = r.y + r.height * 0.5f;
        if (off) {
            centred(sf, label, r.x + r.width * 0.5f, cy, white.withAlpha(a));
        } else {
            if (searching)
                waves(r.x + 30.f, cy - 1.f, 24.f, dim * a);
            else
                m_chrome.icon(ren, "restart", r.x + 30.f, cy, 22.f, white.withAlpha(a));
            m_chrome.textMid(ren, sf, label, r.x + 50.f, cy, white.withAlpha(dim * a));
        }
    }
}

void CardsHomeActivity::drawWifi(nxui::Renderer& ren) {
    if (!m_wifi)
        return;
    Wifi& w = *m_wifi;
    using Mode = Wifi::Mode;
    const float a = motion::step(w.in, w.open);
    if (a <= 0.f)
        return;
    auto& t = nxui::I18n::instance();
    auto& tf = m_chrome.titleFont();
    auto& lf = m_chrome.labelFont();
    auto& sf = m_chrome.smallFont();
    const nxui::Color white = CardsChrome::kWhite;
    const float rise = (1.f - a) * 20.f;
    const float pulse = 0.8f + 0.2f * std::sin(m_time * 5.f);
    auto lowered = [rise](nxui::Rect r) { r.y += rise; return r; };
    auto centred = [&](nxui::Font& f, const std::string& s, float cx, float cy, const nxui::Color& c) {
        m_chrome.textMid(ren, f, s, cx - f.measure(s).x * 0.5f, cy, c);
    };
    // The signal fills up and starts again while it looks or connects.
    auto waves = [&](float cx, float cy, float size, float alpha) {
        static constexpr const char* kSteps[] = {"wifi0", "wifi1", "wifi2", "wifi3"};
        m_chrome.icon(ren, kSteps[static_cast<int>(std::max(m_time, 0.f) * 2.6f) % 4], cx, cy, size, white.withAlpha(alpha));
    };
    const nxui::Rect panel = lowered(kPanel);
    drawGlassCard(ren, panel, 32.f, a);
    const float pageK = motion::step(w.pageIn, w.page != Wifi::Page::List);
    const float listA = a; // the list goes to the left as the page comes in
    const nxui::Rect inside{panel.x + 6.f, panel.y + 6.f, panel.width - 12.f, panel.height - 12.f};
    ren.pushClipRect(inside);
    const float wasOpacity = ren.opacity();
    ren.setOpacity(wasOpacity * (1.f - pageK));
    if (pageK < 1.f) drawWifiList(ren, listA, rise);
    ren.setOpacity(wasOpacity);
    if (pageK > 0.f) drawWifiPage(ren, a, pageK, rise);
    ren.popClipRect();

    // The window over them: connecting, or why it did not.
    const float q = motion::step(w.askIn, w.open && w.mode != Mode::Browse) * a;
    if (q > 0.f) {
        ren.drawRoundedRect(panel, {0.f, 0.f, 0.f, 0.50f * q}, 32.f);
        const float dy = (1.f - q) * 16.f;
        nxui::Rect box = askBox(w.askShows == Mode::Connecting ? 0 : static_cast<int>(w.items.size()));
        box.y += dy;
        const float cx = box.x + box.width * 0.5f;
        ren.drawRoundedRect(box, {0.11f, 0.12f, 0.17f, 0.97f * q}, 28.f);
        ren.drawRoundedRectOutline(box, {1.f, 1.f, 1.f, 0.16f * q}, 28.f, 1.5f);
        auto button = [&](nxui::Rect r, const std::string& label, bool sel, bool danger = false) {
            r.y += dy;
            ren.drawRoundedRect(r, {1.f, 1.f, 1.f, (sel ? 0.18f : 0.06f) * q}, 16.f);
            if (sel)
                ren.drawRoundedRectOutline(r.expanded(2.f), CardsChrome::accent(q), 18.f, 2.f);
            centred(sf, m_chrome.fit(sf, label, r.width - 36.f), cx, r.y + r.height * 0.5f, danger ? nxui::Color(1.f, 0.42f, 0.42f, q) : white.withAlpha(q));
        };
        if (w.askShows == Mode::Connecting) {
            waves(cx, box.y + 78.f, 76.f, q);
            centred(lf, t.tr("cards.wifi_connecting", "Connecting..."), cx, box.y + 146.f, white.withAlpha(q));
            centred(sf, m_chrome.fit(sf, w.target.name, box.width - 48.f), cx, box.y + 180.f, white.withAlpha(0.70f * q));
            button(askButton(0, 1, true), t.tr("button.cancel", "Cancel"), true);
        } else {
            centred(lf, m_chrome.fit(lf, w.title, box.width - 48.f), cx, box.y + 38.f, white.withAlpha(q));
            centred(sf, m_chrome.fit(sf, w.why, box.width - 40.f), cx, box.y + 74.f, white.withAlpha(0.75f * q));
            const int c = static_cast<int>(w.items.size());
            for (int i = 0; i < c; ++i)
                button(askButton(i, c), w.items[static_cast<std::size_t>(i)].label, w.item == i,
                       w.items[static_cast<std::size_t>(i)].act == Wifi::ActRemove);
        }
    }

    std::vector<ui::glyph::ActionHint> hints = {{ui::glyph::button(nxui::Button::A), t.tr("hint.select", "Select")}};
    const int n = w.count();
    if (w.mode == Mode::Browse && w.page == Wifi::Page::Settings) {
        hints.push_back({ui::glyph::button(nxui::Button::X), t.tr("button.save", "Save")});
    } else if (w.mode == Mode::Browse && w.page == Wifi::Page::List) {
        if (w.focus < n && w.snap.networks[static_cast<std::size_t>(w.focus)].saved)
            hints.push_back({ui::glyph::button(nxui::Button::X), t.tr("cards.wifi_options", "Options")});
        hints.push_back({ui::glyph::button(nxui::Button::Y), t.tr("hint.search", "Search")});
    }
    hints.push_back({ui::glyph::button(nxui::Button::B), t.tr("hint.back", "Back")});
    ui::glyph::drawHintBar(ren, m_fontIcons, sf, hints, 1240.f, 696.f, a);
}

} // namespace cards
