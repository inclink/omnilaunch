// CardsHomeActivity, tabs: the "..." menu, changing tab and its snapshots, which tab a
// game lives in, sorting and moving cards.

#include "cards/CardsHomeActivity.hpp"
#include "cards/RetroSystems.hpp"
#include "cards/CardsPages.hpp"
#include "core/ButtonGlyph.hpp"
#include "core/DebugLog.hpp"
#include "core/FrameProbe.hpp"
#include "home/HomeCore.hpp"
#include "widgets/OverlayDialog.hpp"
#include "cards/CardsMotion.hpp"
#include "cards/CardsDotsNavigation.hpp"
#include <sys/stat.h>
#include <cctype>
#include <cstring>
#include <nxui/Application.hpp>
#include <algorithm>
#include <cmath>
#include <switch.h>
#include <sys/statvfs.h>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <unordered_set>
#include <optional>
#include <atomic>
#include <chrono>
#include <iterator>

namespace cards {

namespace {
constexpr float kMoveRepeatDelay = 0.35f;
constexpr float kMoveRepeatRate = 0.14f; // C-IN-2: slower while carrying a card
} // namespace

void CardsHomeActivity::requestPageSnapshot(int page) {
    m_snapPage = page;
    m_snapItems.clear();
    m_snapKept.clear();
    // The file is read starting with the cards the page opens on: the
    // suspended game if any, else the last-opened title (only known before
    // the catalogue is in through the configuration, not its page).
    std::uint64_t focus = 0;
#ifdef SWITCHU_MENU
    focus = runningCardId();
#endif
    if (focus == 0) {
        std::uint64_t best = 0;
        for (const auto& e : m_core.config().lastOpened)
            if (e.second > best) {
                best = e.second;
                focus = e.first;
            }
    }
    m_snapCache.load(m_core.threadPool(), page, focus);
}

// Card of the current page with the latest last-opened mark, or -1: where a
// frontend switch or a cold start lands (onUpdate, first catalogue).
int CardsHomeActivity::landingIndex() const {
    int index = -1;
    std::uint64_t best = 0;
    for (int i = 0; i < m_catalog.count(); ++i) {
        const std::uint64_t at = m_core.config().lastOpenedAt(m_catalog.at(i).app.titleId);
        if (at > best) {
            best = at;
            index = i;
        }
    }
    return index;
}

// Saved images of the page go on their cards as soon as both the read and the
// catalogue are in, and the page is offered back for saving. On a small page
// (every cover stays resident) the whole page is saved, in card order: the
// page can open on any card -- the landing card moves whenever a title is
// started from Classic, or a game is suspended -- and a file holding only the
// window last looked at opened those cards as square icons for half a
// second. A larger page saves the shown window and the landing window.
void CardsHomeActivity::pumpPageSnapshot(int first, int last, int landFirst, int landLast) {
    const int page = m_catalog.page();
    if (page != m_snapPage)
        requestPageSnapshot(page); // every way of changing page lands here
    // The read hands over its items as they come off the card, so the first
    // ones are on screen while a large page file is still being read.
    const std::size_t before = m_snapItems.size();
    if (m_snapCache.take(page, m_snapItems)) {
        // Files saved by older builds also hold covers; the row draws none.
        m_snapItems.erase(std::remove_if(m_snapItems.begin() + static_cast<std::ptrdiff_t>(before), m_snapItems.end(),
                                         [](const SnapItem& it) { return it.kind != 0; }),
                          m_snapItems.end());
        // Also kept for the next save of the page: a card not decoded again
        // this session is written back with its saved images, not dropped.
        m_snapKept.insert(m_snapKept.end(), m_snapItems.begin() + static_cast<std::ptrdiff_t>(before),
                          m_snapItems.end());
    }
    // Kept until the catalogue is in: its first load drops every icon texture
    // (CardsCatalog::poll -> releaseAll), and the saved icons go back on then.
    if (!m_snapItems.empty()) {
        int uploads = 0;
        for (const auto& item : m_snapItems) {
            if (uploads >= 8)
                break; // the rest next frame
            if (m_catalog.adoptSnapshotIcon(app().gpu(), app().renderer(), item) > 0)
                ++uploads;
        }
        if (uploads < 8 && !m_catalog.loading())
            m_snapItems.clear(); // every image placed or not on this page
    }

    // Offer the shown window: complete only when every image in it is a fresh
    // decode (a snapshot image is never saved back as if it were).
    if (m_catalog.loading() || m_catalog.count() == 0)
        return;
    // Not while leaving: onDestroy waits for the write, and one started in the
    // switch fade held the switch to Classic for ~1.1 s (a 23-image page).
    // The page is saved again the next time it settles.
    // activityChangePending: the switch was requested earlier this same frame
    // (updateFrontendSwitch runs first and has already cleared the fade).
    if (m_switchQueued || m_switchFade >= 0.f || m_leaving || app().activityChangePending())
        return;
    std::vector<SnapItem> items;
    // Images of the window not freshly decoded yet. They used to make the
    // whole offer incomplete, and one image that never became fresh kept the
    // page file from ever being written again: after the last-opened title
    // changed, the old file opened every switch on square icons. What is
    // fresh is offered anyway; a partial window is written only after it has
    // stayed the same for longer (CardsSnapshotCache::offer).
    int pending = 0;
    std::uint64_t firstPending = 0;
    int firstPendingKind = 0;
    const auto notePending = [&](std::uint64_t id, int kind) {
        if (pending++ == 0) {
            firstPending = id;
            firstPendingKind = kind;
        }
    };
    const auto kept = [this](std::uint64_t id, std::uint8_t kind) -> const SnapItem* {
        for (const auto& it : m_snapKept)
            if (it.titleId == id && it.kind == kind)
                return &it;
        return nullptr;
    };
    std::vector<int> order;
    const auto addRange = [&](int a, int b) {
        for (int i = std::max(0, a); i <= std::min(m_catalog.count() - 1, b); ++i)
            if (std::find(order.begin(), order.end(), i) == order.end())
                order.push_back(i);
    };
    if (m_catalog.count() <= kKeepAllCoversUpTo) {
        // Whole page in card order: moving the focus or the landing card
        // does not change the file, so it is not written again for that.
        // The read starts with the cards the page opens on (load()).
        addRange(0, m_catalog.count() - 1);
    } else {
        // Landing cards first: their covers are uploaded first on the next
        // read, and the size limits drop images from the end of the list.
        if (landFirst >= 0)
            addRange(landFirst, landLast);
        addRange(first, last);
    }
    const auto inWindow = [&](int i) {
        return (i >= first && i <= last) || (landFirst >= 0 && i >= landFirst && i <= landLast);
    };
    for (int i : order) {
        const auto& card = m_catalog.at(i);
        // Outside the windows nothing is decoded: the card keeps the images
        // of the file it was read from, and counts as pending only without.
        const bool window = inWindow(i);
        if (card.icon && card.iconFresh && card.iconSnap)
            items.push_back(*card.iconSnap);
        else if (const SnapItem* k = card.iconFailed ? nullptr : kept(card.app.titleId, 0))
            items.push_back(*k);
        else if (!card.iconFailed && window)
            notePending(card.app.titleId, 0);
    }
    m_snapCache.offer(m_core.threadPool(), page, std::move(items), pending, firstPending, firstPendingKind);
}

void CardsHomeActivity::ensureVisibleIcons() {
    if (m_sheet.moving() && m_sheet.inSettings())
        return; // Settings coming or going has the frame to itself (2.9)
    int first = static_cast<int>(std::floor(m_scroll)) - 1;
    int last = static_cast<int>(std::ceil(m_scroll)) + layout::kVisibleAhead;
    if (m_libraryOpen) {
        // Library grid: the rows on screen plus one row each side.
        // Two columns each side (OmniLaunch-Mod): ready before they scroll in.
        first = (static_cast<int>(std::floor(m_libraryScroll)) - 2) * layout::kLibRows;
        last = (static_cast<int>(std::floor(m_libraryScroll)) + layout::kLibColsVisible + 2) * layout::kLibRows - 1;
        first = std::max(0, first);
    }
    // The landing window is decoded and saved too, on pages whose images all
    // stay resident anyway (no extra eviction pressure).
    int landFirst = -1, landLast = -1;
    if (m_catalog.count() <= kKeepAllCoversUpTo && !m_catalog.loading()) {
        const int land = landingIndex();
        if (land >= 0) {
            landFirst = std::max(0, land - 1);
            landLast = land + layout::kVisibleAhead;
        }
    }
    if (!m_core.config().safeMode())
        pumpPageSnapshot(first, last, landFirst, landLast); // saved images show first
    switchu::menu::frame_probe::mark("cards-snapshot");
    // The music screen (OmniLaunch-Mod): exactly the games it shows, chosen
    // once; nothing else is loaded or looked for while it is up.
    std::vector<int> idleSet;
    if (m_musicIdle && !m_libraryOpen)
        for (const auto& [id, kind] : m_idleTex) {
            (void)kind;
            const int at = m_catalog.indexOf(id);
            if (at >= 0) idleSet.push_back(at);
        }
#ifdef SWITCHU_MENU
    if (m_send.open && m_send.ids.size() > 1) // the deck of its window goes through all of them
        for (const std::uint64_t id : m_send.ids)
            if (const int at = m_catalog.indexOf(id); at >= 0 && idleSet.size() < 24) idleSet.push_back(at);
#endif
    if (!idleSet.empty()) {
        // The row under it keeps its icons too: nothing to reload on waking.
        for (int i = std::max(0, first); i <= last && i < m_catalog.count(); ++i)
            if (std::find(idleSet.begin(), idleSet.end(), i) == idleSet.end()) idleSet.push_back(i);
        m_catalog.pumpIcons(app().gpu(), app().renderer(), m_core.threadPool(), 0, 0, 0, 2, &idleSet);
        switchu::menu::frame_probe::mark("cards-icon-upload");
        return;
    }
    // While they change places the ones that leave the screen keep their icons.
    const bool sorting = m_libraryOpen && m_calm - m_sortAt < kSortTime;
    m_catalog.pumpIcons(app().gpu(), app().renderer(), m_core.threadPool(), first, last, sorting ? 1 << 20 : 4, m_libraryOpen ? 3 : 2);
    if (m_core.config().safeMode()) {
        switchu::menu::frame_probe::mark("cards-icon-upload");
        return; // essential visible icons above; no optional artwork or snapshots
    }
    if (landFirst >= 0) // queues decodes only; the visible window keeps upload priority
        m_catalog.pumpIcons(app().gpu(), app().renderer(), m_core.threadPool(), landFirst, landLast, 4, 0);
    switchu::menu::frame_probe::mark("cards-icon-upload");
    // The focused title's background is asked for once the focus rests a
    // moment (fast scrolling passes titles without decoding their art).
    const bool focusRests = m_lock.isLocked() || m_time - m_bgChangedAt >= 0.14f || m_bgChangedAt <= 0.f;
    // Covers: the tiles show the square icon, so only a few are needed -- the
    // focused title and its neighbours (launch animation, + menu) and the one
    // of the install dialog. Every card of the window used to decode and
    // upload one that was never drawn (for a ROM, the same file as its icon,
    // twice): changing to a tab with many games dropped frames.
    constexpr int kCoverReach = 2;
    std::vector<std::uint64_t> wanted, keep;
    const auto want = [&](int i) {
        if (i < 0 || i >= m_catalog.count() || m_catalog.at(i).system) return;
        const std::uint64_t id = m_catalog.at(i).app.titleId;
        if (std::find(wanted.begin(), wanted.end(), id) == wanted.end()) wanted.push_back(id);
    };
    if (focusRests) {
        want(m_selected);
        for (int d = 1; d <= kCoverReach; ++d) {
            want(m_selected + d);
            want(m_selected - d);
        }
    }
    if (layout::g_view == layout::View::Covers && !m_libraryOpen && m_time - m_pageChangedAt > 0.25f)
        for (int i = std::max(0, first); i <= last; ++i) // this view does draw them
            want(i);
    if (m_installDlgId != 0)
        want(m_catalog.indexOf(m_installDlgId));
    // A small catalogue keeps every cover it has decoded (about 1 MB each).
    // Dropping those beyond three cards meant that scrolling to the end and
    // back showed each card with its icon until its cover was decoded again.
    const bool keepAll = m_catalog.count() <= kKeepAllCoversUpTo;
    const int keepLo = keepAll ? 0 : std::max(0, first - 3);
    const int keepHi = keepAll ? m_catalog.count() - 1 : std::min(m_catalog.count() - 1, last + 3);
    for (int i = keepLo; i <= keepHi; ++i)
        if (!m_catalog.at(i).system)
            keep.push_back(m_catalog.at(i).app.titleId);
    std::uint64_t bg = pages::isSystemId(m_bgId) && !tileHasArt(m_bgId) ? 0 : m_bgId;
    // On the lock screen the game that is open wins over the last one
    // browsed to (OmniLaunch-Mod).
    if (m_lock.isLocked())
        if (const std::uint64_t running = lockArtId())
            bg = running;
    m_art.pump(app().gpu(), app().renderer(), m_core.threadPool(), wanted, keep, bg, m_time, 1, focusRests);
}

// ── "..." menu (E3, C-UI-2) ─────────────────────────────────────────────────
void CardsHomeActivity::openDotsMenu() {
    // CardsNX build 185 layout: a popover under the "..." button with a
    // "Pages" chip row and coloured shortcut tiles, four per row.
    auto& i18n = nxui::I18n::instance();
    m_dotsTiles.clear();
    auto tile = [this](std::string label, const char* icon, nxui::Color color, std::function<void()> run) {
        m_dotsTiles.push_back({std::move(label), icon, color, std::move(run)});
    };
    tile(i18n.tr("cards.menu_news", "News"), "news", nxui::Color(0.95f, 0.25f, 0.25f, 1.f), [this]() { openNewsSheet(); });
    tile(i18n.tr("cards.menu_users", "Users"), "friends", nxui::Color(1.f, 0.6f, 0.2f, 1.f), [this]() { openUsersSheet(); });
    tile(i18n.tr("cards.menu_music", "Music"), "music", nxui::Color(0.95f, 0.35f, 0.6f, 1.f), [this]() { openMusicSheet(); });
    tile(homebrewUpdateCount() > 0
             ? i18n.tr("cards.menu_updates", "Updates") + " (" + std::to_string(homebrewUpdateCount()) + ")"
             : i18n.tr("cards.menu_updates", "Updates"),
         "arrows", nxui::Color(0.25f, 0.8f, 0.5f, 1.f), [this]() { openUpdates(true); });
    tile(i18n.tr("sidebar.settings", "Settings"), "gear", nxui::Color(0.55f, 0.6f, 0.68f, 1.f), [this]() { openSettingsSheet(); });
    tile(i18n.tr("power.title", "Power"), "power", nxui::Color(1.f, 0.36f, 0.36f, 1.f), [this]() {
        openPowerMenu();
    });
    tile(i18n.tr("cards.menu_achievements", "Achievements"), "tag", nxui::Color(0.85f, 0.65f, 0.15f, 1.f), [this]() {
        const bool game = m_selected >= 0 && m_selected < m_catalog.count() && !m_catalog.at(m_selected).system;
        openAchievementsSheet(game ? m_catalog.at(m_selected).app.titleId : 0);
    });
    tile(i18n.tr("cards.menu_notifications", "Notifications"), "bell", nxui::Color(0.45f, 0.55f, 0.95f, 1.f),
         [this]() { openNotificationsSheet(); });
#ifdef SWITCHU_MENU
    if (m_core.launcher().suspendedTitleId() != 0) {
        tile(i18n.tr("cards.close_software", "Close software"), "trash", nxui::Color(0.85f, 0.2f, 0.2f, 1.f), [this]() {
            // The suspended title may live on another page: go there first.
            const std::uint64_t id = runningCardId();
            // Its own tab, also one it was moved to (4.2: it went to Games).
            const int home = retro::isRomId(id) ? retro::pageOfRomPath(retro::romPathOf(id))
                                                : homePage(id, {}, {}, pages::isHomebrewId(id) ? m_core.launcher().runningHomebrew() : std::string());
            if (m_catalog.indexOf(id) < 0)
                goToPage(home >= 0 ? home : AppConfig::CardsPrefs::kGames, 0);
            const int idx = m_catalog.indexOf(id);
            if (idx >= 0) {
                m_selected = idx;
                m_scroll = static_cast<float>(idx);
                m_closeConfirmQueued = true;
            }
        });
    }
#endif
    m_audio.playSfx(Sfx::ModalShow);
    m_dotsOpen = true;
    m_dotsIn = 0.f;
    m_dotsRow = 1;
    m_dotsCol = 0;
}

namespace {
constexpr int kDotsCols = 4;
// Dropdown under the "..." top button (PS5 layout: the button sits right of centre).
constexpr float kDotsW = 468.f, kDotsX = layout::kMenuX - 37.f, kDotsY = 74.f;
constexpr float kDotsTile = 102.f, kDotsGap = 9.f;

nxui::Rect dotsPanelRect(std::size_t tiles) {
    const int rows = static_cast<int>((tiles + kDotsCols - 1) / kDotsCols);
    const float h = 112.f + rows * (kDotsTile + kDotsGap) + 50.f;
    return {kDotsX, kDotsY, kDotsW, h};
}
} // namespace

bool CardsHomeActivity::handleDotsInput(nxui::Input& in) {
    if (!m_dotsOpen)
        return false;
    using B = nxui::Button;
    const auto shown = pages::shown(m_core.config().cards);
    const int tiles = static_cast<int>(m_dotsTiles.size());
    const nxui::Rect p = dotsPanelRect(m_dotsTiles.size());
    if (in.touchDown() || in.touchUp()) {
        const float x = in.touchX(), y = in.touchY();
        if (!p.contains(x, y)) {
            m_dotsOpen = false;
            m_waitRelease = true;
            m_audio.playSfx(Sfx::ModalHide);
            return true;
        }
        if (in.touchUp()) {
            const float chipW = (p.width - 24.f - 9.f * 3.f) / 4.f;
            for (std::size_t c = 0; c < shown.size() && c < 4; ++c) {
                const nxui::Rect chip{p.x + 17.f + static_cast<float>(c) * (chipW + 9.f), p.y + 47.f, chipW, 52.f};
                if (chip.contains(x, y)) {
                    m_dotsOpen = false;
                    m_waitRelease = true;
                    goToPage(shown[c], 0);
                    m_audio.playSfx(Sfx::Activate);
                    return true;
                }
            }
            for (std::size_t i = 0; i < m_dotsTiles.size(); ++i) {
                const int row = static_cast<int>(i) / kDotsCols, col = static_cast<int>(i) % kDotsCols;
                const nxui::Rect t{p.x + 17.f + col * (kDotsTile + kDotsGap), p.y + 113.f + row * (kDotsTile + kDotsGap),
                                   kDotsTile, kDotsTile};
                if (t.contains(x, y)) {
                    m_dotsOpen = false;
                    m_waitRelease = true;
                    m_audio.playSfx(Sfx::Activate);
                    if (m_dotsTiles[i].run) m_dotsTiles[i].run();
                    return true;
                }
            }
        }
        return true;
    }
    if (in.isDown(B::B) || in.isDown(B::Plus)) {
        m_dotsOpen = false;
        m_waitRelease = true;
        m_audio.playSfx(Sfx::ModalHide);
        return true;
    }
    if (navigateDots(in, static_cast<int>(shown.size()), tiles, m_dotsRow, m_dotsCol)) {
        m_audio.playSfx(Sfx::Navigate);
        return true;
    }
    if (!in.isDown(B::A))
        return true;
    m_dotsOpen = false;
    m_waitRelease = true;
    m_audio.playSfx(Sfx::Activate);
    if (m_dotsRow == 0) {
        if (m_dotsCol >= 0 && m_dotsCol < static_cast<int>(shown.size()))
            goToPage(shown[static_cast<std::size_t>(m_dotsCol)], 0);
        return true;
    }
    const int i = (m_dotsRow - 1) * kDotsCols + m_dotsCol;
    if (i >= 0 && i < tiles && m_dotsTiles[static_cast<std::size_t>(i)].run) {
        auto run = m_dotsTiles[static_cast<std::size_t>(i)].run;
        run();
    }
    return true;
}

void CardsHomeActivity::drawDots(nxui::Renderer& ren) {
    const float a = motion::step(m_dotsIn, m_dotsOpen);
    if (a <= 0.f)
        return;
    auto& i18n = nxui::I18n::instance();
    const nxui::Color white = CardsChrome::kWhite.withAlpha(a);
    ren.drawRect({0.f, 0.f, 1280.f, 720.f}, {0.f, 0.f, 0.f, 0.30f * a});
    nxui::Rect p = dotsPanelRect(m_dotsTiles.size());
    p.y -= 10.f * (1.f - a);
    ren.drawRoundedRect({p.x - 4.f, p.y + 10.f, p.width + 8.f, p.height + 4.f}, {0.f, 0.f, 0.f, 0.28f * a}, 24.f);
    ren.drawRoundedRect(p, {0.10f, 0.11f, 0.15f, 0.90f * a}, 20.f);
    ren.drawRoundedRectOutline(p, {1.f, 1.f, 1.f, 0.14f * a}, 20.f, 1.5f);
    // Pointer notch under the "..." button.
    ren.drawTriangle({layout::kMenuX - 10.f, p.y + 1.f}, {layout::kMenuX + 10.f, p.y + 1.f}, {layout::kMenuX, p.y - 9.f},
                     {0.10f, 0.11f, 0.15f, 0.90f * a});

    auto& sf = m_chrome.smallFont();
    auto& lf = m_chrome.labelFont();
    m_chrome.textMid(ren, sf, i18n.tr("cards.pages", "Pages"), p.x + 21.f, p.y + 29.f, white);

    const auto shown = pages::shown(m_core.config().cards);
    const float chipW = (p.width - 24.f - 9.f * 3.f) / 4.f;
    for (std::size_t c = 0; c < shown.size() && c < 4; ++c) {
        const int page = shown[c];
        const nxui::Rect chip{p.x + 17.f + static_cast<float>(c) * (chipW + 9.f), p.y + 47.f, chipW, 52.f};
        const bool current = page == m_page;
        const bool focus = m_dotsRow == 0 && m_dotsCol == static_cast<int>(c);
        ren.drawRoundedRect(chip, current ? CardsChrome::kWhite.withAlpha(0.95f * a) : nxui::Color{1.f, 1.f, 1.f, 0.10f * a},
                            26.f);
        if (focus)
            ren.drawRoundedRectOutline({chip.x - 3.f, chip.y - 3.f, chip.width + 6.f, chip.height + 6.f},
                                       CardsChrome::accent(a), 29.f, 2.5f);
        const std::string name = m_chrome.fit(sf, retro::pageName(page), chip.width - 12.f);
        const nxui::Color ink = current ? nxui::Color{0.08f, 0.09f, 0.12f, a} : white;
        m_chrome.textMid(ren, sf, name, chip.x + (chip.width - sf.measure(name).x) * 0.5f, chip.y + 26.f, ink);
    }

    for (std::size_t i = 0; i < m_dotsTiles.size(); ++i) {
        const int row = static_cast<int>(i) / kDotsCols, col = static_cast<int>(i) % kDotsCols;
        const nxui::Rect t{p.x + 17.f + col * (kDotsTile + kDotsGap), p.y + 113.f + row * (kDotsTile + kDotsGap),
                           kDotsTile, kDotsTile};
        const bool focus = m_dotsRow == row + 1 && m_dotsCol == col;
        ren.drawRoundedRect(t, {1.f, 1.f, 1.f, (focus ? 0.16f : 0.07f) * a}, 14.f);
        if (focus)
            ren.drawRoundedRectOutline(t, CardsChrome::kWhite.withAlpha(0.9f * a), 14.f, 2.f);
        const auto& d = m_dotsTiles[i];
        ren.drawCircle({t.x + t.width * 0.5f, t.y + 38.f}, 25.f, d.color.withAlpha(a), 32);
        m_chrome.icon(ren, d.icon, t.x + t.width * 0.5f, t.y + 38.f, 26.f, white);
        const std::string lbl = m_chrome.fit(sf, d.label, t.width - 8.f);
        m_chrome.textMid(ren, sf, lbl, t.x + (t.width - sf.measure(lbl).x) * 0.5f, t.y + 82.f, white);
    }

    std::vector<ui::glyph::ActionHint> hints{
        {ui::glyph::button(nxui::Button::A), i18n.tr("hint.select", "Select")},
        {ui::glyph::button(nxui::Button::B), i18n.tr("hint.back", "Back")},
    };
    ui::glyph::drawHintBar(ren, m_fontIcons, sf, hints, p.right() - 16.f, p.bottom() - 12.f, a);
}

// ── Pages (E1, C-PG-1/3/4/5) ────────────────────────────────────────────────
void CardsHomeActivity::goToPage(int page, int dir) {
    if (page == m_page)
        return;
    if (m_moving)
        finishMove(true);
    cancelDock();
    if (dir == 0) {
        const auto list = pages::shown(m_core.config().cards);
        const auto a = std::find(list.begin(), list.end(), m_page);
        const auto b = std::find(list.begin(), list.end(), page);
        dir = b > a ? 1 : -1;
    }
    m_returnToLibrary = false;
    m_listSeen = true;
    m_deferredPageFocus = 0; // explicit navigation supersedes a pending HOME focus
    leaveRow(dir > 0 ? 1 : -1);
    m_page = page;
    m_catalog.setPage(page, m_core.config());
    m_selected = 0; // a tab always opens on its first one (2.6)
    m_scroll = 0.f;
    m_pageDir = dir > 0 ? 1 : -1;
    m_pageIn = 0.f;
    m_panelZone = false;
    // The art on screen fades out from where it is (OmniLaunch-Mod).
    if (m_lastBgAlpha >= 0.05f && m_lastBgAlpha >= m_lastPrevAlpha) {
        m_bgPrevId = m_bgId;
        m_bgPrevStart = m_lastBgAlpha;
    } else if (m_lastPrevAlpha >= 0.05f) {
        m_bgPrevStart = m_lastPrevAlpha;
    } else {
        m_bgPrevId = 0;
        m_bgPrevStart = 0.f;
    }
    m_bgId = 0;
    m_bgChangedAt = m_time;
    m_detailChangedAt = m_time;
    m_pageChangedAt = m_time; // the install island shows its percentage for a while
    if (!m_pageQuiet)
        m_audio.playSfx(Sfx::SpaceChange);
    DebugLog::log("[cards] page %d (%d cards)", page, m_catalog.count());
}

// ── Sort and Move mode (E2, C-IN-5) ─────────────────────────────────────────
void CardsHomeActivity::openSortSheet() {
    auto& i18n = nxui::I18n::instance();
    if (m_page == AppConfig::CardsPrefs::kNintendo)
        return;
    if (m_page == AppConfig::CardsPrefs::kMedia) {
        showToast(i18n.tr("cards.media_order", "Media keeps your order: + > Move"));
        return;
    }
    if (!m_userSelect)
        return;
    m_audio.playSfx(Sfx::ModalShow);
    m_userSelect->show(
        i18n.tr("cards.sort", "Sort"),
        i18n.tr("cards.sort_desc", "Choose the order of your software."),
        {
            {i18n.tr("cards.sort_recent", "Last played"), [this]() { applySort(0); }, true},
            {i18n.tr("cards.sort_title", "Title"), [this]() { applySort(1); }, true},
            {i18n.tr("cards.sort_played", "Most played"), [this]() { applySort(2); }, true},
            {i18n.tr("cards.sort_mine", "My order"), [this]() { applySort(3); }, true},
        },
        m_core.config().cardsSort, {});
    focusManager().setFocus(m_userSelect.get());
}

void CardsHomeActivity::applySort(int mode) {
    auto& config = m_core.config();
    if (config.cardsSort == mode)
        return;
    // "My order" chosen for the first time starts from what is shown now.
    if (mode == 3 && config.cards.gamesOrder.empty() && m_page == AppConfig::CardsPrefs::kGames)
        config.cards.gamesOrder = m_catalog.pageIds();
    config.cardsSort = mode;
    saveConfig("cards sort");
    if (m_catalog.count() == 0)
        return;
    const std::uint64_t keep = m_catalog.at(m_selected).app.titleId;
    m_catalog.sort(config);
    const int index = m_catalog.indexOf(keep);
    m_selected = index >= 0 ? index : 0;
    m_scroll = static_cast<float>(m_selected);
    DebugLog::log("[cards] sort %d", mode);
}

void CardsHomeActivity::startMove() {
    if (m_catalog.count() < 2)
        return;
    m_moveBackup = m_catalog.pageIds();
    m_moving = true;
    m_moveFrom = m_selected;
    m_panelZone = false;
    m_topZone = false;
    m_repeatDir = 0;
    m_audio.playSfx(Sfx::Activate);
}

void CardsHomeActivity::finishMove(bool keep) {
    if (!m_moving)
        return;
    m_moving = false;
    m_repeatDir = 0;
    auto& config = m_core.config();
    if (!keep) {
        const std::uint64_t id = m_catalog.count() > 0 ? m_catalog.at(m_selected).app.titleId : 0;
        // Put every card back where it was (selection sort by backup order).
        for (int i = 0; i < m_catalog.count() && i < static_cast<int>(m_moveBackup.size()); ++i) {
            const int at = m_catalog.indexOf(m_moveBackup[static_cast<std::size_t>(i)]);
            if (at >= 0 && at != i)
                m_catalog.swapEntries(i, at);
        }
        if (m_playtimeSortDeferred && config.cardsSort == 2)
            m_catalog.sort(config);
        m_playtimeSortDeferred = false;
        m_selected = std::max(0, m_catalog.indexOf(id));
        m_scroll = static_cast<float>(m_selected);
        m_audio.playSfx(Sfx::ModalHide);
        return;
    }
    const auto ids = m_catalog.pageIds();
    if (ids == m_moveBackup) {
        if (m_playtimeSortDeferred && config.cardsSort == 2) {
            const auto id = m_catalog.at(m_selected).app.titleId;
            m_catalog.sort(config);
            m_selected = std::max(0, m_catalog.indexOf(id));
        }
        m_playtimeSortDeferred = false;
        return;
    }
    m_playtimeSortDeferred = false;
    // Media has its own hand order; the other pages share one: only this
    // page's ids are replaced, the rest stay after them.
    auto& order = m_page == AppConfig::CardsPrefs::kMedia ? config.cards.mediaOrder : config.cards.gamesOrder;
    const std::unordered_set<std::uint64_t> here(ids.begin(), ids.end());
    std::vector<std::uint64_t> merged = ids;
    for (std::uint64_t id : order)
        if (!here.count(id))
            merged.push_back(id);
    std::erase(merged, pages::libraryId());
    order = std::move(merged);
    if (m_page == AppConfig::CardsPrefs::kGames || m_libraryOpen)
        config.cardsSort = 3; // C-PG-1: moving a card makes "my order" the sort
    saveConfig("cards move");
    m_audio.playSfx(Sfx::ConfirmPositive);
    DebugLog::log("[cards] move saved (page %d)", m_page);
}

void CardsHomeActivity::handleMoveInput() {
    auto& in = app().input();
    using B = nxui::Button;
    if (in.isDown(B::B)) {
        finishMove(false);
        return;
    }
    if (in.isDown(B::A) || in.isDown(B::Plus)) {
        finishMove(true);
        return;
    }
    // Along the row (or the list); in the library also a whole column.
    const bool left = in.isHeld(B::DLeft) || in.isHeld(B::LStickL), right = in.isHeld(B::DRight) || in.isHeld(B::LStickR);
    const bool up = in.isHeld(B::DUp) || in.isHeld(B::LStickU), down = in.isHeld(B::DDown) || in.isHeld(B::LStickD);
    const int across = left != right ? (left ? -1 : 1) : 0, along = up != down ? (up ? -1 : 1) : 0;
    const int dir = m_libraryOpen ? (across ? across * layout::kLibRows : along) : layout::isList() ? along : across;
    auto carry = [this](int d) {
        const int step = d > 0 ? 1 : -1;
        int at = m_selected;
        for (int k = 0; k != d; k += step) { // one swap at a time keeps the others in order
            const int next = at + step;
            if (next < 0 || next >= m_catalog.count() ||
                m_catalog.at(next).app.titleId == pages::libraryId())
                break;
            m_catalog.swapEntries(at, next);
            at = next;
        }
        if (at == m_selected)
            return;
        m_selected = at;
        m_audio.playSfx(Sfx::Navigate);
    };
    if (const int step = heldStep(dir, kMoveRepeatDelay, kMoveRepeatRate))
        carry(step);
}

void CardsHomeActivity::drawMoveHint(nxui::Renderer& ren) {
    if (!m_moving)
        return;
    auto& i18n = nxui::I18n::instance();
    const std::string hint = m_libraryOpen || layout::isList()
        ? i18n.tr("cards.move_hint_grid", "D-Pad  Move     A  Drop     B  Cancel")
        : i18n.tr("cards.move_hint", "Left/Right  Move     A  Drop     B  Cancel");
    auto& f = m_chrome.labelFont();
    const float w = f.measure(hint).x + 48.f;
    const nxui::Rect box{640.f - w * 0.5f, 272.f, w, 44.f};
    ren.drawRoundedRect(box, CardsChrome::accent(0.85f), 22.f);
    m_chrome.textMid(ren, f, hint, box.x + 24.f, box.y + 22.f, CardsChrome::kWhite);
}

int CardsHomeActivity::naturalPage(std::uint64_t titleId, const std::string& title, const std::string& englishTitle,
                                   const std::string& nroPath) const {
    using P = AppConfig::CardsPrefs;
    if (vita::isId(titleId)) return P::kPsVita;
    if (!nroPath.empty()) {
        const std::string& roms = m_core.config().romsBasePath;
        if (pages::isThreeDsPath(nroPath, roms)) return P::k3ds;
        if (pages::isPsVitaPath(nroPath, roms)) return P::kPsVita;
        const int port = retro::portPage(nroPath);
        if (port >= 0) return port;
        return pages::isPsVitaName(title) ? P::kPsVita : P::kHomebrew;
    }
    if (pages::isPsVitaTitle(titleId, title, englishTitle)) return P::kPsVita;
    return pages::isForwarderId(titleId) ? P::kHomebrew : P::kGames;
}

int CardsHomeActivity::homePage(std::uint64_t titleId, const std::string& title, const std::string& englishTitle,
                                const std::string& nroPath) const {
    const auto& c = m_core.config().cards;
    const int moved = c.movedPage(titleId);
    if (moved >= 0) return moved;
    if (nroPath.empty() && c.isMedia(titleId)) return AppConfig::CardsPrefs::kMedia;
    return naturalPage(titleId, title, englishTitle, nroPath);
}

bool CardsHomeActivity::homebrewStaysOpen(const std::string& nroPath) const {
    const auto& cfg = m_core.config();
    if (!cfg.closeHomebrewOnHome)
        return true; // the general switch is off: everything stays
    std::string low = nroPath;
    for (auto& ch : low) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    if (retro::isPrismaDs(low) || retro::isCachalote(low) || retro::isToronja(low))
        return true; // these games wait behind HOME, like any other (the last two save nothing on closing)
    if (retro::isEmulator(low))
        return false; // RetroArch: the daemon closes it (it saves the game)
    for (const auto& r : cfg.homebrewOpenRules) { // chosen on its card
        std::string rl = r.size() > 1 ? r.substr(1) : std::string();
        for (auto& ch : rl) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        if (!rl.empty() && rl == low)
            return r[0] == '+';
    }
    const std::uint64_t id = pages::homebrewId(nroPath);
    std::string title;
    const int idx = m_catalog.indexOf(id);
    if (idx >= 0 && idx < m_catalog.count())
        title = m_catalog.at(idx).app.englishTitle;
    const int page = homePage(id, title, title, nroPath);
    if (page != AppConfig::CardsPrefs::kHomebrew && page != AppConfig::CardsPrefs::kMedia)
        return true; // on a games tab it is a game
    return cfg.keepHomebrewOpen(nroPath); // TV players stay
}

// "Move to tab" (OmniLaunch-Mod): any card to any tab, e.g. an N64 port
// installed as a Switch title onto the N64 tab.
void CardsHomeActivity::openMoveToTabSheet(std::uint64_t titleId) {
    using Row = CardsSheet::Row;
    auto& tr = nxui::I18n::instance();
    const int idx = m_catalog.indexOf(titleId);
    if (idx < 0)
        return;
    const CardEntry& card = m_catalog.at(idx);
    const bool nro = card.isHomebrew && !card.homebrewPath.empty() && pages::isHomebrewId(titleId);
    const int natural = naturalPage(titleId, card.app.title, card.app.englishTitle, nro ? card.homebrewPath : std::string());
    auto current = [this, titleId, natural, nro]() {
        const auto& c = m_core.config().cards;
        const int mp = c.movedPage(titleId);
        if (mp >= 0) return mp;
        if (!nro && c.isMedia(titleId)) return static_cast<int>(AppConfig::CardsPrefs::kMedia);
        return natural;
    };
    std::vector<int> targets = {AppConfig::CardsPrefs::kGames, AppConfig::CardsPrefs::kHomebrew,
                                AppConfig::CardsPrefs::kMedia, AppConfig::CardsPrefs::kPsVita,
                                AppConfig::CardsPrefs::k3ds};
    for (const auto& s : retro::systems())
        if (s.page != AppConfig::CardsPrefs::k3ds) targets.push_back(s.page);
    std::vector<Row> rows;
    int focusRow = 0;
    for (int target : targets) {
        Row r;
        r.label = retro::pageName(target);
        if (target == current())
            focusRow = static_cast<int>(rows.size());
        r.value = [this, current, target]() {
            return target == current() ? nxui::I18n::instance().tr("cards.tab_current", "Current") : std::string();
        };
        r.onA = [this, titleId, target, natural, nro]() {
            auto& config = m_core.config();
            config.cards.setMovedPage(titleId, -1);
            if (!nro)
                pages::setMedia(config.cards, titleId, false);
            if (target == AppConfig::CardsPrefs::kMedia && !nro)
                pages::setMedia(config.cards, titleId, true);
            else if (target != natural)
                config.cards.setMovedPage(titleId, target);
            if (config.cards.pageHidden(target))
                pages::togglePage(config.cards, target);
            config.cards.normalize();
            // New on that tab: at the front of its row, as what arrives from
            // another console or a drive. Never used, it went past the last
            // card of the row and only the library had it.
            config.noteOpened(titleId, config.nextLastOpenedAt());
            saveConfig("cards move to tab");
            m_cardOptReturn.valid = false;
            m_sheet.close();
            m_catalog.rebuild(config);
            m_selected = std::clamp(m_selected, 0, std::max(0, m_catalog.count() - 1));
            m_scroll = static_cast<float>(m_selected);
            showToast(nxui::I18n::instance().tr("cards.moved_to", "Moved to") + " " + retro::pageName(target));
        };
        rows.push_back(std::move(r));
    }
    m_sheet.open(tr.tr("cards.opt_move_tab", "Move to tab"), {{std::string(), std::move(rows)}}, 0, focusRow);
}

} // namespace cards
