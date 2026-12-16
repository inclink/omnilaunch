#include "cards/CardsCatalog.hpp"
#include "core/IconPack.hpp"
#include "cards/CardsArt.hpp"
#include "cards/CardsPages.hpp"
#include "core/Config.hpp"
#include "core/DebugLog.hpp"
#include "home/AppFetch.hpp"
#include "homebrew/HomebrewStore.hpp"
#include "launcher/AppListLoader.hpp"
#include "steamgriddb/SteamGridDbManager.hpp"
#include <nxui/core/GpuDevice.hpp>
#include <nxui/core/I18n.hpp>
#include <nxui/core/Renderer.hpp>
#include <nxui/core/ThreadPool.hpp>
#include <algorithm>
#include <chrono>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <system_error>

namespace cards {

namespace {
bool isPsVitaTitle(const AppEntry& app) {
    return pages::isPsVitaTitle(app.titleId, app.title, app.englishTitle);
}

std::vector<HomebrewApp> scanHomebrewDirectory(const std::string& root, int maxDepth,
                                               const std::string& excludedSubdirectory = {}) {
    std::vector<HomebrewApp> out;
    std::error_code ec;
    for (auto it = std::filesystem::recursive_directory_iterator(
             root, std::filesystem::directory_options::skip_permission_denied, ec);
         !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
        if (it->is_directory(ec)) {
            if (ec) { ec.clear(); continue; }
            std::string directory = it->path().filename().string();
            std::transform(directory.begin(), directory.end(), directory.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (it.depth() >= maxDepth || (!excludedSubdirectory.empty() && directory == excludedSubdirectory))
                it.disable_recursion_pending();
            continue;
        }
        if (!it->is_regular_file(ec) || ec) { ec.clear(); continue; }
        std::string ext = it->path().extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (ext != ".nro")
            continue;
        HomebrewApp app;
        if (readHomebrew(it->path().string(), app, false))
            out.push_back(std::move(app));
    }
    std::sort(out.begin(), out.end(), [](const HomebrewApp& a, const HomebrewApp& b) {
        std::string an = a.name, bn = b.name;
        std::transform(an.begin(), an.end(), an.begin(), [](unsigned char c) { return std::tolower(c); });
        std::transform(bn.begin(), bn.end(), bn.begin(), [](unsigned char c) { return std::tolower(c); });
        return an < bn;
    });
    return out;
}
} // namespace

void CardsCatalog::startLoad(AppListLoader& loader, nxui::ThreadPool& pool, const AppConfig& config) {
    // Classic installs its own transform and prefetch choice in onCreate; this
    // frontend wants the raw list and decodes icons lazily per card.
    loader.setPendingTransform({});
    loader.setPrefetchIcons(false);
    loader.startAsync(pool);
    m_loading = true;
    if (!m_retroPagesLoaded) {
        m_retroPagesLoaded = true;
        loadRetroPages();
    }
    pages::loadVistaShortcuts(); // a short folder listing
    refreshPageFiles(pool, config);
}

bool CardsCatalog::poll(AppListLoader& loader, const AppConfig& config) {
    if (!m_loading || !loader.isReady())
        return false;
    m_loading = false;

    // Render-thread cost of the hand-over, logged so a slow first frame can be
    // attributed to finalize() or to the page build (sort, filter).
    using Clock = std::chrono::steady_clock;
    const auto msSince = [](Clock::time_point from) {
        return std::chrono::duration<double, std::milli>(Clock::now() - from).count();
    };
    const auto pollStart = Clock::now();
    // finalize() fills a model and an icon streamer; the streamer only holds
    // compressed bytes here (no textures) and is dropped at once.
    GridModel model;
    IconStreamer scratch;
    const bool finalized = loader.finalize(model, scratch);
    const double finalizeMs = msSince(pollStart);
    if (!finalized) {
        DebugLog::log("[cards] catalogue load failed; keeping %zu cards", m_entries.size());
        return false;
    }

    std::vector<AppEntry> apps;
    for (const auto& e : model.entries())
        if (e.isApplication() && e.titleId != 0)
            apps.push_back(e);
    // Refresh invalidates images, but must not join a decode doing SD I/O.
    // Jobs capture only shared result storage; abandoned results cannot reattach.
    for (auto& pending : m_pending) pending.cancelled->store(true);
    m_pending.clear();
    // OmniLaunch-Mod: the icons already shown are kept (setPage parks and
    // adopts them), so a refresh (a game card in or out) does not flash grey
    // tiles while every icon decodes again.
    m_all = std::move(apps);
    publishOptionalPages(config);
    const auto pageStart = Clock::now();
    setPage(m_page, config);
    DebugLog::log("[cards] catalogue %zu titles (sort %d) finalize %.1f ms, page %.1f ms, total %.1f ms",
                  m_all.size(), config.cardsSort, finalizeMs, msSince(pageStart), msSince(pollStart));
    return true;
}

void CardsCatalog::refreshPageFiles(nxui::ThreadPool& pool, const AppConfig& config) {
    if (m_fileFuture.valid()) {
        m_rescanQueued = true;
        return;
    }
    auto result = std::make_shared<PageFiles>();
    const std::string romsBasePath = config.romsBasePath;
    try {
        m_fileFuture = pool.submit([result, romsBasePath] {
#ifdef SWITCHU_MENU
            result->homebrew = scanHomebrew("sdmc:/switch/OmniLaunch/OmniLaunch.nro", false);
            std::error_code ec;
            // Ready to drop the 3DS .nro files in.
            std::filesystem::create_directories(pages::threeDsFolders(romsBasePath).front(), ec);
            ec.clear();
            for (const auto& folder : pages::threeDsFolders(romsBasePath))
                for (auto& hb : scanHomebrewDirectory(folder, 1))
                    result->threeDs.push_back(std::move(hb));
            // One kept inside /switch is a 3DS game, not a homebrew as well.
            std::erase_if(result->homebrew, [&romsBasePath](const HomebrewApp& hb) {
                return pages::isThreeDsPath(hb.path, romsBasePath);
            });
            result->psVita = scanHomebrewDirectory(pages::psVitaFolder(romsBasePath), 0, "roms");
            if (std::filesystem::exists(pages::kTikTokNro, ec)) result->tiktok = pages::kTikTokNro;
            result->browser = home::installedBrowserPath();
#endif
            // Retro systems (OmniLaunch-Mod): their ROM folders, off the UI thread.
            for (const auto& sys : retro::systems())
                if (!sys.dirs.empty())
                    result->roms.emplace_back(sys.page, retro::scan(sys));
        });
        m_fileResult = std::move(result);
    } catch (...) {}
}

bool CardsCatalog::pollPageFiles(nxui::ThreadPool& pool, const AppConfig& config) {
    if (!m_fileFuture.valid() ||
        m_fileFuture.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return false;
    bool changed = false;
    try {
        m_fileFuture.get();
        // A rescan requested during this read supersedes it (e.g. install).
        if (!m_rescanQueued) { m_files = std::move(*m_fileResult); changed = true; }
    } catch (...) {}
    m_fileResult.reset();
    if (changed)
        publishRetroPages();
    if (changed && (m_page == pages::Prefs::kHomebrew || m_page == pages::Prefs::kMedia ||
                    retro::isRetroPage(m_page) || m_page == pages::Prefs::kPsVita ||
                    m_page == pages::Prefs::k3ds))
        setPage(m_page, config);
    if (changed)
        publishOptionalPages(config);
    if (m_rescanQueued) {
        m_rescanQueued = false;
        refreshPageFiles(pool, config);
    }
    return changed;
}

// Which retro pages have something: ROMs, or a port / emulator of theirs.
namespace {
constexpr const char* kRetroPagesFile = "sdmc:/config/OmniLaunch/retro_pages.txt";
}

// The retro pages known to have games, from the last run: tabs (and the page
// HOME comes back to) are right from the first frame, before the scan ends.
void CardsCatalog::loadRetroPages() {
    std::vector<int> pagesWith;
    if (FILE* f = std::fopen(kRetroPagesFile, "r")) {
        int p = 0;
        while (std::fscanf(f, "%d", &p) == 1)
            if (retro::isRetroPage(p))
                pagesWith.push_back(p);
        std::fclose(f);
    }
    retro::setAvailable(pagesWith);
    m_retroPagesSaved = pagesWith;
}

void CardsCatalog::publishRetroPages() {
    std::vector<int> pagesWith;
    for (const auto& [page, list] : m_files.roms)
        if (!list.empty())
            pagesWith.push_back(page);
#ifdef SWITCHU_MENU
    for (const HomebrewApp& hb : m_files.homebrew) {
        const int p = retro::portPage(hb.path);
        if (p >= 0 && std::find(pagesWith.begin(), pagesWith.end(), p) == pagesWith.end())
            pagesWith.push_back(p);
    }
#endif
    std::sort(pagesWith.begin(), pagesWith.end());
    retro::setAvailable(pagesWith);
    if (pagesWith != m_retroPagesSaved) {
        if (FILE* f = std::fopen(kRetroPagesFile, "w")) {
            for (int p : pagesWith)
                std::fprintf(f, "%d\n", p);
            std::fclose(f);
        }
        m_retroPagesSaved = pagesWith;
    }
}

void CardsCatalog::publishOptionalPages(const AppConfig& config) {
    namespace pg = cards::pages;
    bool vitaAvailable = false;
    for (const auto& app : m_all) {
        const int moved = config.cards.movedPage(app.titleId);
        if (moved == pg::Prefs::kPsVita || (moved < 0 && pg::isForwarderId(app.titleId) && isPsVitaTitle(app))) {
            vitaAvailable = true;
            break;
        }
    }
    if (!vitaAvailable) {
        vitaAvailable = std::any_of(m_files.psVita.begin(), m_files.psVita.end(),
            [&config](const HomebrewApp& hb) {
                const int moved = config.cards.movedPage(pages::homebrewId(hb.path));
                return moved < 0 || moved == pages::Prefs::kPsVita;
            });
    }
    if (!vitaAvailable) {
        for (const auto& hb : m_files.homebrew) {
            const int moved = config.cards.movedPage(pg::homebrewId(hb.path));
            if (moved == pg::Prefs::kPsVita ||
                (moved < 0 && pg::isPsVitaName(hb.name))) {
                vitaAvailable = true;
                break;
            }
        }
        if (!vitaAvailable) {
            for (const auto& hb : m_files.threeDs) {
                if (config.cards.movedPage(pg::homebrewId(hb.path)) == pg::Prefs::kPsVita) {
                    vitaAvailable = true;
                    break;
                }
            }
        }
    }
    const bool threeDsAvailable = std::any_of(m_files.threeDs.begin(), m_files.threeDs.end(),
        [&config](const HomebrewApp& hb) {
            const int moved = config.cards.movedPage(pages::homebrewId(hb.path));
            return moved < 0 || moved == pages::Prefs::k3ds;
        }) ||
        std::any_of(m_all.begin(), m_all.end(), [&config](const AppEntry& app) {
            return config.cards.movedPage(app.titleId) == pg::Prefs::k3ds;
        });
    pg::setOptionalPageAvailable(pg::Prefs::kPsVita, vitaAvailable);
    pg::setOptionalPageAvailable(pg::Prefs::k3ds, threeDsAvailable);
}

void CardsCatalog::noteInstalled(std::uint64_t titleId) {
    if (titleId == pages::homebrewId(pages::kTikTokNro)) m_files.tiktok = pages::kTikTokNro;
    if (titleId == pages::homebrewId(home::kBrowserNro)) m_files.browser = home::kBrowserNro;
}

void CardsCatalog::setPage(int page, const AppConfig& config) {
    namespace pg = cards::pages;
    publishOptionalPages(config);
    m_libraryTotal = 0;
    // Textures follow the title id: keep the ones still on the page.
    for (auto& entry : m_entries) {
        if (!entry.icon) continue;
        const auto id = entry.app.titleId;
        std::erase_if(m_parked, [id](const CardEntry& e) { return e.app.titleId == id; });
        m_parked.push_back(std::move(entry));
    }
    m_entries.clear();
    // A decode still pending keeps its request flag, so it is not queued twice.
    auto adopt = [this](CardEntry& c) {
        if (c.system) {
            const std::string own = customTileIcon(c.app.titleId);
            if (!own.empty()) {
                c.iconFile = own;
                c.customIcon = true;
            }
        }
        for (auto& o : m_parked)
            if (o.app.titleId == c.app.titleId && o.iconFile == c.iconFile &&
                o.homebrewPath == c.homebrewPath && (o.version == c.version || !c.isHomebrew) &&
                o.needsDownload == c.needsDownload) {
                c.icon = std::move(o.icon);
                c.iconFresh = o.iconFresh;
                c.iconSnap = std::move(o.iconSnap);
                c.iconRequested = o.iconRequested;
                c.iconFailed = o.iconFailed;
                return;
            }
    };
    m_page = page;
    {
        std::vector<int> moved;
        for (const auto& m : config.cards.pageMoves)
            if (m.size() > 17) {
                const int p = std::atoi(m.c_str() + 17);
                if (retro::isRetroPage(p)) moved.push_back(p);
            }
        retro::setMovedPages(moved);
    }
    // A homebrew (.nro) card (OmniLaunch-Mod: shared by every page it can be on).
    auto homebrewCard = [&](const HomebrewApp& hb) {
        CardEntry c;
        c.isHomebrew = true;
        c.homebrewPath = hb.path;
        c.author = hb.author;
        c.version = hb.version;
        c.app.title = hb.name.empty() ? std::filesystem::path(c.homebrewPath).stem().string() : hb.name;
        c.app.englishTitle = c.app.title;
        c.app.titleId = pg::homebrewId(c.homebrewPath);
        c.app.title = config.customTitle(c.app.titleId, c.app.title);
        c.app.kind = GridEntryKind::Application;
        c.app.userRequired = false;
        c.iconFile = customTileIcon(c.app.titleId);
        adopt(c);
        m_entries.push_back(std::move(c));
    };
    // Titles moved here by hand (+ > Move to tab).
    auto addMovedHere = [&](int here) {
        for (const auto& a : m_all) {
            if (config.cards.movedPage(a.titleId) != here)
                continue;
            CardEntry c;
            c.app = a;
            c.app.title = config.customTitle(a.titleId, a.title);
            adopt(c);
            m_entries.push_back(std::move(c));
        }
#ifdef SWITCHU_MENU
        for (const HomebrewApp& hb : m_files.homebrew)
            if (config.cards.movedPage(pg::homebrewId(hb.path)) == here)
                homebrewCard(hb);
        for (const HomebrewApp& hb : m_files.threeDs)
            if (config.cards.movedPage(pg::homebrewId(hb.path)) == here)
                homebrewCard(hb);
        for (const HomebrewApp& hb : m_files.psVita)
            if (config.cards.movedPage(pg::homebrewId(hb.path)) == here)
                homebrewCard(hb);
#endif
    };
    (void)homebrewCard;
    if (page == pg::Prefs::kNintendo) {
        auto& i18n = nxui::I18n::instance();
        struct Tile { pg::SystemTile id; const char* key; const char* fallback; const char* icon; };
        static const Tile kTiles[] = {
            {pg::SystemTile::Album, "cards.tile_album", "Album", "album.png"},
            {pg::SystemTile::Controllers, "cards.tile_controllers", "Controllers", "controller.png"},
            {pg::SystemTile::MiiEditor, "cards.tile_mii", "Mii Maker", "mii_editor.png"},
            {pg::SystemTile::Internet, "cards.tile_internet", "Internet", "network.png"},
            {pg::SystemTile::Users, "cards.tile_users", "Users", "switch_logo_white.png"},
            {pg::SystemTile::QuickSettings, "cards.tile_quick", "Quick settings", "toggle.png"},
            {pg::SystemTile::Receive, "cards.tile_receive", "Receive files", "cards/download.png"},
        };
        for (const auto& t : kTiles) {
            CardEntry c;
            c.system = true;
            c.app.titleId = pg::systemId(t.id);
            c.app.title = config.customTitle(c.app.titleId, i18n.tr(t.key, t.fallback));
            c.app.kind = GridEntryKind::Application;
            c.app.userRequired = false;
            c.iconFile = iconpack::resolve(t.icon, m_assetsRoot + "/icons/" + t.icon);
            adopt(c);
            m_entries.push_back(std::move(c));
        }
    } else if (page == pg::Prefs::kPsVita) {
        for (const auto& app : m_all) {
            const int moved = config.cards.movedPage(app.titleId);
            if (moved == page || (moved < 0 && pg::isForwarderId(app.titleId) && isPsVitaTitle(app))) {
                CardEntry c;
                c.app = app;
                c.app.title = config.customTitle(app.titleId, app.title);
                adopt(c);
                m_entries.push_back(std::move(c));
            }
        }
#ifdef SWITCHU_MENU
        for (const HomebrewApp& hb : m_files.psVita) {
            const auto id = pg::homebrewId(hb.path);
            const int moved = config.cards.movedPage(id);
            if (moved < 0 || moved == page)
                homebrewCard(hb);
        }
        for (const HomebrewApp& hb : m_files.homebrew) {
            const auto id = pg::homebrewId(hb.path);
            if (config.cards.movedPage(id) == page ||
                (config.cards.movedPage(id) < 0 && pg::isPsVitaName(hb.name)))
                homebrewCard(hb);
        }
        for (const HomebrewApp& hb : m_files.threeDs) {
            const auto id = pg::homebrewId(hb.path);
            if (config.cards.movedPage(id) == page)
                homebrewCard(hb);
        }
#endif
    } else if (page == pg::Prefs::k3ds) {
        for (const auto& hb : m_files.threeDs) {
            const int moved = config.cards.movedPage(pg::homebrewId(hb.path));
            if (moved < 0)
                homebrewCard(hb);
        }
        addMovedHere(page);
    } else if (retro::isRetroPage(page)) {
        // A retro system: its ROMs, then its ports and emulators (homebrew).
        const retro::System* sys = retro::byPage(page);
        for (const auto& [p, list] : m_files.roms) {
            if (p != page || !sys) continue;
            const std::string icon = iconpack::resolve(sys->icon, m_assetsRoot + "/icons/" + sys->icon);
            for (const auto& rom : list) {
                CardEntry c;
                c.isRom = true;
                c.romPage = page;
                c.romPath = rom.path;
                c.app.titleId = retro::romId(rom.path);
                c.app.title = config.customTitle(c.app.titleId, rom.title);
                c.app.englishTitle = rom.title;
                c.app.kind = GridEntryKind::Application;
                c.app.userRequired = false;
                // The ROM's own square picture (OmniLaunch-Mod): one from the SD
                // card, a SteamGridDB icon, or its cover (cropped square);
                // otherwise the console's icon.
                c.iconFile = customTileIcon(c.app.titleId);
                if (c.iconFile.empty()) {
                    const std::string sgdbIcon = SteamGridDbManager::iconPath(c.app.titleId);
                    if (FILE* f = std::fopen(sgdbIcon.c_str(), "rb")) {
                        std::fclose(f);
                        c.iconFile = sgdbIcon;
                    }
                }
                retro::rememberRom(c.app.titleId, rom.path);
                if (c.iconFile.empty())
                    c.iconFile = CardsArt::coverPath(c.app.titleId);
                if (c.iconFile.empty())
                    c.iconFile = icon;
                c.author = sys->name;
                adopt(c);
                m_entries.push_back(std::move(c));
            }
        }
#ifdef SWITCHU_MENU
        for (const HomebrewApp& hb : m_files.homebrew) {
            if (retro::portPage(hb.path) != page) continue;
            if (config.cards.movedPage(pg::homebrewId(hb.path)) >= 0) continue; // moved: added below
            CardEntry c;
            c.isHomebrew = true;
            c.homebrewPath = hb.path;
            c.author = hb.author;
            c.version = hb.version;
            c.app.title = hb.name.empty() ? std::filesystem::path(c.homebrewPath).stem().string() : hb.name;
            c.app.englishTitle = c.app.title;
            c.app.titleId = pg::homebrewId(c.homebrewPath);
            c.app.title = config.customTitle(c.app.titleId, c.app.title);
            c.app.kind = GridEntryKind::Application;
            c.app.userRequired = false;
            c.iconFile = customTileIcon(c.app.titleId);
            adopt(c);
            m_entries.push_back(std::move(c));
        }
#endif
        addMovedHere(page);
        m_libraryTotal = static_cast<int>(m_entries.size());
        if (!m_libraryMode && m_libraryTotal > pg::kRecentGames) {
            sort(config);
            m_entries.erase(m_entries.begin() + pg::kRecentGames, m_entries.end());
            auto& i18n = nxui::I18n::instance();
            CardEntry lib;
            lib.system = true;
            lib.app.titleId = pg::libraryId();
            lib.app.title = i18n.tr("cards.library_full", "Full library");
            lib.app.kind = GridEntryKind::Application;
            lib.app.userRequired = false;
            m_entries.push_back(std::move(lib));
        }
    } else if (page == pg::Prefs::kHomebrew) {
#ifdef SWITCHU_MENU
        for (const HomebrewApp& hb : m_files.homebrew) {
            const int moved = config.cards.movedPage(pg::homebrewId(hb.path));
            if ((moved >= 0 && moved != page) || (moved < 0 && pg::isPsVitaName(hb.name)))
                continue;
            homebrewCard(hb);
        }
        for (const HomebrewApp& hb : m_files.threeDs)
            if (config.cards.movedPage(pg::homebrewId(hb.path)) == page)
                homebrewCard(hb);
        for (const HomebrewApp& hb : m_files.psVita)
            if (config.cards.movedPage(pg::homebrewId(hb.path)) == page)
                homebrewCard(hb);
#endif
        // Homebrew installed as a title (NSP forwarders) lives here too, not
        // among the games. It still launches as an application.
        for (const auto& a : m_all) {
            if (!pg::isForwarderId(a.titleId) || config.cards.isMedia(a.titleId))
                continue;
            if (config.cards.movedPage(a.titleId) >= 0)
                continue; // moved by hand: on that page
            if (isPsVitaTitle(a))
                continue; // detected Vita / Xenosphere forwarders have their own tab
            CardEntry c;
            c.app = a;
            c.app.title = config.customTitle(a.titleId, a.title);
            adopt(c);
            m_entries.push_back(std::move(c));
        }
        // Installed titles moved here by hand (homebrew .nro ones are above).
        for (const auto& a : m_all) {
            if (config.cards.movedPage(a.titleId) != page)
                continue;
            CardEntry c;
            c.app = a;
            c.app.title = config.customTitle(a.titleId, a.title);
            adopt(c);
            m_entries.push_back(std::move(c));
        }
        // Updates for the homebrew above (was in the "..." menu).
        {
            auto& i18n = nxui::I18n::instance();
            CardEntry c;
            c.system = true;
            c.app.titleId = pg::systemId(pg::SystemTile::Updates);
            c.app.title = i18n.tr("cards.menu_updates", "Updates");
            c.app.kind = GridEntryKind::Application;
            c.app.userRequired = false;
            c.iconFile = iconpack::resolve("cards/arrows.png", m_assetsRoot + "/icons/cards/arrows.png");
            adopt(c);
            m_entries.push_back(std::move(c));
        }
    } else {
        const bool media = page == pg::Prefs::kMedia;
        for (const auto& a : m_all) {
            if (const int mp = config.cards.movedPage(a.titleId); mp >= 0) {
                if (mp != page) continue; // moved by hand to another page
            } else {
            if (config.cards.isMedia(a.titleId) != media)
                continue;
            if (!media && pg::isForwarderId(a.titleId))
                continue; // forwarders are on the Homebrew page
            }
            CardEntry c;
            c.app = a;
            c.app.title = config.customTitle(a.titleId, a.title);
            adopt(c);
            m_entries.push_back(std::move(c));
        }
#ifdef SWITCHU_MENU
        for (const HomebrewApp& hb : m_files.homebrew)
            if (config.cards.movedPage(pg::homebrewId(hb.path)) == page)
                homebrewCard(hb);
        for (const HomebrewApp& hb : m_files.threeDs)
            if (config.cards.movedPage(pg::homebrewId(hb.path)) == page)
                homebrewCard(hb);
        for (const HomebrewApp& hb : m_files.psVita)
            if (config.cards.movedPage(pg::homebrewId(hb.path)) == page)
                homebrewCard(hb);
#endif
        if (media) {
            // Media app fetched on first use (as CardsNX): the BrowseNX
            // browser (OmniLaunch-Mod: the TikTok card was removed). The card keeps one stable id before and after
            // the download; A downloads it (progress dialog), then opens it.
            auto& i18n = nxui::I18n::instance();
            auto fetchCard = [&](const std::string& installed, const char* dest, const char* url,
                                 const std::string& title) {
                CardEntry c;
                c.isHomebrew = true;
                c.app.title = config.customTitle(pg::homebrewId(dest), title);
                c.app.titleId = pg::homebrewId(dest);
                c.app.kind = GridEntryKind::Application;
                c.app.userRequired = false;
                if (!installed.empty()) {
                    c.homebrewPath = installed;
                    c.author = "ad3333m";
                } else {
                    c.needsDownload = true;
                    c.homebrewPath = dest;
                    c.downloadUrl = url;
                    c.author = i18n.tr("cards.download_from_github", "Download from GitHub");
                    c.iconFile = m_assetsRoot + "/icons/cards/download.png";
                }
                adopt(c);
                m_entries.push_back(std::move(c));
            };
            fetchCard(m_files.browser, home::kBrowserNro, home::kBrowserUrl,
                      i18n.tr("cards.tile_browser", "Browser"));
            // Local music player (was the top bar / "..." menu Music).
            CardEntry music;
            music.system = true;
            music.app.titleId = pg::systemId(pg::SystemTile::Music);
            music.app.title = i18n.tr("cards.menu_music", "Music");
            music.app.kind = GridEntryKind::Application;
            music.app.userRequired = false;
            music.iconFile = iconpack::resolve("music_player.png", m_assetsRoot + "/icons/music_player.png");
            adopt(music);
            m_entries.insert(m_entries.begin(), std::move(music));
            // Live TV (OmniLaunch-Mod): opens an IPTV player homebrew.
            CardEntry tv;
            tv.system = true;
            tv.app.titleId = pg::systemId(pg::SystemTile::LiveTv);
            tv.app.title = config.customTitle(tv.app.titleId, i18n.tr("cards.tile_tv", "Live TV"));
            tv.app.kind = GridEntryKind::Application;
            tv.app.userRequired = false;
            tv.iconFile = iconpack::resolve("tv.png", m_assetsRoot + "/icons/tv.png");
            adopt(tv);
            m_entries.insert(m_entries.begin() + 1, std::move(tv));
        }
        if (page == pg::Prefs::kGames) {
            m_libraryTotal = static_cast<int>(m_entries.size());
            if (!m_libraryMode && !m_entries.empty()) {
                // PS5 HOME: the most recently played games, then "Game library".
                sort(config); // recent first in this mode
                if (static_cast<int>(m_entries.size()) > pg::kRecentGames)
                    m_entries.erase(m_entries.begin() + pg::kRecentGames, m_entries.end());
                auto& i18n = nxui::I18n::instance();
                CardEntry lib;
                lib.system = true;
                lib.app.titleId = pg::libraryId();
                lib.app.title = i18n.tr("cards.library", "Game library");
                lib.app.kind = GridEntryKind::Application;
                lib.app.userRequired = false;
                m_entries.push_back(std::move(lib));
            }
        }
        sort(config);
    }
    // A title can reappear after leaving its page while its decode is still
    // pending. Reconstruct request ownership from the job list as well.
    std::erase_if(m_parked, [](const CardEntry& e) { return !e.icon; });
    while (m_parked.size() > 48) m_parked.erase(m_parked.begin());
    for (auto& c : m_entries) {
        c.iconRequested = false;
        for (const auto& p : m_pending)
            if ((!p.cancelled || !p.cancelled->load()) &&
                p.titleId == c.app.titleId && p.iconFile == c.iconFile &&
                p.homebrewPath == c.homebrewPath && p.version == c.version && p.needsDownload == c.needsDownload)
                c.iconRequested = true;
    }
    // Pending decodes for absent titles are discarded by pumpIcons.
}

std::vector<std::uint64_t> CardsCatalog::pageIds() const {
    std::vector<std::uint64_t> ids;
    ids.reserve(m_entries.size());
    for (const auto& e : m_entries)
        ids.push_back(e.app.titleId);
    return ids;
}

void CardsCatalog::swapEntries(int i, int j) {
    if (i < 0 || j < 0 || i >= count() || j >= count() || i == j)
        return;
    std::swap(m_entries[static_cast<std::size_t>(i)], m_entries[static_cast<std::size_t>(j)]);
}

namespace {
std::string lowered(const std::string& s) {
    std::string out(s);
    for (auto& ch : out)
        if (ch >= 'A' && ch <= 'Z')
            ch = static_cast<char>(ch - 'A' + 'a');
    return out;
}
} // namespace

void CardsCatalog::sort(const AppConfig& config) {
    namespace pg = cards::pages;
    // Applets and homebrew moved by hand (+ > Move) keep that place: their
    // synthetic ids (0xFF / 0xFE) share the "my order" list with games.
    auto byHand = [this, &config]() {
        const auto& own = config.cards.gamesOrder;
        std::stable_sort(m_entries.begin(), m_entries.end(), [&own](const CardEntry& a, const CardEntry& b) {
            return pg::rank(own, a.app.titleId) < pg::rank(own, b.app.titleId);
        });
    };
    // OmniLaunch-Mod: on System, Homebrew and Media the last one used comes
    // first (as the PS5 media home); never used ones keep their usual order,
    // and anything moved by hand keeps its place.
    auto recentFirst = [this, &config]() {
        std::stable_sort(m_entries.begin(), m_entries.end(), [&config](const CardEntry& a, const CardEntry& b) {
            return config.lastOpenedAt(a.app.titleId) > config.lastOpenedAt(b.app.titleId);
        });
    };
    if (m_page == pg::Prefs::kNintendo || retro::isRetroPage(m_page) ||
        m_page == pg::Prefs::kPsVita || m_page == pg::Prefs::k3ds) {
        recentFirst(); // retro: recent first, then A-Z (as scanned)
        byHand();
        return;
    }
    if (m_page == pg::Prefs::kHomebrew) {
        std::stable_sort(m_entries.begin(), m_entries.end(), [](const CardEntry& a, const CardEntry& b) {
            return lowered(a.app.title) < lowered(b.app.title);
        });
        recentFirst();
        byHand();
        // The Updates tile stays at the end.
        const auto upd = pg::systemId(pg::SystemTile::Updates);
        std::stable_partition(m_entries.begin(), m_entries.end(),
                              [upd](const CardEntry& e) { return e.app.titleId != upd; });
        return;
    }
    if (m_page == pg::Prefs::kGames && !m_libraryMode) {
        // The HOME row is always "recently played"; the sort setting applies
        // to the Game library. The Library tile stays last.
        std::stable_sort(m_entries.begin(), m_entries.end(), [&config](const CardEntry& a, const CardEntry& b) {
            const bool la = a.app.titleId == pg::libraryId(), lb = b.app.titleId == pg::libraryId();
            if (la != lb)
                return lb;
            return config.lastOpenedAt(a.app.titleId) > config.lastOpenedAt(b.app.titleId);
        });
        return;
    }
    // Ties keep last-opened order, so "most played" with no figures yet and
    // equal names stay where the owner expects them.
    auto recent = [&config](const CardEntry& a, const CardEntry& b) {
        return config.lastOpenedAt(a.app.titleId) > config.lastOpenedAt(b.app.titleId);
    };
    std::stable_sort(m_entries.begin(), m_entries.end(), recent);
    // Media keeps its own hand order; Games uses "my order" when chosen.
    const std::vector<std::uint64_t>* own = nullptr;
    if (m_page == pg::Prefs::kMedia)
        own = &config.cards.mediaOrder;
    else if (config.cardsSort == 3)
        own = &config.cards.gamesOrder;
    if (own) {
        std::stable_sort(m_entries.begin(), m_entries.end(), [own](const CardEntry& a, const CardEntry& b) {
            return pg::rank(*own, a.app.titleId) < pg::rank(*own, b.app.titleId);
        });
        // (OmniLaunch-Mod: Music no longer jumps back to the front: the
        // last one used leads, Music only while nothing was used yet.)
    } else if (config.cardsSort == 1) {
        std::stable_sort(m_entries.begin(), m_entries.end(), [](const CardEntry& a, const CardEntry& b) {
            return lowered(a.app.title) < lowered(b.app.title);
        });
    } else if (config.cardsSort == 2) {
        std::stable_sort(m_entries.begin(), m_entries.end(), [&config](const CardEntry& a, const CardEntry& b) {
            return config.playtimeOf(a.app.titleId) > config.playtimeOf(b.app.titleId);
        });
    }
}

int CardsCatalog::indexOf(std::uint64_t titleId) const {
    for (int i = 0; i < count(); ++i)
        if (m_entries[static_cast<std::size_t>(i)].app.titleId == titleId)
            return i;
    return -1;
}

void CardsCatalog::updateViewFlags(std::uint64_t titleId, std::uint32_t flags) {
    for (auto& a : m_all)
        if (a.titleId == titleId)
            a.viewFlags = flags; // kept for the next page rebuild
    const int i = indexOf(titleId);
    if (i >= 0)
        m_entries[static_cast<std::size_t>(i)].app.viewFlags = flags;
}

void CardsCatalog::pumpIcons(nxui::GpuDevice& gpu, nxui::Renderer& ren, nxui::ThreadPool& pool,
                             int first, int last, int keep, int uploadBudget, const std::vector<int>* only) {
    // Upload finished decodes.
    for (auto it = m_pending.begin(); it != m_pending.end();) {
        if (!it->future.valid() ||
            it->future.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
            ++it;
            continue;
        }
        int index = indexOf(it->titleId);
        if (it->cancelled && it->cancelled->load())
            index = -1;
        if (index >= 0) {
            const auto& card = m_entries[static_cast<std::size_t>(index)];
            if (it->iconFile != card.iconFile || it->homebrewPath != card.homebrewPath ||
                it->version != card.version || it->needsDownload != card.needsDownload) index = -1;
        }
        if (index >= 0 && uploadBudget <= 0)
            break; // leave the rest (futures unconsumed) for the next frame
        try { it->future.get(); } catch (...) {}
        if (index >= 0) {
            auto& card = m_entries[static_cast<std::size_t>(index)];
            const auto& d = *it->decoded;
            auto tex = std::make_unique<nxui::Texture>();
            if (!d.rgba.empty() && d.w > 0 && d.h > 0 && tex->loadFromPixels(gpu, ren, d.rgba.data(), d.w, d.h)) {
                // Replaces a snapshot icon shown meanwhile.
                card.icon = std::move(tex);
                card.iconFresh = true;
                if (it->snap && it->snap->rgba)
                    card.iconSnap = it->snap;
            } else {
                // No source any more: a snapshot icon must not stay.
                card.icon.reset();
                card.iconFresh = false;
                card.iconSnap.reset();
                card.iconFailed = true;
            }
            --uploadBudget;
        }
        it = m_pending.erase(it);
    }

    if (m_entries.empty())
        return;
    first = std::max(0, first);
    last = std::min(count() - 1, last);

    // OmniLaunch-Mod: `only` = exactly these cards (the music screen's set):
    // their icons are kept and loaded, the rest may go.
    auto inSet = [only](int i) { return only && std::find(only->begin(), only->end(), i) != only->end(); };
    // Release textures far from the focus.
    for (int i = 0; i < count(); ++i) {
        if (count() <= 48 || (only ? inSet(i) : (i >= first - keep && i <= last + keep)))
            continue;
        auto& card = m_entries[static_cast<std::size_t>(i)];
        if (card.icon) {
            card.icon.reset();
            card.iconFresh = false;
            card.iconSnap.reset();
            card.iconRequested = false;
        }
    }

    const auto active = std::count_if(m_entries.begin(), m_entries.end(),
                                      [](const CardEntry& c) { return bool(c.icon); });
    while (!m_parked.empty() && m_parked.size() + active > 48) m_parked.erase(m_parked.begin());

    // Queue decodes for the visible window. A snapshot icon is still decoded
    // again from its source, and replaced.
    std::vector<int> order;
    if (only) {
        for (int i : *only)
            if (i >= 0 && i < count()) order.push_back(i);
    } else {
        for (int i = first; i <= last; ++i) order.push_back(i);
    }
    for (int i : order) {
        if (m_pending.size() >= 16) break;
        auto& card = m_entries[static_cast<std::size_t>(i)];
        if ((card.icon && card.iconFresh) || card.iconRequested || card.iconFailed)
            continue;
        card.iconRequested = true;
        PendingIcon p;
        p.titleId = card.app.titleId;
        p.iconFile = card.iconFile;
        p.homebrewPath = card.homebrewPath;
        p.version = card.version;
        p.needsDownload = card.needsDownload;
        p.decoded = std::make_shared<IconStreamer::DecodedIcon>();
        p.cancelled = std::make_shared<std::atomic<bool>>(false);
        p.snap = std::make_shared<SnapItem>();
        auto decoded = p.decoded;
        auto snap = p.snap;
        auto cancelled = p.cancelled;
        const std::uint64_t titleId = p.titleId;
        const std::string iconFile = !card.iconFile.empty() ? card.iconFile : std::string();
        const std::string hbPath = card.isHomebrew ? card.homebrewPath : std::string();
        try {
            p.future = pool.submit([decoded, snap, cancelled, titleId, iconFile, hbPath]() {
                if (cancelled->load())
                    return;
                decodeCardIcon(*decoded, titleId, iconFile, hbPath);
                // Pixels kept for the page snapshot, made here off the UI thread.
                if (!decoded->rgba.empty() && decoded->w > 0 && decoded->h > 0 && !cancelled->load())
                    *snap = makeSnapItem(titleId, 0, decoded->rgba.data(), decoded->w, decoded->h, 160); // drawn at most ~155 px
            });
        } catch (...) {
            card.iconRequested = false; // pool shutting down
            continue;
        }
        m_pending.push_back(std::move(p));
    }
}

std::string CardsCatalog::customTileIcon(std::uint64_t titleId) {
    char id[17];
    std::snprintf(id, sizeof(id), "%016llX", static_cast<unsigned long long>(titleId));
    for (const char* ext : {".png", ".jpg", ".jpeg"}) {
        const std::string p = std::string(tileIconDir()) + "/" + id + ext;
        if (FILE* f = std::fopen(p.c_str(), "rb")) {
            std::fclose(f);
            return p;
        }
    }
    return {};
}

void CardsCatalog::clearTileIcon(std::uint64_t titleId) {
    char id[17];
    std::snprintf(id, sizeof(id), "%016llX", static_cast<unsigned long long>(titleId));
    std::error_code ec;
    for (const char* ext : {".png", ".jpg", ".jpeg"})
        std::filesystem::remove(std::string(tileIconDir()) + "/" + id + ext, ec);
}

void CardsCatalog::dropIcon(std::uint64_t titleId) {
    std::erase_if(m_parked, [titleId](const CardEntry& e) { return e.app.titleId == titleId; });
    for (auto& pending : m_pending)
        if (pending.titleId == titleId && pending.cancelled)
            pending.cancelled->store(true);
    for (auto& e : m_entries) {
        if (e.app.titleId != titleId) continue;
        e.icon.reset();
        e.iconSnap.reset();
        e.iconRequested = false;
        e.iconFailed = false;
        e.iconFile.clear(); // differs from the new one: decoded again
    }
}

void CardsCatalog::decodeCardIcon(IconStreamer::DecodedIcon& out, std::uint64_t titleId, const std::string& file,
                                  const std::string& hbPath) {
    // The icon chosen in the menu, for any card: a game, a 3DS / PS Vita /
    // homebrew .nro (those ignored it before).
    std::string iconFile = file;
    if (iconFile.empty()) {
        iconFile = SteamGridDbManager::iconPath(titleId);
        if (FILE* f = std::fopen(iconFile.c_str(), "rb")) std::fclose(f);
        else iconFile.clear();
    }
    if (!iconFile.empty()) {
        // Nintendo page tile: a 256 px PNG from the assets.
        nxui::DecodedImage img = nxui::Texture::decodeFile(iconFile, 256);
        if (img.valid() && img.width != img.height && img.width > 0 && img.height > 0) {
            // Cards are square (OmniLaunch-Mod): a cover or picture of another
            // shape is cropped to its middle square (from the top for a tall box).
            const int side = std::min(img.width, img.height);
            const int ox = (img.width - side) / 2;
            const int oy = img.height > img.width ? (img.height - side) / 6 : 0;
            std::vector<std::uint8_t> sq(static_cast<std::size_t>(side) * side * 4);
            for (int y = 0; y < side; ++y)
                std::memcpy(&sq[static_cast<std::size_t>(y) * side * 4],
                            &img.rgba[(static_cast<std::size_t>(y + oy) * img.width + ox) * 4],
                            static_cast<std::size_t>(side) * 4);
            img.rgba = std::move(sq);
            img.width = img.height = side;
        }
        if (img.valid()) {
            out.rgba = std::move(img.rgba);
            out.w = img.width;
            out.h = img.height;
        }
        return;
    }
#ifdef SWITCHU_MENU
    if (!hbPath.empty()) {
        std::vector<std::uint8_t> bytes = readHomebrewIcon(hbPath);
        if (!bytes.empty()) {
            out = IconStreamer::decodeIconData(bytes);
            return;
        }
    }
#else
    (void)hbPath;
#endif
    out = IconStreamer::decodeIconData(AppListLoader::loadIconData(titleId));
}

int CardsCatalog::adoptSnapshotIcon(nxui::GpuDevice& gpu, nxui::Renderer& ren, const SnapItem& item) {
    const int index = indexOf(item.titleId);
    if (index < 0 || !item.rgba)
        return -1;
    auto& card = m_entries[static_cast<std::size_t>(index)];
    if (card.icon || card.iconFailed)
        return 0; // already shown, or a fresh decode got there first
    auto tex = std::make_unique<nxui::Texture>();
    if (!tex->loadFromPixels(gpu, ren, item.rgba->data(), item.w, item.h))
        return 0;
    card.icon = std::move(tex);
    card.iconFresh = false;
    return 1;
}

void CardsCatalog::releaseAll() {
    // Only teardown/reload calls this; page navigation never joins a worker.
    if (m_fileFuture.valid()) {
        m_fileFuture.wait();
        try { m_fileFuture.get(); } catch (...) {}
    }
    m_fileResult.reset();
    m_rescanQueued = false;
    releaseIcons();
}

void CardsCatalog::releaseIcons() {
    m_parked.clear();
    for (auto& p : m_pending)
        if (p.cancelled)
            p.cancelled->store(true);
    for (auto& p : m_pending)
        if (p.future.valid())
            p.future.wait();
    m_pending.clear();
    for (auto& card : m_entries) {
        card.icon.reset();
        card.iconFresh = false;
        card.iconSnap.reset();
        card.iconRequested = false;
    }
}

} // namespace cards
