#pragma once
#include <algorithm>
// Cards view of the HomeCore catalogue (HomeNX D1a). The title list comes from
// the Core's AppListLoader; this frontend keeps only its own ordering and the
// GPU icon textures of the cards near the focus. Those textures belong to the
// frontend and are released in onDestroy (audit §6.1 rule 3).

#include "cards/CardsSnapshot.hpp"
#include "core/GridModel.hpp"
#include "launcher/IconStreamer.hpp"
#include "home/AppFetch.hpp"
#include "homebrew/HomebrewStore.hpp"
#include "cards/RetroSystems.hpp"
#include <nxui/core/Texture.hpp>
#include <cstdint>
#include <future>
#include <memory>
#include <string>
#include <tuple>
#include <unordered_set>
#include "core/VitaGames.hpp"
#include <vector>

struct AppConfig;
class AppListLoader;
namespace nxui { class GpuDevice; class Renderer; class ThreadPool; }

namespace cards {

struct CardEntry {
    AppEntry app;
    std::unique_ptr<nxui::Texture> icon;
    bool iconRequested = false;
    bool iconFailed = false;
    // false while `icon` comes from the page snapshot (CardsSnapshot) and the
    // decode from its source is still pending. `iconSnap` holds the pixels of
    // the fresh decode, for the next snapshot.
    bool iconFresh = false;
    std::shared_ptr<const SnapItem> iconSnap;
    // Nintendo page tile (cards::pages::SystemTile): icon from the assets,
    // opened through AppletLauncher, no play data (HomeNX E1).
    bool system = false;
    std::string iconFile;
    bool customIcon = false; // OmniLaunch-Mod: a whole picture, drawn edge to edge
    // Homebrew NRO (Part F): path to .nro on SD card.
    bool isHomebrew = false;
    bool needsDownload = false;
    std::string downloadUrl;
    std::string homebrewPath;
    std::string author;
    std::string version;
    // OmniLaunch-Mod: a ROM of a retro system page (opened with its core).
    bool isRom = false;
    int romPage = -1;
    std::string romPath;
    // 4.2: a PS Vita game, opened (or installed) with Vista.
    bool isVita = false;
    vita::Game vita;
};

class CardsCatalog {
public:
    /// Starts an asynchronous catalogue fetch on the Core loader.
    void startLoad(AppListLoader& loader, nxui::ThreadPool& pool, const AppConfig& config);
    /// Main thread. Adopts a finished fetch, ordered by config.cardsSort.
    /// Returns true when the list was replaced.
    bool poll(AppListLoader& loader, const AppConfig& config);
    /// Orders the cards: a library by config.cardsSort (0 last opened, 1 title
    /// A-Z, 2 most played, 3 my order), a row by last use. Nintendo is fixed.
    /// Icon textures and pending decodes follow by title id.
    void sort(const AppConfig& config);
    bool loading() const { return m_loading; }

