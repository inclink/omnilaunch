#include "cards/CardsCatalog.hpp"
#include "cards/RomPlace.hpp"
#include "core/PrismaFolder.hpp"
#include "core/IconPack.hpp"
#include "cards/CardsArt.hpp"
#include "cards/CardsPages.hpp"
#include "core/Config.hpp"
#include "core/DebugLog.hpp"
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
#include <fstream>
#include <nlohmann/json.hpp>
#include <unordered_map>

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

// The programs of the card as the last scan left them (4.1). Reading them again
// takes longer than the first page, so a port kept on the Games page was missing
// from it on every way back, and the row changed under the owner. With this list
// the first page is already whole; the scan only corrects it.
constexpr const char* kProgramList = "sdmc:/config/OmniLaunch/program_list.json";

nlohmann::json programsToJson(const std::vector<HomebrewApp>& list) {
    auto out = nlohmann::json::array();
    for (const auto& hb : list) out.push_back({hb.path, hb.name, hb.author, hb.version});
    return out;
}

std::vector<HomebrewApp> programsFromJson(const nlohmann::json& all, const char* key) {
    std::vector<HomebrewApp> out;
    const auto it = all.find(key);
    if (it == all.end() || !it->is_array()) return out;
    for (const auto& e : *it) {
        if (!e.is_array() || e.size() != 4 || !std::all_of(e.begin(), e.end(), [](const auto& v) { return v.is_string(); })) continue;
        HomebrewApp hb;
        hb.path = e[0].template get<std::string>();
        hb.name = e[1].template get<std::string>();
        hb.author = e[2].template get<std::string>();
        hb.version = e[3].template get<std::string>();
        if (!hb.path.empty()) out.push_back(std::move(hb));
    }
    return out;
}

bool samePrograms(const std::vector<HomebrewApp>& a, const std::vector<HomebrewApp>& b) {
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](const HomebrewApp& x, const HomebrewApp& y) {
        return x.path == y.path && x.name == y.name && x.author == y.author && x.version == y.version;
    });
}
} // namespace

void CardsCatalog::loadProgramList() {
    std::ifstream f(kProgramList, std::ios::binary);
    if (!f) return;
    const auto all = nlohmann::json::parse(f, nullptr, false);
    if (!all.is_object()) return;
    m_files.homebrew = programsFromJson(all, "homebrew");
    m_files.threeDs = programsFromJson(all, "threeDs");
    m_files.psVita = programsFromJson(all, "psVita");
    if (const auto it = all.find("vitaGames"); it != all.end() && it->is_array())
        for (const auto& e : *it) {
            if (!e.is_array() || e.size() != 7 || !std::all_of(e.begin(), e.begin() + 4, [](const auto& v) { return v.is_string(); }) ||
                !e[4].is_boolean() || !e[5].is_boolean() || !e[6].is_number_unsigned()) continue;
            m_files.vitaGames.push_back({e[0].get<std::string>(), e[1].get<std::string>(), e[2].get<std::string>(), e[3].get<std::string>(),
                                         e[4].get<bool>(), e[5].get<bool>(), e[6].get<std::uint64_t>()});
        }
}

// Off the UI thread, written aside and renamed: never half a list.
void CardsCatalog::saveProgramList(nxui::ThreadPool& pool) const {
    nlohmann::json all;
    all["homebrew"] = programsToJson(m_files.homebrew);
    all["threeDs"] = programsToJson(m_files.threeDs);
    all["psVita"] = programsToJson(m_files.psVita);
    all["vitaGames"] = nlohmann::json::array();
    for (const auto& g : m_files.vitaGames)
        all["vitaGames"].push_back({g.titleId, g.title, g.icon, g.file, g.installed, g.licence, g.bytes});
    try {
        (void)pool.submit([text = all.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace)] {
            const std::string part = std::string(kProgramList) + ".tmp";
            {
                std::ofstream f(part, std::ios::binary | std::ios::trunc);
                f << text;
                f.close();
                if (f.fail()) return;
            }
            std::remove(kProgramList);
            std::rename(part.c_str(), kProgramList);
        });
    } catch (...) {} // pool shutting down: the next scan writes it
}

