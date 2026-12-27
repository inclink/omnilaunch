// CardsHomeActivity, Settings: tabs and the HOME screen.

#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsLayout.hpp"
#include "cards/CardsHomeShared.hpp"
#include "cards/CardsPages.hpp"
#include "home/HomeCore.hpp"
#include <algorithm>
#include <unordered_set>
#include <optional>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <chrono>
#include <ctime>
#include <sys/statvfs.h>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <switch.h>

namespace cards {

void CardsHomeActivity::addTabsSettings(SettingsMap& all) {
    auto& i18n = nxui::I18n::instance();
    auto reopen = [this]() { reopenSettings(); };
    using Row = CardsSheet::Row;
    // Tabs (OmniLaunch-Mod): their order and which ones show. Games is
  // always first; the rest move with Left / Right.
    CardsSheet::Section s{i18n.tr("cards.set_tabs", "Tabs"), {}, "grid", nxui::Color(0.5f, 0.5f, 0.5f)};
    {
        Row games;
        games.label = "1   " + retro::pageName(AppConfig::CardsPrefs::kGames);
        games.detail = i18n.tr("cards.set_tabs_games", "Always first");
        games.enabled = false;
        s.rows.push_back(std::move(games));
    }
    int pos = 1;
    for (int page : m_core.config().cards.pageOrder) {
        if (page == AppConfig::CardsPrefs::kGames)
            continue;
        ++pos;
        Row r;
        r.label = std::to_string(pos) + "   " + retro::pageName(page);
        if (retro::isRetroPage(page) && !retro::available(page))
            r.label += "  " + i18n.tr("cards.page_empty", "(no games yet)");
        r.toggle = [this, page]() { return !m_core.config().cards.pageHidden(page); };
        r.onA = [this, page, reopen]() {
            if (!pages::togglePage(m_core.config().cards, page)) {
                showToast(nxui::I18n::instance().tr("cards.page_last", "One page always shows"));
                return;
            }
            saveConfig("cards pages");
            if (m_core.config().cards.pageHidden(m_page))
                goToPage(pages::first(m_core.config().cards), 0);
            reopen();
        };
        // Y picks it up, Up / Down carry it (OmniLaunch-Mod).
        r.onMove = [this, page](int d) {
            if (!pages::movePage(m_core.config().cards, page, d))
                return false;
            saveConfig("cards page order");
            const int sec = m_sheet.section(), row = m_sheet.row() + (d > 0 ? 1 : -1);
            m_sheet.open(m_sheet.title(), settingsSections(), sec, row);
            return true;
        };
        r.detail = i18n.tr("cards.set_tabs_how", "A: show or hide  \u00B7  Y: pick up, then \u2191 \u2193 to move");
        s.rows.push_back(std::move(r));
    }
    all["tabs"] = std::move(s);
}

void CardsHomeActivity::addHomeSettings(SettingsMap& all) {
    auto& i18n = nxui::I18n::instance();
    auto reopen = [this]() { reopenSettings(); };
    using Row = CardsSheet::Row;
    // Home: sort, ask user, HOME behaviour.
    CardsSheet::Section s{i18n.tr("cards.set_home", "Home"), {}, "home", nxui::Color(0.5f, 0.5f, 0.5f)};
    {
        Row view; // 2.7
        view.label = i18n.tr("cards.row_view", "Game view");
        view.detail = i18n.tr("cards.row_view_desc", "How games are shown on the HOME screen");
        view.value = [this]() {
            auto& t = nxui::I18n::instance();
            const int v = m_core.config().cards.rowView;
            return v == 1 ? t.tr("cards.row_view_covers", "Covers") : v == 2 ? t.tr("cards.row_view_list", "Vertical list") : t.tr("cards.row_view_icons", "Icons");
        };
        view.onChange = [this](int d) {
            int& v = m_core.config().cards.rowView;
            v = (v + (d < 0 ? 2 : 1)) % 3;
            layout::g_view = static_cast<layout::View>(v);
            saveConfig("cards row view");
        };
        s.rows.push_back(std::move(view));
    }
    {
        Row ds; // 3.5: what opens the Nintendo DS games
        ds.label = i18n.tr("cards.ds_with", "Open Nintendo DS games with");
        ds.detail = i18n.tr("cards.ds_with_desc", "Prisma DS is much faster and turns with the console. RetroArch, if a game does not work well");
        ds.value = [this]() { return std::string(m_core.config().cards.dsRetroArch ? "RetroArch" : "Prisma DS"); };
        ds.onChange = [this](int) {
            bool& v = m_core.config().cards.dsRetroArch;
            v = !v;
            retro::g_dsRetroArch = v;
            saveConfig("cards DS emulator");
        };
        s.rows.push_back(std::move(ds));
    }
    {
        // The top bar's user icon (OmniLaunch-Mod): decorative, chosen here.
        Row user;
        user.label = i18n.tr("cards.set_user_icon", "User icon");
        user.value = [this]() {
            auto& t = nxui::I18n::instance();
            const int v = m_core.config().cards.topUser;
            if (v == 100) return t.tr("cards.user_icon_sd", "My picture (micro SD)");
            if (v < 0) return t.tr("cards.user_icon_last", "Last player");
#ifdef SWITCHU_MENU
            AccountUid uids[8]{};
            s32 n = 0;
            if (R_SUCCEEDED(accountListAllUsers(uids, 8, &n)) && v < n) {
                AccountProfile prof{};
                if (R_SUCCEEDED(accountGetProfile(&prof, uids[v]))) {
                    AccountProfileBase base{};
                    std::string name;
                    if (R_SUCCEEDED(accountProfileGet(&prof, nullptr, &base))) name = base.nickname;
                    accountProfileClose(&prof);
                    if (!name.empty()) return name;
                }
            }
#endif
            return t.tr("cards.user_icon_last", "Last player");
        };
        user.detail = i18n.tr("cards.set_user_icon_desc", "Your picture: config/OmniLaunch/user_icon.png");
        user.onChange = [this](int d) {
            int count = 0;
#ifdef SWITCHU_MENU
            AccountUid uids[8]{};
            s32 n = 0;
            if (R_SUCCEEDED(accountListAllUsers(uids, 8, &n))) count = n;
#endif
            std::vector<int> steps = {-1};
            for (int i = 0; i < count; ++i) steps.push_back(i);
            steps.push_back(100);
            int& v = m_core.config().cards.topUser;
            int at = 0;
            for (std::size_t i = 0; i < steps.size(); ++i) if (steps[i] == v) at = static_cast<int>(i);
            at = (at + (d < 0 ? static_cast<int>(steps.size()) - 1 : 1)) % static_cast<int>(steps.size());
            v = steps[static_cast<std::size_t>(at)];
            saveConfig("cards top user");
            m_avatar.reset();
            loadAvatar();
        };
        s.rows.push_back(std::move(user));
    }
    {
        // Music screen (OmniLaunch-Mod): with music and no input for a
        // while, the menu steps aside for the wave.
        Row idle;
        idle.label = i18n.tr("cards.set_music_screen", "Music screen");
        idle.value = [this]() {
            auto& t = nxui::I18n::instance();
            const int v = m_core.config().cards.musicScreen;
            return v == 0 ? t.tr("cards.off", "Off")
                 : v == 1 ? t.tr("cards.music_screen_art", "Wave with covers")
                          : t.tr("cards.music_screen_black", "Wave on black");
        };
        idle.detail = i18n.tr("cards.set_music_screen_desc", "Appears after 30 seconds of inactivity");
        idle.onChange = [this](int d) {
            int& v = m_core.config().cards.musicScreen;
            v = (v + (d < 0 ? 2 : 1)) % 3;
            saveConfig("cards music screen");
        };
        s.rows.push_back(std::move(idle));
    }
    {
        Row fps;
        fps.label = i18n.tr("cards.set_music_screen_30fps", "30 FPS on music screen");
        fps.value = [this]() { return onOff(m_core.config().cards.musicScreen30Fps); };
        fps.toggle = [this]() { return m_core.config().cards.musicScreen30Fps; };
        fps.detail = i18n.tr("cards.set_music_screen_30fps_desc", "Saves battery");
        fps.onChange = [this](int) {
            auto& c = m_core.config();
            c.cards.musicScreen30Fps = !c.cards.musicScreen30Fps;
            saveConfig("cards music screen 30 fps");
        };
        s.rows.push_back(std::move(fps));
    }
    Row sort;
    sort.label = i18n.tr("cards.sort_library", "Game library order");
    sort.value = [this]() {
        auto& t = nxui::I18n::instance();
        switch (m_core.config().cardsSort) {
        case 1: return t.tr("cards.sort_title", "Title");
        case 2: return t.tr("cards.sort_played", "Most played");
        case 3: return t.tr("cards.sort_mine", "My order");
        default: return t.tr("cards.sort_recent", "Last played");
        }
    };
    sort.onChange = [this](int d) {
        const int n = AppConfig::kCardsSortCount;
        const int next = (m_core.config().cardsSort + d + n) % n;
        if (m_page == AppConfig::CardsPrefs::kGames) {
            applySort(next);
        } else {
            m_core.config().cardsSort = next;
            saveConfig("cards sort");
        }
    };
    s.rows.push_back(std::move(sort));
    Row ask;
    ask.label = i18n.tr("cards.ask_user", "Ask who's playing");
    ask.value = [this]() { return onOff(m_core.config().cardsAskUser); };
    ask.toggle = [this]() { return m_core.config().cardsAskUser; };
    ask.onChange = [this](int) {
        m_core.config().cardsAskUser = !m_core.config().cardsAskUser;
        saveConfig("cards ask user");
    };
    s.rows.push_back(std::move(ask));
    Row hbClose;
    hbClose.label = i18n.tr("cards.set_hb_close", "Close homebrew when going back to HOME");
    hbClose.detail = i18n.tr("cards.set_hb_close_desc",
                             "Keeps the menu from slowing down");
    hbClose.value = [this]() { return onOff(m_core.config().closeHomebrewOnHome); };
    hbClose.toggle = [this]() { return m_core.config().closeHomebrewOnHome; };
    hbClose.onChange = [this](int) {
        m_core.config().closeHomebrewOnHome = !m_core.config().closeHomebrewOnHome;
        saveConfig("cards hb close");
    };
    s.rows.push_back(std::move(hbClose));
    Row cartTarget;
    cartTarget.label = i18n.tr("cards.set_install_target", "Install game cards on");
    cartTarget.detail = i18n.tr("cards.set_install_target_desc", "Default destination");
    cartTarget.value = [this]() {
        auto& t = nxui::I18n::instance();
        const int v = m_core.config().cartInstallTarget;
        return v == 5 ? t.tr("cards.install_sd", "micro SD card")
             : v == 4 ? t.tr("cards.install_nand", "System memory")
                      : t.tr("cards.install_ask", "No preference");
    };
    cartTarget.valueIcon = [this]() {
        return std::string(m_core.config().cartInstallTarget == 5 ? "microsd_small" : "");
    };
    cartTarget.onChange = [this](int d) {
        static const int kSteps[] = {0, 5, 4};
        int& v = m_core.config().cartInstallTarget;
        int i = v == 5 ? 1 : v == 4 ? 2 : 0;
        i = (i + (d < 0 ? 2 : 1)) % 3;
        v = kSteps[i];
        saveConfig("cards install target");
    };
    s.rows.push_back(std::move(cartTarget));
    Row scan;
    scan.label = i18n.tr("cards.set_scan", "Look for new software");
    scan.detail = i18n.tr("cards.set_scan_desc", "Installed games and homebrew");
    scan.onA = [this]() {
        refreshCatalogue();
        showToast(nxui::I18n::instance().tr("cards.set_scan_done", "Looking for new software..."));
    };
    s.rows.push_back(std::move(scan));
    Row reset;
    reset.label = i18n.tr("cards.set_reset_order", "Reset my order");
    reset.enabled = !m_core.config().cards.gamesOrder.empty();
    reset.onA = [this, reopen]() {
        auto& c = m_core.config();
        c.cards.gamesOrder.clear();
        if (c.cardsSort == 3) c.cardsSort = 0;
        saveConfig("cards reset order");
        if (m_page == AppConfig::CardsPrefs::kGames) applySort(c.cardsSort);
        showToast(nxui::I18n::instance().tr("cards.set_reset_order_done", "Order reset"));
        reopen();
    };
    s.rows.push_back(std::move(reset));
    all["home"] = std::move(s);
}

} // namespace cards