    /// Pages (HomeNX E1). Rebuilds the visible cards for `page` from the last
    /// loaded catalogue; up to 48 icons leaving the page stay parked by ID.
    void setPage(int page, const AppConfig& config);
    void refreshPageFiles(nxui::ThreadPool& pool, const AppConfig& config);
    bool pollPageFiles(nxui::ThreadPool& pool, const AppConfig& config);
    void noteInstalled(std::uint64_t titleId);
    int page() const { return m_page; }
    /// The page as its full library (true) or as the PS5 row of the last ones
    /// used, ending in the Library tile past the limit (false, the default).
    /// The same on every page. Takes effect on the next setPage/rebuild.
    void setLibraryMode(bool on) { m_libraryMode = on; }
    bool libraryMode() const { return m_libraryMode; }
    /// Cards in the page's library, known after its last build.
    int libraryTotal() const { return m_libraryTotal; }
    /// On this page, but past the row: the library has it.
    bool onlyInLibrary(std::uint64_t titleId) const { return m_onlyInLibrary.count(titleId) != 0; }
    /// Rebuilds the current page (after a rename or a move to/from Media).
    void rebuild(const AppConfig& config) { setPage(m_page, config); }
    /// A ROM or homebrew of the last scan by its path, however its letters are
    /// written. `romPage` is -1 for a homebrew.
    struct FileCard { std::uint64_t id = 0; std::string path, title; int romPage = -1; };
    bool findFile(const std::string& path, FileCard& out) const;
    /// Every ROM of the last scan: id, title and path.
    std::vector<std::tuple<std::uint64_t, std::string, std::string>> romList() const {
        std::vector<std::tuple<std::uint64_t, std::string, std::string>> out;
        for (const auto& [page, list] : m_files.roms)
            for (const auto& r : list) out.emplace_back(retro::romId(r.path), r.title, r.path);
        return out;
    }
    /// Every homebrew of the last scan: name and path.
    std::vector<std::pair<std::string, std::string>> programList() const {
        std::vector<std::pair<std::string, std::string>> out;
        for (const auto* list : {&m_files.homebrew, &m_files.threeDs})
            for (const auto& h : *list)
                if (std::none_of(out.begin(), out.end(), [&](const auto& o) { return o.second == h.path; }))
                    out.emplace_back(h.name.empty() ? h.path : h.name, h.path);
        return out;
    }
    /// One of them deleted from the SD card leaves its page now.
    void forgetProgram(const std::string& path) {
        for (auto* list : {&m_files.homebrew, &m_files.threeDs, &m_files.psVita})
            std::erase_if(*list, [&](const HomebrewApp& h) { return h.path == path; });
    }
    /// The icon that Vista runs from, among the installed titles; 0: there is none.
    std::uint64_t vistaIcon() const;
    bool hasVitaGames() const { return !m_files.vitaGames.empty(); }
    /// What was left of an installed PS Vita game's package is no longer there.
    void forgetVitaFile(const std::string& file) {
        for (auto& g : m_files.vitaGames)
            if (g.file == file) { g.file.clear(); g.bytes = 0; }
    }
    bool scanningFiles() const { return m_fileFuture.valid(); }
    /// The retro pages with games from the last run, read once (OmniLaunch-Mod):
    /// needed before the first page is chosen, so a ROM's page can be reopened.
    void ensureRetroPages() {
        if (!m_retroPagesLoaded) {
            m_retroPagesLoaded = true;
            loadRetroPages();
            loadProgramList();
        }
    }
    /// OmniLaunch-Mod: the owner's icon for a System / Media tile, or "".
    static std::string customTileIcon(std::uint64_t titleId);
    /// Folder those icons live in.
    static const char* tileIconDir() { return "sdmc:/config/OmniLaunch/tile_icons"; }
    /// Deletes the owner's icon of a card from that folder.
    static void clearTileIcon(std::uint64_t titleId);
    /// Forgets the decoded icon of `titleId` so the next rebuild decodes it again.
    void dropIcon(std::uint64_t titleId);
    /// Decodes it again too, but what shows now stays until the new one is ready.
    void refreshIcon(std::uint64_t titleId);
    /// A ROM deleted from the SD card leaves its page now (OmniLaunch-Mod).
    void forgetRom(const std::string& path) {
        for (auto& [page, list] : m_files.roms)
            list.erase(std::remove_if(list.begin(), list.end(), [&](const retro::Rom& r) { return r.path == path; }),
                       list.end());
    }
    /// A game that is still arriving from another console: first in the row,
    /// with the picture that came with it, until the console lists it. 0 = none.
    void setIncoming(std::uint64_t titleId, std::string title, std::string icon) {
        m_incoming = titleId;
        m_incomingTitle = std::move(title);
        m_incomingIcon = std::move(icon);
    }
    std::uint64_t incoming() const { return m_incoming; }
    /// Where the Nintendo page finds its tile icons.
    void setAssetsRoot(std::string root) { m_assetsRoot = std::move(root); }
    /// Move mode (HomeNX E2): swaps cards i and j on the current page.
    void swapEntries(int i, int j);
    /// Title ids of the current page in their shown order.
    std::vector<std::uint64_t> pageIds() const;
    /// Number of installed titles on Games + Media (About section).
    int installedCount() const { return static_cast<int>(m_all.size()); }
    /// Every installed title (all pages), loader order.
    const std::vector<AppEntry>& all() const { return m_all; }