void CardsCatalog::startLoad(AppListLoader& loader, nxui::ThreadPool& pool, const AppConfig& config) {
    // Classic installs its own transform and prefetch choice in onCreate; this
    // frontend wants the raw list and decodes icons lazily per card.
    loader.setPendingTransform({});
    loader.setPrefetchIcons(false);
    loader.startAsync(pool);
    m_loading = true;
    ensureRetroPages();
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
    GridModel model;
    const bool finalized = loader.finalize(model);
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
    // One that moved between the console and a USB drive has another icon: the
    // drive's module draws its mark on it.
    std::vector<std::uint64_t> otherIcon;
    for (const auto& a : apps)
        for (const auto& b : m_all)
            if (a.titleId == b.titleId && a.usbIconMarked != b.usbIconMarked)
                otherIcon.push_back(a.titleId);
    m_all = std::move(apps);
    for (auto id : otherIcon)
        dropIcon(id);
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
            // 3.8: the ROMs that LocalSend left with the other files, to their pages.
            romplace::sweepOnce(prisma::kDownloads, "sdmc:/config/OmniLaunch/roms_sorted.txt");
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
            result->vitaGames = vita::scan();
            if (std::filesystem::exists(pages::kTikTokNro, ec)) result->tiktok = pages::kTikTokNro;
            result->browser = home::installedBrowserPath();
            if (result->browser.empty()) result->browserDest = home::browserDownloadPath();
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
    bool changed = false, programs = false;
    try {
        m_fileFuture.get();
        // A rescan requested during this read supersedes it (e.g. install).
        if (!m_rescanQueued) {
            programs = !samePrograms(m_files.homebrew, m_fileResult->homebrew) || !samePrograms(m_files.threeDs, m_fileResult->threeDs) ||
                       !samePrograms(m_files.psVita, m_fileResult->psVita) || m_files.vitaGames != m_fileResult->vitaGames;
            m_files = std::move(*m_fileResult);
            changed = true;
        }
    } catch (...) {}
    if (programs) saveProgramList(pool);
    m_fileResult.reset();
    if (changed) {
        for (const auto& [page, list] : m_files.roms)
            for (const auto& rom : list)
                retro::rememberRom(retro::romId(rom.path), rom.path);
        publishRetroPages();
    }
    // Any page can have a program on it (+ > Move to tab): Games as well. Media
    // and the consoles also show files that the list above does not hold.
    if (changed && m_page != pages::Prefs::kNintendo &&
        (programs || m_page == pages::Prefs::kMedia || m_page == pages::Prefs::k3ds || retro::isRetroPage(m_page)))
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
            if (retro::isRetroPage(p) || p == retro::k3dsPage)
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
    vitaAvailable = vitaAvailable || !m_files.vitaGames.empty();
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
    // Its own .nro files, and anything moved here by hand: a port from the
    // Homebrew list counts too (it did not, so the tab never showed for it).
    bool threeDsAvailable = retro::available(pg::Prefs::k3ds); // game files (5.4), or Toronja Loader
    for (const auto* list : {&m_files.threeDs, &m_files.homebrew, &m_files.psVita}) {
        for (const auto& hb : *list) {
            const int moved = config.cards.movedPage(pg::homebrewId(hb.path));
            if (moved == pg::Prefs::k3ds || (moved < 0 && list == &m_files.threeDs)) {
                threeDsAvailable = true;
                break;
            }
        }
        if (threeDsAvailable)
            break;
    }
    threeDsAvailable = threeDsAvailable ||
        std::any_of(m_all.begin(), m_all.end(), [&config](const AppEntry& app) {
            return config.cards.movedPage(app.titleId) == pg::Prefs::k3ds;
        });
    pg::setOptionalPageAvailable(pg::Prefs::kPsVita, vitaAvailable);
    pg::setOptionalPageAvailable(pg::Prefs::k3ds, threeDsAvailable);
}