    int count() const { return static_cast<int>(m_entries.size()); }
    CardEntry& at(int i) { return m_entries[static_cast<std::size_t>(i)]; }
    const CardEntry& at(int i) const { return m_entries[static_cast<std::size_t>(i)]; }
    int indexOf(std::uint64_t titleId) const;
    /// The icon of a card that just left the page, while it is still kept
    /// (CardsUsbGames draws it going out); null once it is gone.
    const nxui::Texture* parkedIcon(std::uint64_t titleId) const {
        for (const auto& e : m_parked)
            if (e.app.titleId == titleId) return e.icon.get();
        return nullptr;
    }
    void updateViewFlags(std::uint64_t titleId, std::uint32_t flags);

    /// Queues icon decodes on the pool for cards in [first, last] and uploads
    /// finished ones (main thread, at most `uploadBudget` per call). Textures
    /// outside [first - keep, last + keep] are released.
    void pumpIcons(nxui::GpuDevice& gpu, nxui::Renderer& ren, nxui::ThreadPool& pool,
                   int first, int last, int keep, int uploadBudget, const std::vector<int>* only = nullptr);

    /// Shows a snapshot icon on its card until the fresh decode replaces it.
    /// Returns -1 while the title is not on the current page, 1 when a texture
    /// was uploaded, 0 when nothing was needed.
    int adoptSnapshotIcon(nxui::GpuDevice& gpu, nxui::Renderer& ren, const SnapItem& item);

    /// Stops pending decodes and drops every texture (onDestroy).
    void releaseAll();
    static void decodeCardIcon(IconStreamer::DecodedIcon& out, std::uint64_t titleId, const std::string& iconFile,
                               const std::string& hbPath);

private:
    struct PendingIcon {
        std::uint64_t titleId = 0;
        std::string iconFile, homebrewPath, version;
        bool needsDownload = false;
        std::shared_ptr<IconStreamer::DecodedIcon> decoded;
        std::shared_ptr<std::atomic<bool>> cancelled;
        std::shared_ptr<SnapItem> snap;
        std::future<void> future;
    };
    void releaseIcons();

    std::uint64_t m_incoming = 0;
    std::string m_incomingTitle, m_incomingIcon;
    bool m_libraryMode = false;
    int m_libraryTotal = 0;
    std::unordered_set<std::uint64_t> m_onlyInLibrary;
    std::vector<AppEntry> m_all;        // every installed title, loader order
    std::vector<CardEntry> m_entries;   // the current page
    std::vector<PendingIcon> m_pending;
    std::vector<CardEntry> m_parked; // bounded, oldest first; render-thread owned
    struct PageFiles {
        std::vector<HomebrewApp> homebrew;
        std::vector<HomebrewApp> psVita;
        std::vector<HomebrewApp> threeDs;
        std::vector<vita::Game> vitaGames;
        std::string tiktok, browser;
        std::string browserDest = home::kBrowserNro; // where it is downloaded
        std::vector<std::pair<int, std::vector<retro::Rom>>> roms; // per retro page
    };
    void publishRetroPages();
    void publishOptionalPages(const AppConfig& config);
    void loadRetroPages();
    void loadProgramList();
    void saveProgramList(nxui::ThreadPool& pool) const;
    bool m_retroPagesLoaded = false;
    int m_iconPause = 0; // frames without asking for icons: the last one did not fit
    std::vector<int> m_retroPagesSaved;
    PageFiles m_files;
    std::shared_ptr<PageFiles> m_fileResult;
    std::future<void> m_fileFuture;
    bool m_rescanQueued = false;
    bool m_loading = false;
    int m_page = 0;
    std::string m_assetsRoot;
};

} // namespace cards