void CardsCatalog::noteInstalled(std::uint64_t titleId) {
    if (titleId == pages::homebrewId(pages::kTikTokNro)) m_files.tiktok = pages::kTikTokNro;
    if (titleId == pages::homebrewId(home::kBrowserNro)) m_files.browser = m_files.browserDest;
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
    m_page = page;
    {
        std::vector<int> moved;
        for (const auto& m : config.cards.pageMoves)
            if (const int p = config.cards.pageOfMove(m); p >= 0 && retro::isRetroPage(p))
                moved.push_back(p);
        retro::setMovedPages(moved);
    }
    auto& i18n = nxui::I18n::instance();
    // The kinds of card a page is made of. Their own icons are looked for on
    // the pool, only for cards on screen (decodeCardIcon): nothing here
    // touches the SD card, however many games the page has.
    auto titleCard = [&](const AppEntry& a) {
        CardEntry c;
        c.app = a;
        c.app.title = config.customTitle(a.titleId, a.title);
        m_entries.push_back(std::move(c));
    };
    auto fileCard = [&](std::uint64_t id, const std::string& title) -> CardEntry& {
        CardEntry c;
        c.app.titleId = id;
        c.app.title = config.customTitle(id, title);
        c.app.englishTitle = title;
        c.app.kind = GridEntryKind::Application;
        c.app.userRequired = false;
        m_entries.push_back(std::move(c));
        return m_entries.back();
    };
    auto tileCard = [&](pg::SystemTile tile, const std::string& title, const std::string& icon) {
        CardEntry& c = fileCard(pg::systemId(tile), title);
        c.system = true;
        if (!icon.empty()) {
            const std::string ours = m_assetsRoot + "/icons/" + icon;
            c.iconFile = iconpack::resolve(icon, ours);
            c.customIcon = c.iconFile == ours; // ours are whole tiles; a pack's are drawings, with air around
        }
    };
    [[maybe_unused]] auto homebrewCard = [&](const HomebrewApp& hb) {
        CardEntry& c = fileCard(pg::homebrewId(hb.path),
                                hb.name.empty() ? std::filesystem::path(hb.path).stem().string() : hb.name);
        c.isHomebrew = true;
        c.homebrewPath = hb.path;
        c.author = hb.author;
        c.version = hb.version;
    };
    // Every homebrew that is here: moved by hand (+ > Move to tab), or not
    // moved and from a list whose own place this is.
    [[maybe_unused]] auto homebrewHere = [&](auto&& ownPlace) {
#ifdef SWITCHU_MENU
        for (const auto* list : {&m_files.homebrew, &m_files.threeDs, &m_files.psVita})
            for (const HomebrewApp& hb : *list) {
                const int moved = config.cards.movedPage(pg::homebrewId(hb.path));
                if (moved == page || (moved < 0 && ownPlace(*list, hb)))
                    homebrewCard(hb);
            }
#endif
    };
    auto titlesHere = [&](auto&& ownPlace) {
        for (const auto& a : m_all) {
            const int moved = config.cards.movedPage(a.titleId);
            if (moved == page || (moved < 0 && ownPlace(a)))
                titleCard(a);
        }
    };
    // The ROMs of a system.
    const auto romsHere = [&](const retro::System& sys) {
        const std::string icon = iconpack::resolve(sys.icon, m_assetsRoot + "/icons/" + sys.icon);
        for (const auto& [p, list] : m_files.roms) {
            if (p != page) continue;
            m_entries.reserve(m_entries.size() + list.size() + 64);
            for (const auto& rom : list) {
                CardEntry& c = fileCard(retro::romId(rom.path), rom.title);
                c.isRom = true;
                c.romPage = page;
                c.romPath = rom.path;
                c.iconFile = icon; // until it has a picture of its own
                c.author = sys.name;
            }
        }
    };
    const auto vitaTitle = [](const AppEntry& a) { return pg::isForwarderId(a.titleId) && isPsVitaTitle(a); };
    using List = std::vector<HomebrewApp>;

    if (page == pg::Prefs::kNintendo) {
        struct Tile { pg::SystemTile id; const char* key; const char* fallback; const char* icon; };
        static const Tile kTiles[] = {
            {pg::SystemTile::Controllers, "cards.tile_controllers", "Controllers", "controller.png"},
            {pg::SystemTile::MiiEditor, "cards.tile_mii", "Mii Maker", "mii_editor.png"},
            {pg::SystemTile::Internet, "cards.tile_internet", "Internet", "network.png"},
            {pg::SystemTile::Users, "cards.tile_users", "Users", "users.png"},
            {pg::SystemTile::Activity, "cards.tile_activity", "Activity", "activity.png"},
            {pg::SystemTile::Receive, "cards.tile_receive", "Receive files", "receive.png"},
            {pg::SystemTile::Guide, "cards.guide", "Guide", "guide.png"},
        };
        if (config.cards.pageHidden(pg::Prefs::kMedia)) // its own tab is not shown
            tileCard(pg::SystemTile::Album, i18n.tr("cards.tile_album", "Album"), "album.png");
        for (const auto& t : kTiles)
            tileCard(t.id, i18n.tr(t.key, t.fallback), t.icon);
    } else if (page == pg::Prefs::kPsVita) {
        titlesHere(vitaTitle);
#ifdef SWITCHU_MENU
        // Those of Vista's folders; not twice, if Vista gave one an icon of its own.
        const auto own = m_files.vitaGames.empty() ? std::vector<vita::Shortcut>{} : vita::shortcuts(vistaIcon());
        for (const auto& g : m_files.vitaGames) {
            const bool there = std::any_of(own.begin(), own.end(), [&](const vita::Shortcut& s) {
                return s.game == g.titleId && std::any_of(m_all.begin(), m_all.end(), [&s](const AppEntry& a) { return a.titleId == s.icon; });
            });
            if (there && g.installed) continue;
            CardEntry& c = fileCard(g.id(), g.title);
            c.isVita = true;
            c.vita = g;
            c.iconFile = g.icon.empty() ? iconpack::resolve("consoles/psvita.png", m_assetsRoot + "/icons/consoles/psvita.png") : g.icon;
        }
#endif
        homebrewHere([this](const List& list, const HomebrewApp& hb) {
            return &list == &m_files.psVita || (&list == &m_files.homebrew && pg::isPsVitaName(hb.name));
        });
    } else if (page == pg::Prefs::k3ds) {
        romsHere(*retro::byPage(page));
        titlesHere([](const AppEntry&) { return false; });
        homebrewHere([this](const List& list, const HomebrewApp& hb) {
            return &list == &m_files.threeDs || (&list == &m_files.homebrew && retro::portPage(hb.path) == pg::Prefs::k3ds);
        });
    } else if (const retro::System* sys = retro::isRetroPage(page) ? retro::byPage(page) : nullptr) {
        // A retro system: its ROMs, then its ports and emulators (homebrew).
        romsHere(*sys);
        homebrewHere([this, page](const List& list, const HomebrewApp& hb) {
            return &list == &m_files.homebrew && retro::portPage(hb.path) == page;
        });
        titlesHere([](const AppEntry&) { return false; });
    } else if (page == pg::Prefs::kHomebrew) {
        homebrewHere([this](const List& list, const HomebrewApp& hb) {
            return &list == &m_files.homebrew && !pg::isPsVitaName(hb.name);
        });
        // Homebrew installed as a title (NSP forwarders) lives here too, not
        // among the games. It still launches as an application. The Vita ones
        // have their own tab.
        titlesHere([&](const AppEntry& a) {
            return pg::isForwarderId(a.titleId) && !config.cards.isMedia(a.titleId) && !isPsVitaTitle(a);
        });
        // Updates for the homebrew above (was in the "..." menu).
        tileCard(pg::SystemTile::Updates, i18n.tr("cards.menu_updates", "Updates"), "updates.png");
    } else {
        const bool media = page == pg::Prefs::kMedia;
        if (media) {
            // Captures and videos, the local music player and Live TV (opens an
            // IPTV player homebrew).
            tileCard(pg::SystemTile::Album, i18n.tr("cards.tile_album", "Album"), "album.png");
            tileCard(pg::SystemTile::Music, i18n.tr("cards.menu_music", "Music"), "music_player.png");
            tileCard(pg::SystemTile::LiveTv, i18n.tr("cards.tile_tv", "Live TV"), "tv.png");
        }
        titlesHere([&](const AppEntry& a) {
            // Forwarders are on the Homebrew page, not among the games.
            return config.cards.isMedia(a.titleId) == media && (media || !pg::isForwarderId(a.titleId));
        });
        homebrewHere([](const List&, const HomebrewApp&) { return false; });
        if (media) {
            // The BrowseNX browser, fetched on first use (as CardsNX). The card
            // keeps one stable id before and after the download; A downloads it
            // (progress dialog), then opens it.
            CardEntry& c = fileCard(pg::homebrewId(home::kBrowserNro), i18n.tr("cards.tile_browser", "Browser"));
            c.isHomebrew = true;
            // Always Prisma's own tile (4.7): the program's picture is of another style.
            c.iconFile = m_assetsRoot + "/icons/cards/browser.png";
            if (!m_files.browser.empty()) {
                c.homebrewPath = m_files.browser;
                c.author = "ad3333m";
            } else {
                c.needsDownload = true;
                c.homebrewPath = m_files.browserDest;
                c.downloadUrl = home::kBrowserUrl;
                c.author = i18n.tr("cards.download_from_github", "Download from GitHub");
            }
        }
    }

    // One rule for every page, present and future (OmniLaunch-Mod): the row
    // shows the last ones used and, past the limit, a Library tile that opens
    // them all in the grid. Only the System page is fixed tiles.
    m_onlyInLibrary.clear();
    if (page != pg::Prefs::kNintendo) {
        sort(config);
        m_libraryTotal = static_cast<int>(std::count_if(m_entries.begin(), m_entries.end(),
                                                        [](const CardEntry& c) { return !c.system; }));
        const bool games = page == pg::Prefs::kGames;
        if (m_libraryMode) {
            std::erase_if(m_entries, [](const CardEntry& c) { return c.system; });
        } else if (m_libraryTotal > (games ? 0 : pg::kRecentGames)) { // Games always ends in it
            int n = 0;
            std::erase_if(m_entries, [&](const CardEntry& c) {
                if (c.system || ++n <= pg::kRecentGames) return false;
                m_onlyInLibrary.insert(c.app.titleId);
                return true;
            });
            tileCard(pg::SystemTile::Library, games ? i18n.tr("cards.library", "Game library")
                                                    : i18n.tr("cards.library_full", "Full library"), {});
        }
    }
    if (m_incoming != 0) {
        if (std::any_of(m_all.begin(), m_all.end(), [this](const AppEntry& a) { return a.titleId == m_incoming; })) {
            // The console has it: its own card, which starts with the picture
            // that came, so nothing blinks while it reads its own.
            for (auto& o : m_parked)
                if (o.app.titleId == m_incoming) {
                    o.iconFile.clear();
                    o.iconFresh = false;
                }
            m_incoming = 0;
        } else if (page == pg::Prefs::kGames && !m_libraryMode) {
            fileCard(m_incoming, m_incomingTitle).iconFile = m_incomingIcon;
            std::rotate(m_entries.begin(), m_entries.end() - 1, m_entries.end());
        }
    }
    // Icons already decoded go back on the cards that stay. A decode still
    // pending keeps its request flag, so it is not queued twice.
    for (auto& c : m_entries) {
        if (c.system && c.app.titleId != pg::libraryId()) {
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
                c.iconFailed = o.iconFailed;
                break;
            }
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

namespace {
std::string lowered(const std::string& s) {
    std::string out(s);
    for (auto& ch : out)
        if (ch >= 'A' && ch <= 'Z')
            ch = static_cast<char>(ch - 'A' + 'a');
    return out;
}
} // namespace

std::uint64_t CardsCatalog::vistaIcon() const {
    std::uint64_t named = 0;
    for (const auto& a : m_all) {
        if (a.titleId == vita::kVistaTitle) return a.titleId;
        const auto isIt = [](const std::string& t) { return t.size() == 5 && lowered(t) == "vista"; };
        if ((a.titleId >> 56) == 0x05 && (isIt(a.title) || isIt(a.englishTitle))) named = a.titleId; // made with sphaira
    }
    return named;
}

std::vector<std::uint64_t> CardsCatalog::pageIds() const {
    std::vector<std::uint64_t> ids;
    ids.reserve(m_entries.size());
    for (const auto& e : m_entries)
        ids.push_back(e.app.titleId);
    return ids;
}

bool CardsCatalog::findFile(const std::string& path, FileCard& out) const {
    const auto same = [&path](const std::string& other) {
        return path.size() == other.size() && std::equal(path.begin(), path.end(), other.begin(), [](char a, char b) {
            return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b)); });
    };
    for (const auto& [page, list] : m_files.roms)
        for (const auto& rom : list)
            if (same(rom.path)) {
                out = {retro::romId(rom.path), rom.path, rom.title, page};
                return true;
            }
    for (const auto* list : {&m_files.homebrew, &m_files.threeDs, &m_files.psVita})
        for (const HomebrewApp& hb : *list)
            if (same(hb.path)) {
                out = {pages::homebrewId(hb.path), hb.path, hb.name, -1};
                return true;
            }
    return false;
}

void CardsCatalog::swapEntries(int i, int j) {
    if (i < 0 || j < 0 || i >= count() || j >= count() || i == j)
        return;
    std::swap(m_entries[static_cast<std::size_t>(i)], m_entries[static_cast<std::size_t>(j)]);
}


void CardsCatalog::sort(const AppConfig& config) {
    namespace pg = cards::pages;
    if (m_page == pg::Prefs::kNintendo)
        return; // fixed tiles
    const bool games = m_page == pg::Prefs::kGames, media = m_page == pg::Prefs::kMedia;
    // The library of any page follows the order chosen with Y. A row is
    // "last used first"; on the pages other than Games, what was moved by
    // hand (+ > Move) keeps its place.
    const int mode = m_libraryMode ? config.cardsSort : 0;
    const bool byHand = m_libraryMode ? mode == 3 : !games;
    // Files come in no meaningful order: equal ones go A-Z.
    const bool titleTies = !games && !media;

    // Everything compared is looked up once per card, not per comparison: a
    // page can have thousands.
    std::unordered_map<std::uint64_t, std::uint64_t> opened(config.lastOpened.begin(), config.lastOpened.end());
    std::unordered_map<std::uint64_t, std::size_t> hand;
    if (byHand) {
        const auto& own = media ? config.cards.mediaOrder : config.cards.gamesOrder;
        for (std::size_t i = 0; i < own.size(); ++i) hand.emplace(own[i], i);
    }
    struct Key {
        int group = 0; // tiles that stay at the end: Updates, then Library
        std::size_t hand = 0;
        std::uint64_t played = 0, opened = 0;
        std::string title;
        std::size_t at = 0;
    };
    std::vector<Key> keys(m_entries.size());
    for (std::size_t i = 0; i < keys.size(); ++i) {
        const auto& app = m_entries[i].app;
        Key& k = keys[i];
        k.at = i;
        k.group = app.titleId == pg::libraryId() ? 2 : app.titleId == pg::systemId(pg::SystemTile::Updates) ? 1 : 0;
        if (byHand) {
            const auto it = hand.find(app.titleId);
            k.hand = it == hand.end() ? hand.size() : it->second;
        }
        if (mode == 2) k.played = static_cast<std::uint64_t>(config.playtimeOf(app.titleId));
        if (const auto it = opened.find(app.titleId); it != opened.end()) k.opened = it->second;
        if (mode == 1 || titleTies) k.title = lowered(app.title);
    }
    std::sort(keys.begin(), keys.end(), [mode, titleTies](const Key& a, const Key& b) {
        if (a.group != b.group) return a.group < b.group;
        if (a.hand != b.hand) return a.hand < b.hand;
        if (a.played != b.played) return a.played > b.played;
        if (mode == 1)
            if (const int c = a.title.compare(b.title)) return c < 0;
        if (a.opened != b.opened) return a.opened > b.opened;
        if (titleTies)
            if (const int c = a.title.compare(b.title)) return c < 0;
        return a.at < b.at;
    });
    std::vector<CardEntry> sorted;
    sorted.reserve(m_entries.size());
    for (const Key& k : keys) sorted.push_back(std::move(m_entries[k.at]));
    m_entries = std::move(sorted);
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
            } else if (!d.rgba.empty() && (nxui::isResourcePressure(tex->lastLoadStatus()))) {
                // The picture is fine, there was no room for it: again in a
                // moment. Marked as failed, it stayed empty until the menu
                // was opened again.
                card.iconRequested = false;
                m_iconPause = 45;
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
    if (m_iconPause > 0) {
        --m_iconPause;
        return;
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

void CardsCatalog::refreshIcon(std::uint64_t titleId) {
    for (auto& pending : m_pending)
        if (pending.titleId == titleId && pending.cancelled)
            pending.cancelled->store(true);
    for (auto* list : {&m_entries, &m_parked})
        for (auto& e : *list)
            if (e.app.titleId == titleId)
                e.iconFresh = e.iconRequested = e.iconFailed = false;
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

namespace {
// Every picture fills its tile (2.6). Empty edges are cut off first: many icons
// of the community come with a see-through border and looked smaller than the
// rest. Then the middle square is taken (from the top for a tall box).
void fillTile(nxui::DecodedImage& img) {
    const int w = img.width, h = img.height;
    int x0 = w, y0 = h, x1 = -1, y1 = -1;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if (img.rgba[(static_cast<std::size_t>(y) * w + x) * 4 + 3] > 24) {
                x0 = std::min(x0, x); x1 = std::max(x1, x);
                y0 = std::min(y0, y); y1 = std::max(y1, y);
            }
    if (x1 < x0 || y1 < y0) return; // nothing in it
    int bw = x1 - x0 + 1, bh = y1 - y0 + 1;
    if (bw < w / 3 || bh < h / 3) { x0 = y0 = 0; bw = w; bh = h; } // a small drawing: as it is
    const int side = std::min(bw, bh);
    if (side == w && side == h) return;
    const int ox = x0 + (bw - side) / 2, oy = y0 + (bh > bw ? (bh - side) / 6 : 0);
    std::vector<std::uint8_t> sq(static_cast<std::size_t>(side) * side * 4);
    for (int y = 0; y < side; ++y)
        std::memcpy(&sq[static_cast<std::size_t>(y) * side * 4], &img.rgba[(static_cast<std::size_t>(y + oy) * w + ox) * 4],
                    static_cast<std::size_t>(side) * 4);
    img.rgba = std::move(sq);
    img.width = img.height = side;
}
} // namespace

void CardsCatalog::decodeCardIcon(IconStreamer::DecodedIcon& out, std::uint64_t titleId, const std::string& file,
                                  const std::string& hbPath) {
    // The card's own icon, whatever its tab: from the SD card, chosen on the
    // internet, or a ROM's cover. Otherwise `file` (the console of a ROM, a
    // tile's drawing), or the one inside the homebrew or the title.
    std::string iconFile = customTileIcon(titleId);
    if (iconFile.empty()) {
        iconFile = SteamGridDbManager::iconPath(titleId);
        if (FILE* f = std::fopen(iconFile.c_str(), "rb")) std::fclose(f);
        else iconFile = retro::isRomId(titleId) ? CardsArt::coverPath(titleId) : std::string();
    }
    if (iconFile.empty())
        iconFile = file;
    if (!iconFile.empty()) {
        // Nintendo page tile: a 256 px PNG from the assets.
        nxui::DecodedImage img = nxui::Texture::decodeFile(iconFile, 256);
        // A drawing of the menu keeps its air; a picture fills the tile.
        if (img.valid() && img.width > 0 && img.height > 0 && (iconFile != file || img.width != img.height))
            fillTile(img);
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
