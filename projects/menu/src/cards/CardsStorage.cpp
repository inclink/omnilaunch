// Settings > Storage (4.5; it was a window behind a row, 1.x): what the games,
// the ROMs, the homebrew and the captures take, one or many at a time to be
// moved or deleted. It is the page itself, in the place of the rows
// (CardsSheet::Panel). The daemon moves the games (cart_install.cpp there: the
// copy is read back before the old one goes); ns deletes them, one after
// another (CardsHomeDelete.cpp); the files go on a worker (FileSweep).

#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsArt.hpp"
#include "cards/CardsPages.hpp"
#include "core/ButtonGlyph.hpp"
#include "core/DebugLog.hpp"
#include "home/HomeCore.hpp"
#include "widgets/OverlayDialog.hpp"
#include "widgets/ProgressDialog.hpp"
#include <nxui/Application.hpp>
#include <nxui/core/I18n.hpp>
#include <nxui/core/ThreadPool.hpp>
#ifdef SWITCHU_MENU
#include "core/NsService.hpp"
#include <switchu/sd_commit.hpp>
#include <switchu/title_footprint.hpp>
#include <switch.h>
#endif
#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <mutex>
#include <set>
#include <sys/stat.h>

namespace cards {

#ifdef SWITCHU_MENU

std::vector<std::string> romFiles(const std::string& rom); // CardsSendGame.cpp

namespace {
constexpr const char* kAlbumDir = "sdmc:/Nintendo/Album";
constexpr float kPlaceH = 80.f, kTabsY = 96.f, kListY = 146.f, kRowH = 58.f, kStep = 65.f;
constexpr int kRows = 6;
constexpr int kTabs = 4; // games, ROMs, homebrew, captures
constexpr float kMarkW = 46.f; // the circle at the left of a row

std::string sizeText(long long b) {
    char text[32];
    if (b >= 1ll << 30) std::snprintf(text, sizeof(text), "%.1f GB", static_cast<double>(b) / (1ll << 30));
    else if (b >= 1ll << 20) std::snprintf(text, sizeof(text), "%.0f MB", static_cast<double>(b) / (1ll << 20));
    else std::snprintf(text, sizeof(text), "%.0f KB", std::max(1.0, static_cast<double>(b) / 1024.0));
    return text;
}

long long fileSize(const std::string& path) {
    struct stat st{};
    return stat(path.c_str(), &st) == 0 ? static_cast<long long>(st.st_size) : 0;
}

long long folderSize(const std::string& dir, const std::atomic<bool>& stop) {
    long long sum = 0;
    std::error_code ec;
    for (std::filesystem::recursive_directory_iterator it(dir, ec), end; !ec && it != end && !stop; it.increment(ec)) {
        std::error_code e;
        if (it->is_regular_file(e) && !e) {
            const auto size = it->file_size(e);
            if (!e) sum += static_cast<long long>(size);
        }
    }
    return sum;
}

std::string replaced(std::string s, const char* what, const std::string& with) {
    if (const auto at = s.find(what); at != std::string::npos) s.replace(at, std::strlen(what), with);
    return s;
}

/// "2026122413250700-....jpg" -> "24/12/2026  13:25"; empty: not one of the console's names.
std::string captureTitle(const std::string& name) {
    if (name.size() < 14 || !std::all_of(name.begin(), name.begin() + 14, [](unsigned char c) { return std::isdigit(c) != 0; }))
        return {};
    return name.substr(6, 2) + "/" + name.substr(4, 2) + "/" + name.substr(0, 4) + "  " + name.substr(8, 2) + ":" + name.substr(10, 2) + ":" + name.substr(12, 2);
}

const nxui::Color kWarnInk{1.f, 0.72f, 0.30f, 1.f}, kFullInk{1.f, 0.45f, 0.42f, 1.f};
} // namespace

struct CardsHomeActivity::StorageItem {
    enum Kind { Game, Rom, Homebrew, Capture };
    std::uint64_t id = 0;
    Kind kind = Game;
    std::string title, path; // path: what is not an installed game
    std::string folder;      // a homebrew that has its own: it goes whole
    bool video = false;
    long long sd = 0, memory = 0;
    long long size() const { return sd + memory; }
};

struct CardsHomeActivity::StorageView {
    using Item = StorageItem;
    using Kind = StorageItem::Kind;
    static constexpr Kind Game = StorageItem::Game, Rom = StorageItem::Rom, Homebrew = StorageItem::Homebrew, Capture = StorageItem::Capture;
    struct Room { long long free = 0, total = 0; };
    // What the reader leaves for the frame; the page may be gone by then.
    struct Shared {
        std::mutex mutex;
        std::atomic<bool> busy{false}, stop{false};
        std::atomic<int> done{0}, count{0};
        bool fresh = false;
        int ready = 0; // how many of the lists, in order, are in `items`
        std::vector<Item> items;
        Room sd, memory;
    };
    struct Icon {
        std::shared_ptr<IconStreamer::DecodedIcon> decoded;
        std::shared_ptr<nxui::DecodedImage> image; // a capture
        std::future<void> job;
        std::unique_ptr<nxui::Texture> tex;
        float usedAt = 0.f;
        bool failed = false;
    };
    std::shared_ptr<Shared> shared = std::make_shared<Shared>();
    bool again = false, working = false; // something was being moved or deleted: read again after
    bool started = false;
    float seenAt = 0.f, hiddenAt = -1.f, driveAt = -10.f;
    int ready = 0;
    int tab = 0, sel = 0, place = -1; // place: the external storage, over the list (2)
    float scroll = 0.f, drawn = 0.f;  // in rows: where it goes and where it is
    bool touching = false, dragging = false;
    float touchY = 0.f, touchScroll = 0.f;
    std::vector<Item> items, shown;
    std::set<std::uint64_t> marked;
    Room sd, memory;
    std::map<std::uint64_t, Icon> icons;
    nxui::Rect tabs[kTabs];
    nxui::Rect area{353.f, 96.f, 876.f, 548.f}; // CardsSheet::panelArea, as wide as it was drawn last
    ~StorageView() { shared->stop = true; }

    void filter() {
        const std::uint64_t keep = sel >= 0 && sel < static_cast<int>(shown.size()) ? shown[static_cast<std::size_t>(sel)].id : 0;
        shown.clear();
        for (const auto& i : items)
            if (i.kind == tab) shown.push_back(i);
        std::erase_if(marked, [this](std::uint64_t id) {
            return std::none_of(shown.begin(), shown.end(), [id](const Item& i) { return i.id == id; });
        });
        const auto it = std::find_if(shown.begin(), shown.end(), [keep](const Item& i) { return i.id == keep; });
        if (keep && it != shown.end()) sel = static_cast<int>(it - shown.begin());
        sel = std::clamp(sel, 0, std::max(0, static_cast<int>(shown.size()) - 1));
        follow();
    }
    std::vector<Item> chosen() const { // the marked ones, or the one in focus
        std::vector<Item> out;
        for (const auto& i : shown)
            if (marked.count(i.id)) out.push_back(i);
        if (out.empty() && sel >= 0 && sel < static_cast<int>(shown.size())) out.push_back(shown[static_cast<std::size_t>(sel)]);
        return out;
    }
    float most() const { return std::max(0.f, static_cast<float>(static_cast<int>(shown.size()) - kRows)); }
    void follow() {
        scroll = std::clamp(scroll, static_cast<float>(sel - kRows + 1), static_cast<float>(sel));
        scroll = std::clamp(scroll, 0.f, most());
    }
    nxui::Rect placeRect(int i) const {
        const float w = (area.width - 24.f) / 3.f;
        return {area.x + static_cast<float>(i) * (w + 12.f), area.y, w, kPlaceH};
    }
    nxui::Rect list() const { return {area.x, area.y + kListY, area.width, kStep * kRows}; }
    nxui::Rect row(int i) const { return {area.x, area.y + kListY + (static_cast<float>(i) - drawn) * kStep, area.width, kRowH}; }
};

// Files on their way out: what is going, and how it went.
struct CardsHomeActivity::FileSweep {
    std::vector<StorageItem> items;
    std::vector<char> ok;
    std::atomic<int> done{0};
    std::atomic<bool> finished{false};
};

bool CardsHomeActivity::storageShown() const {
    return m_sheet.isOpen() && !m_sheet.isClosing() && m_sheet.sectionKey() == "storage";
}

// The console says what each game takes in each place; it needs a moment for
// each, so away from the frame. The first time each list shows as it is ready.
void CardsHomeActivity::readStorage() {
    using V = StorageView;
    auto& s = *m_storage;
    auto shared = s.shared;
    if (shared->busy) {
        s.again = true;
        return;
    }
    if (!m_core.threadPool().acceptingTasks())
        return;
    std::vector<V::Item> ask;
    const auto put = [&](V::Kind kind, std::uint64_t id, std::string title, std::string path) {
        V::Item i;
        i.id = id;
        i.kind = kind;
        i.title = std::move(title);
        i.path = std::move(path);
        ask.push_back(std::move(i));
    };
    for (const auto& a : m_catalog.all())
        if (!a.isUsbGame() && !switchu::titles::isProtectedTitleId(a.titleId))
            put(V::Game, a.titleId, m_core.config().customTitle(a.titleId, a.title), {});
    for (const auto& [id, title, path] : m_catalog.romList())
        put(V::Rom, id, m_core.config().customTitle(id, title), path);
    std::map<std::string, int> together; // programs that share a folder: only their own file goes
    for (const auto& [title, path] : m_catalog.programList()) {
        put(V::Homebrew, pages::homebrewId(path), title, path);
        ++together[std::filesystem::path(path).parent_path().string()];
    }
    for (auto& i : ask) {
        if (i.kind != V::Homebrew) continue;
        const std::filesystem::path dir = std::filesystem::path(i.path).parent_path();
        if (together[dir.string()] == 1 && dir.parent_path().string() == "sdmc:/switch" &&
            !switchu::titles::isProtectedSwitchDir(dir.filename().string()))
            i.folder = dir.string();
    }
    shared->busy = true;
    shared->done = 0;
    shared->count = static_cast<int>(ask.size());
    const bool first = s.ready < kTabs;
    try {
        (void)m_core.threadPool().submit([shared, first, ask = std::move(ask)]() mutable {
            const bool ns = R_SUCCEEDED(switchu::menu::ensureNsService("cards-storage"));
            V::Room room[2];
            const NcmStorageId where[2] = {NcmStorageId_SdCard, NcmStorageId_BuiltInUser};
            for (int k = 0; k < 2 && ns; ++k) {
                s64 v = 0;
                if (R_SUCCEEDED(nsGetFreeSpaceSize(where[k], &v))) room[k].free = v;
                if (R_SUCCEEDED(nsGetTotalSpaceSize(where[k], &v))) room[k].total = v;
            }
            std::vector<V::Item> out;
            const auto hand = [&](int ready) {
                std::lock_guard<std::mutex> lock(shared->mutex);
                shared->items = out;
                shared->ready = ready;
                shared->sd = room[0];
                shared->memory = room[1];
                shared->fresh = true;
            };
            if (first) hand(0); // the free space, at once; later the list on screen stays until the new one
            for (int kind = 0; kind < V::Capture && !shared->stop; ++kind) {
                std::vector<V::Item> part;
                for (auto& i : ask) {
                    if (shared->stop) break;
                    if (i.kind != kind) continue;
                    if (kind == V::Rom) {
                        for (const auto& f : romFiles(i.path)) i.sd += fileSize(f);
                    } else if (kind == V::Homebrew) {
                        i.sd = i.folder.empty() ? fileSize(i.path) : folderSize(i.folder, shared->stop);
                    } else if (ns) {
                        // Up to 4 places of 0x20 bytes: which one, then the game,
                        // its update and its DLC.
                        NsApplicationOccupiedSize occ{};
                        if (R_SUCCEEDED(nsCalculateApplicationOccupiedSize(i.id, &occ)))
                            for (int k = 0; k < 4; ++k) {
                                const u8* e = occ.unk_x0 + k * 0x20;
                                s64 v[3] = {};
                                std::memcpy(v, e + 8, sizeof(v));
                                long long sum = 0;
                                for (const s64 x : v)
                                    if (x > 0) sum += x;
                                if (e[0] == NcmStorageId_SdCard) i.sd += sum;
                                else if (e[0] == NcmStorageId_BuiltInUser) i.memory += sum;
                            }
                    }
                    ++shared->done;
                    if (i.size() > 0) part.push_back(i);
                }
                std::stable_sort(part.begin(), part.end(), [](const auto& a, const auto& b) { return a.size() > b.size(); });
                out.insert(out.end(), std::make_move_iterator(part.begin()), std::make_move_iterator(part.end()));
                if (first) hand(kind + 1);
            }
            std::vector<V::Item> captures;
            std::error_code ec;
            for (std::filesystem::recursive_directory_iterator it(kAlbumDir, ec), end; !ec && it != end && !shared->stop; it.increment(ec)) {
                std::error_code e;
                if (!it->is_regular_file(e) || e) continue;
                std::string ext = it->path().extension().string();
                for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                if (ext != ".jpg" && ext != ".mp4") continue;
                V::Item i;
                i.kind = V::Capture;
                i.path = it->path().string();
                i.id = 0xFC00000000000000ULL | (std::hash<std::string>{}(i.path) & 0x00FFFFFFFFFFFFFFULL);
                i.title = it->path().filename().string();
                i.video = ext == ".mp4";
                const auto size = it->file_size(e);
                i.sd = e ? 0 : static_cast<long long>(size);
                captures.push_back(std::move(i));
            }
            // The newest first; their names begin with the date.
            std::sort(captures.begin(), captures.end(), [](const auto& a, const auto& b) { return a.title > b.title; });
            for (auto& i : captures)
                if (const std::string when = captureTitle(i.title); !when.empty()) i.title = when;
            out.insert(out.end(), std::make_move_iterator(captures.begin()), std::make_move_iterator(captures.end()));
            hand(kTabs);
            shared->busy = false;
        });
    } catch (...) {
        shared->busy = false;
    }
}

void CardsHomeActivity::updateStorage() {
    pollFileSweep();
    // The games that wait for their turn to be moved (one at a time).
    if (!m_moveQueue.empty() && !usbBusy() && !deleteRunning() && !m_launching && !m_leaving) {
        const QueuedMove next = m_moveQueue.front();
        m_moveQueue.erase(m_moveQueue.begin());
        requestDaemonCopy(next.id, next.title, next.storage, 9);
    }
    const bool shown = storageShown();
    if (!m_storage) {
        if (!shown)
            return;
        m_storage = std::make_shared<StorageView>();
        m_storage->seenAt = m_time;
    }
    auto& s = *m_storage;
    if (shown) {
        s.hiddenAt = -1.f;
    } else {
        if (s.hiddenAt < 0.f) s.hiddenAt = m_time;
        // Kept while another screen is over Settings; let go a while after leaving.
        if (m_time - s.hiddenAt > 1.f && !screenOpen()) {
            m_storage.reset();
            return;
        }
    }
    if (shown && m_time - s.driveAt > 3.f) { // the external storage comes and goes
        s.driveAt = m_time;
        refreshSettingsFacts();
    }
    if (!s.started && shown && m_time - s.seenAt > 0.2f) { // not when it is only passed over in the list of places
        s.started = true;
        readStorage();
    }
    {
        std::lock_guard<std::mutex> lock(s.shared->mutex);
        if (s.shared->fresh) {
            s.shared->fresh = false;
            s.items = s.shared->items;
            s.sd = s.shared->sd;
            s.memory = s.shared->memory;
            s.ready = s.shared->ready;
            s.filter();
        }
    }
    if (!m_storageGone.empty()) { // deleted: they leave the list now, before it is read again
        std::erase_if(s.items, [this](const auto& i) { return std::find(m_storageGone.begin(), m_storageGone.end(), i.id) != m_storageGone.end(); });
        m_storageGone.clear();
        s.filter();
    }
    const bool working = cartInstallActive() || deleteRunning() || !m_moveQueue.empty() || !m_deleteQueue.empty();
    if (s.working && !working)
        s.again = true; // it ended: the sizes are others
    s.working = working;
    if (s.again && !s.shared->busy) {
        s.again = false;
        readStorage();
    }
    s.drawn += (s.scroll - s.drawn) * (s.dragging ? 1.f : 0.28f);
    if (std::abs(s.scroll - s.drawn) < 0.002f)
        s.drawn = s.scroll;

    // The pictures of the rows on screen, a few kept.
    int uploads = 0;
    for (auto& [id, icon] : s.icons) {
        if (uploads >= 2 || !icon.job.valid() || icon.job.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
            continue;
        ++uploads;
        try { icon.job.get(); } catch (...) {}
        auto tex = std::make_unique<nxui::Texture>();
        const bool ok = icon.image ? icon.image->valid() && tex->loadFromDecoded(app().gpu(), app().renderer(), *icon.image)
                                   : icon.decoded && icon.decoded->w > 0 &&
                                         tex->loadFromPixels(app().gpu(), app().renderer(), icon.decoded->rgba.data(), icon.decoded->w, icon.decoded->h);
        if (ok) icon.tex = std::move(tex);
        else icon.failed = true;
        icon.decoded.reset();
        icon.image.reset();
    }
    const int first = std::max(0, static_cast<int>(s.scroll) - 1);
    for (int i = first; i < std::min(first + kRows + 3, static_cast<int>(s.shown.size())); ++i) {
        const auto& item = s.shown[static_cast<std::size_t>(i)];
        auto& icon = s.icons[item.id];
        icon.usedAt = m_time;
        if (item.video || icon.tex || icon.failed || icon.job.valid() || !m_core.threadPool().acceptingTasks())
            continue;
        try {
            if (item.kind == StorageView::Capture) {
                icon.image = std::make_shared<nxui::DecodedImage>();
                icon.job = m_core.threadPool().submit([out = icon.image, path = item.path]() { *out = nxui::Texture::decodeFile(path, 128); });
            } else {
                icon.decoded = std::make_shared<IconStreamer::DecodedIcon>();
                icon.job = m_core.threadPool().submit([out = icon.decoded, id = item.id, nro = item.kind == StorageView::Homebrew ? item.path : std::string()]() {
                    CardsCatalog::decodeCardIcon(*out, id, {}, nro);
                });
            }
        } catch (...) {
            icon.failed = true;
        }
    }
    if (s.icons.size() > 28)
        std::erase_if(s.icons, [this](const auto& e) { return m_time - e.second.usedAt > 1.f && !e.second.job.valid(); });
}

// What can be done with the marked ones, or with the one in focus.
void CardsHomeActivity::storageMenu() {
    using V = StorageView;
    auto& s = *m_storage;
    const auto items = s.chosen();
    if (items.empty() || !m_userSelect)
        return;
    auto& t = nxui::I18n::instance();
    const auto refuse = [&](const std::string& why) {
        m_audio.playSfx(Sfx::ToggleOff);
        showToast(why);
    };
    const bool one = items.size() == 1;
    const auto show = [&](const std::string& body, std::vector<OverlayDialog::ButtonDef> buttons) {
        m_audio.playSfx(Sfx::ModalShow);
        m_userSelect->show(one ? items.front().title : replaced(t.tr("cards.sto_marked", "{n} selected"), "{n}", std::to_string(items.size())),
                           body, std::move(buttons), 0, {});
        focusManager().setFocus(m_userSelect.get());
    };
    if (cartInstallActive() && std::any_of(items.begin(), items.end(), [this](const auto& i) { return i.id == m_cartInstall.id; })) {
        show(installStatusText(), {{t.tr("cards.receive_go_on", "Continue"), []() {}, true},
                                   {t.tr("cards.usb_move_cancel", "Stop copy"), [this]() { cancelCartInstall(); }, true}});
        return;
    }
    if (std::any_of(items.begin(), items.end(), [this](const auto& i) { return isRunningCard(i.id); })) {
        refuse(t.tr("cards.usb_close_first", "Close the game first"));
        return;
    }
    long long sd = 0, memory = 0;
    for (const auto& i : items) { sd += i.sd; memory += i.memory; }
    std::string where;
    const auto add = [&](const std::string& name, long long b) {
        if (b > 0) where += (where.empty() ? "" : "\n") + name + ": " + sizeText(b);
    };
    add(t.tr("cards.install_nand", "System memory"), memory);
    add(t.tr("cards.install_sd", "micro SD card"), sd);
    std::vector<OverlayDialog::ButtonDef> buttons;
    buttons.push_back({t.tr("button.cancel", "Cancel"), []() {}, true});
    if (items.front().kind == V::Game) {
        const auto move = [&](int storage, long long bytes, long long room, const std::string& label) {
            if (bytes <= 0) return;
            buttons.push_back({label, [this, items, storage, bytes, room]() {
                auto& i18n = nxui::I18n::instance();
                if (usbBusy() || !m_moveQueue.empty()) {
                    showToast(i18n.tr("cards.send_busy", "Wait for the current copy to end"));
                } else if (room < bytes + (64ll << 20)) {
                    m_audio.playSfx(Sfx::ToggleOff);
                    showToast(i18n.tr("cards.install_no_space", "Not enough free space"));
                } else {
                    for (const auto& i : items)
                        if ((storage == 4 ? i.sd : i.memory) > 0) m_moveQueue.push_back({i.id, i.title, storage});
                    if (m_storage) m_storage->marked.clear();
                }
            }, true});
        };
        move(4, sd, s.memory.free, t.tr("cards.sto_to_memory", "Move to the console"));
        move(5, memory, s.sd.free, t.tr("cards.sto_to_sd", "Move to the micro SD"));
    }
    buttons.push_back({t.tr("button.delete", "Delete"), [this]() { storageDelete(); }, true});
    show(where, std::move(buttons));
}

void CardsHomeActivity::storageDelete() {
    using V = StorageView;
    if (!m_storage)
        return;
    const auto items = m_storage->chosen();
    if (items.empty())
        return;
    auto& t = nxui::I18n::instance();
    if (usbBusy() || deleteRunning() || !m_moveQueue.empty() ||
        (items.front().kind == V::Homebrew && m_hbFuture.valid() && m_hbFuture.wait_for(std::chrono::seconds(0)) != std::future_status::ready)) {
        showToast(t.tr("cards.send_busy", "Wait for the current copy to end"));
        return;
    }
    if (std::any_of(items.begin(), items.end(), [this](const auto& i) { return isRunningCard(i.id); })) {
        showToast(t.tr("cards.usb_close_first", "Close the game first"));
        return;
    }
    long long sum = 0;
    std::string names;
    for (std::size_t i = 0; i < items.size(); ++i) {
        sum += items[i].size();
        if (i < 4) names += items[i].title + "\n";
    }
    if (items.size() > 4) names += replaced(t.tr("cards.sto_more", "and {n} more"), "{n}", std::to_string(items.size() - 4)) + "\n";
    const V::Kind kind = items.front().kind;
    std::string note = kind == V::Game ? t.tr("dialog.delete_keeps_saves", "Your saved games stay on the console.")
                     : kind == V::Capture ? t.tr("cards.gallery_delete_forever", "It cannot be undone.") : std::string();
    if (kind == V::Homebrew && std::any_of(items.begin(), items.end(), [](const auto& i) { return !i.folder.empty(); }))
        note = t.tr("cards.sto_hb_folder", "Its folder is deleted too, with its settings.");
    std::vector<OverlayDialog::ButtonDef> buttons;
    buttons.push_back({t.tr("button.cancel", "Cancel"), []() {}, true});
    buttons.push_back({t.tr("button.delete", "Delete"), [this, items]() {
        if (m_storage) m_storage->marked.clear();
        if (items.front().kind != V::Game) {
            startFileSweep(items);
            return;
        }
        m_deleteQueue.clear();
        for (std::size_t i = 1; i < items.size(); ++i) m_deleteQueue.push_back({items[i].id, items[i].title, 0});
        m_deleteMany = static_cast<int>(items.size());
        startDeleteSoftware(items.front().id, items.front().title, true);
    }, true});
    m_audio.playSfx(Sfx::ModalShow);
    m_userSelect->show(items.size() == 1 ? t.tr("cards.sto_delete_one", "Delete this item?")
                                         : replaced(t.tr("cards.gallery_delete_many", "Delete {n} items?"), "{n}", std::to_string(items.size())),
                       names + sizeText(sum) + (note.empty() ? "" : "\n\n" + note), std::move(buttons), 0, {});
    focusManager().setFocus(m_userSelect.get());
}

void CardsHomeActivity::startFileSweep(const std::vector<StorageItem>& items) {
    if (deleteRunning() || !m_core.threadPool().acceptingTasks())
        return;
    auto job = std::make_shared<FileSweep>();
    job->items = items;
    job->ok.assign(items.size(), 0);
    try {
        (void)m_core.threadPool().submit([job]() {
            for (std::size_t k = 0; k < job->items.size(); ++k) {
                const auto& i = job->items[k];
                std::error_code ec;
                bool ok = true;
                if (i.kind == StorageView::Homebrew && !i.folder.empty()) {
                    ok = switchu::removeRecursive(i.folder);
                } else if (i.kind == StorageView::Rom) {
                    // All of its files (a disc has several) and its box art.
                    for (const auto& f : romFiles(i.path))
                        ok = std::filesystem::remove(f, ec) && !ec && ok;
                    const std::filesystem::path p(i.path);
                    for (const char* ext : {".png", ".jpg"})
                        std::filesystem::remove(p.parent_path() / "covers" / (p.stem().string() + ext), ec);
                } else {
                    ok = std::filesystem::remove(i.path, ec) && !ec;
                }
                job->ok[k] = ok ? 1 : 0;
                if (!ok) DebugLog::log("[storage] could not delete %s", i.path.c_str());
                ++job->done;
            }
            switchu::commitSdCard("cards storage delete");
            job->finished = true;
        });
    } catch (...) {
        return;
    }
    m_sweep = std::move(job);
    showDeleteProgress(nxui::I18n::instance().tr("cards.sto_deleting", "Deleting"));
}

void CardsHomeActivity::pollFileSweep() {
    if (!m_sweep)
        return;
    auto& t = nxui::I18n::instance();
    const auto job = m_sweep;
    const int all = static_cast<int>(job->items.size());
    if (!job->finished) {
        const int done = job->done;
        m_deleteProgress->updateState(t.tr("game.uninstall_progress", "Please wait. Do not turn off the console.") + std::string("\n") +
                                          std::to_string(done) + " / " + std::to_string(all),
                                      static_cast<float>(done) / static_cast<float>(std::max(1, all)));
        return;
    }
    m_sweep.reset();
    m_deleteProgress->hide();
    m_overlayLatch = true;
    int good = 0;
    bool cards = false, prefs = false;
    for (std::size_t k = 0; k < job->items.size(); ++k) {
        const auto& i = job->items[k];
        if (!job->ok[k]) continue;
        ++good;
        m_storageGone.push_back(i.id);
        if (i.kind == StorageView::Capture) continue;
        cards = true;
        if (i.kind == StorageView::Rom) m_catalog.forgetRom(i.path);
        else m_catalog.forgetProgram(i.path);
        prefs = pages::forgetTitle(m_core.config().cards, i.id) || prefs;
    }
    if (prefs) saveConfig("cards storage delete");
    if (cards) {
        m_catalog.rebuild(m_core.config());
        m_selected = std::clamp(m_selected, 0, std::max(0, m_catalog.count() - 1));
        m_scroll = static_cast<float>(m_selected);
    }
    DebugLog::log("[storage] %d of %d deleted", good, all);
    if (m_storage) m_storage->again = true;
    m_audio.playSfx(good == all ? Sfx::ConfirmPositive : Sfx::ToggleOff);
    showToast(good < all ? replaced(t.tr("cards.sto_not_deleted", "{n} could not be deleted"), "{n}", std::to_string(all - good))
              : all == 1 ? t.tr("cards.hb_deleted", "Deleted") + ": " + job->items.front().title
                         : replaced(t.tr("cards.sto_deleted_many", "{n} items deleted"), "{n}", std::to_string(all)));
}

bool CardsHomeActivity::handleStorageInput(nxui::Input& in) {
    using B = nxui::Button;
    if (!m_storage)
        return false;
    auto& s = *m_storage;
    const auto toTab = [&](int tab) {
        if (tab < 0 || tab >= kTabs || tab == s.tab)
            return;
        s.tab = tab;
        s.sel = 0;
        s.place = -1;
        s.shown.clear();
        s.marked.clear();
        s.scroll = s.drawn = 0.f;
        s.filter();
        m_audio.playSfx(Sfx::PageChange);
    };
    const int n = static_cast<int>(s.shown.size());
    const auto mark = [&](int i) {
        const std::uint64_t id = s.shown[static_cast<std::size_t>(i)].id;
        const bool on = s.marked.erase(id) == 0;
        if (on) s.marked.insert(id);
        m_audio.playSfx(on ? Sfx::ThemeToggle : Sfx::ToggleOff);
    };
    const float tx = in.touchX(), ty = in.touchY();
    const nxui::Rect list = s.list();
    if (in.touchDown()) {
        s.touching = list.contains(tx, ty);
        s.dragging = false;
        s.touchY = ty;
        s.touchScroll = s.scroll;
        return true;
    }
    if (in.isTouching()) {
        if (s.touching && std::abs(ty - s.touchY) > 12.f)
            s.dragging = true;
        if (s.dragging)
            s.scroll = std::clamp(s.touchScroll + (s.touchY - ty) / kStep, 0.f, s.most());
        return true;
    }
    if (in.touchUp()) {
        const bool dragged = s.dragging;
        s.touching = s.dragging = false;
        if (dragged) {
            s.scroll = std::round(s.scroll);
            s.sel = std::clamp(s.sel, static_cast<int>(s.scroll), std::max(static_cast<int>(s.scroll), std::min(n - 1, static_cast<int>(s.scroll) + kRows - 1)));
            return true;
        }
        for (int i = 0; i < kTabs; ++i)
            if (s.tabs[i].contains(tx, ty)) {
                toTab(i);
                return true;
            }
        if (s.placeRect(2).contains(tx, ty)) {
            openScreen(SubScreenKind::Storage, true);
        } else if (list.contains(tx, ty)) {
            for (int i = 0; i < n; ++i)
                if (s.row(i).contains(tx, ty)) {
                    s.sel = i;
                    s.place = -1;
                    s.follow();
                    // With some marked, a tap marks; the circle always does.
                    if (!s.marked.empty() || tx < list.x + kMarkW + 8.f) mark(i);
                    else storageMenu();
                    break;
                }
        }
        return true;
    }
    if (in.isStep(B::DLeft) || in.isStep(B::LStickL)) {
        if (s.place >= 0 || s.tab == 0)
            return false; // to the places of Settings
        toTab(s.tab - 1);
        return true;
    }
    if (in.isStep(B::DRight) || in.isStep(B::LStickR)) {
        if (s.place < 0) toTab(s.tab + 1);
        return true;
    }
    const int dir = in.isStep(B::DUp) || in.isStep(B::LStickU) ? -1 : in.isStep(B::DDown) || in.isStep(B::LStickD) ? 1 : 0;
    if (dir != 0) {
        const int was = s.sel, place = s.place;
        if (s.place >= 0) {
            if (dir > 0) s.place = -1;
        } else if (dir < 0 && (s.sel == 0 || n == 0)) {
            if (!in.isRepeating()) s.place = 2;
        } else {
            s.sel = std::clamp(s.sel + dir, 0, std::max(0, n - 1));
            s.follow();
        }
        if (was != s.sel || place != s.place) m_audio.playSfx(Sfx::Navigate);
        return true;
    }
    if (in.isDown(B::B)) {
        if (s.marked.empty())
            return false;
        s.marked.clear();
        m_audio.playSfx(Sfx::ToggleOff);
        return true;
    }
    if (s.place >= 0) {
        if (in.isDown(B::A)) openScreen(SubScreenKind::Storage, true);
        else if (in.isDown(B::X) && m_facts.drive.count > 0) ejectUsb();
        return true;
    }
    if (n == 0)
        return true;
    if (in.isDown(B::A)) {
        storageMenu();
    } else if (in.isDown(B::Y)) {
        mark(s.sel);
        if (s.sel + 1 < n) { // on to the next one: marking several is Y, Y, Y
            ++s.sel;
            s.follow();
        }
    } else if (in.isDown(B::X)) {
        const bool all = static_cast<int>(s.marked.size()) < n;
        s.marked.clear();
        if (all)
            for (const auto& i : s.shown) s.marked.insert(i.id);
        m_audio.playSfx(all ? Sfx::ThemeToggle : Sfx::ToggleOff);
    }
    return true;
}

void CardsHomeActivity::drawStorage(nxui::Renderer& ren, const nxui::Rect& area, float a, bool inIt) {
    if (!m_storage || a <= 0.f)
        return;
    using V = StorageView;
    auto& s = *m_storage;
    auto& t = nxui::I18n::instance();
    auto& lf = m_chrome.labelFont();
    auto& sf = m_chrome.smallFont();
    const float rise = area.y - 96.f; // the page coming in
    s.area = {area.x, 96.f, area.width, area.height};
    const float pulse = 0.8f + 0.2f * std::sin(m_time * 5.f);
    const auto white = [&](float k) { return CardsChrome::kWhite.withAlpha(k * a); };
    const auto lowered = [rise](nxui::Rect r) { r.y += rise; return r; };
    const auto rightText = [&](nxui::Font& f, const std::string& str, float right, float cy, const nxui::Color& c) {
        m_chrome.textMid(ren, f, str, right - f.measure(str).x, cy, c);
    };

    // The three places: how much is free, and how full it is.
    const UsbDrive& drive = m_facts.drive;
    for (int k = 0; k < 3; ++k) {
        const nxui::Rect r = lowered(s.placeRect(k));
        const V::Room room = k == 0 ? s.memory : k == 1 ? s.sd : V::Room{drive.free, drive.size};
        const bool chosen = k == 2 && s.place == 2 && inIt;
        ren.drawRoundedRect(r, white(chosen ? 0.18f : 0.07f), 18.f);
        if (chosen)
            ren.drawRoundedRectOutline(r.expanded(2.f), CardsChrome::accent(pulse * a), 20.f, 2.5f);
        if (k == 0) m_chrome.drawConsoleIcon(ren, r.x + 34.f, r.y + 30.f, 21.f, -1.f, a);
        else if (k == 1) m_chrome.drawMicroSdIcon(ren, r.x + 34.f, r.y + 30.f, 34.f, a);
        else m_chrome.icon(ren, "drive", r.x + 34.f, r.y + 30.f, 32.f, white(0.95f));
        const float x0 = r.x + 62.f, x1 = r.right() - 12.f;
        if (k == 2)
            rightText(lf, "\u203A", r.right() - 18.f, r.y + 41.f, white(0.6f));
        m_chrome.textMid(ren, sf, m_chrome.fit(sf, k == 0 ? t.tr("cards.install_nand", "System memory") : k == 1 ? t.tr("cards.install_sd", "micro SD card")
                                                          : t.tr("cards.sto_external", "External"), x1 - x0), x0, r.y + 20.f, white(1.f));
        const std::string says = room.total > 0 || (k == 2 && drive.count > 0) ? sizeText(room.free) + " " + t.tr("cards.install_free", "free")
                               : k < 2 ? std::string()
                               : drive.needsFormat ? (drive.unreadable ? t.tr("cards.usb_storage_unreadable", "Cannot be read") : std::string("FAT32"))
                                                   : t.tr("cards.usb_storage_none", "Not connected");
        if (!says.empty())
            m_chrome.textMid(ren, sf, m_chrome.fit(sf, says, x1 - x0 - 24.f), x0, r.y + 43.f, white(0.65f));
        const float used = room.total <= 0 ? 0.f : std::clamp(1.f - static_cast<float>(static_cast<double>(room.free) / static_cast<double>(room.total)), 0.f, 1.f);
        const nxui::Rect bar{r.x + 18.f, r.y + 63.f, r.width - 36.f, 6.f};
        ren.drawRoundedRect(bar, white(0.14f), 3.f);
        if (used > 0.f)
            ren.drawRoundedRect({bar.x, bar.y, std::max(6.f, bar.width * used), bar.height},
                                (used <= 0.85f ? CardsChrome::accent(1.f) : used > 0.95f ? kFullInk : kWarnInk).withAlpha(a), 3.f);
    }

    // What the list shows, and how much it is (or what is marked).
    const std::string names[kTabs] = {t.tr("cards.grp_games", "Games"), "ROMs", "Homebrew", t.tr("cards.sto_captures", "Captures")};
    float tx = area.x;
    for (int i = 0; i < kTabs; ++i) {
        const float w = sf.measure(names[i]).x + 36.f;
        s.tabs[i] = {tx, area.y + kTabsY, w, 36.f};
        const nxui::Rect r = lowered(s.tabs[i]);
        ren.drawRoundedRect(r, i == s.tab ? CardsChrome::accent(0.9f * a) : white(0.08f), 18.f);
        m_chrome.textMid(ren, sf, names[i], r.x + 18.f, r.y + 18.f, white(i == s.tab ? 1.f : 0.75f));
        tx += w + 8.f;
    }
    if (!s.shown.empty()) {
        long long sum = 0;
        for (const auto& i : s.shown)
            if (s.marked.empty() || s.marked.count(i.id)) sum += i.size();
        const std::string says = (s.marked.empty() ? std::to_string(s.shown.size())
                                                   : replaced(t.tr("cards.sto_marked", "{n} selected"), "{n}", std::to_string(s.marked.size()))) +
                                 "  \u00B7  " + sizeText(sum);
        rightText(sf, says, area.right() - 6.f, area.y + kTabsY + 18.f, s.marked.empty() ? white(0.65f) : CardsChrome::accent(a));
    }

    const nxui::Rect list = lowered(s.list());
    const auto middle = [&](nxui::Font& f, const std::string& text, float dy, float k) {
        m_chrome.textMid(ren, f, text, list.x + (list.width - f.measure(text).x) * 0.5f, list.y + list.height * 0.42f + dy, white(k));
    };
    if (s.ready <= s.tab) {
        middle(lf, t.tr("cards.sto_reading", "Calculating space"), -16.f, 1.f);
        const int count = std::max(1, s.shared->count.load());
        const nxui::Rect bar{list.x + list.width * 0.5f - 140.f, list.y + list.height * 0.42f + 18.f, 280.f, 6.f};
        ren.drawRoundedRect(bar, white(0.16f), 3.f);
        ren.drawRoundedRect({bar.x, bar.y, std::max(6.f, bar.width * std::min(1.f, static_cast<float>(s.shared->done.load()) / static_cast<float>(count))), 6.f},
                            CardsChrome::accent(a), 3.f);
    } else if (s.shown.empty()) {
        middle(lf, t.tr("cards.sto_empty", "Nothing here"), 0.f, 0.6f);
    }
    ren.pushClipRect({list.x - 5.f, list.y - 5.f, list.width + 10.f, list.height + 3.f});
    for (int i = std::max(0, static_cast<int>(s.drawn) - 1); i < static_cast<int>(s.shown.size()); ++i) {
        const nxui::Rect r = lowered(s.row(i));
        if (r.y > list.bottom())
            break;
        const auto& item = s.shown[static_cast<std::size_t>(i)];
        const bool chosen = i == s.sel && s.place < 0 && inIt, on = s.marked.count(item.id) != 0;
        ren.drawRoundedRect(r, on ? CardsChrome::accent((chosen ? 0.36f : 0.24f) * a) : white(chosen ? 0.18f : 0.06f), 16.f);
        if (chosen)
            ren.drawRoundedRectOutline(r.expanded(2.f), CardsChrome::accent(pulse * a), 18.f, 2.5f);
        const float cy = r.y + r.height * 0.5f;
        const nxui::Vec2 dot{r.x + 26.f, cy};
        if (on) {
            ren.drawCircle(dot, 11.f, CardsChrome::accent(a), 28);
            ren.drawCircle(dot, 4.5f, white(1.f), 20);
        } else {
            ren.drawRoundedRectOutline({dot.x - 11.f, dot.y - 11.f, 22.f, 22.f}, white(0.40f), 11.f, 2.f);
        }
        const bool wide = item.kind == V::Capture;
        const nxui::Rect pic{r.x + kMarkW + 4.f, r.y + 7.f, wide ? 78.f : 44.f, 44.f};
        const auto icon = s.icons.find(item.id);
        if (icon != s.icons.end() && icon->second.tex) {
            ren.drawTextureRounded(icon->second.tex.get(), pic, 9.f, white(1.f));
        } else {
            ren.drawRoundedRect(pic, white(0.12f), 9.f);
            if (item.video) m_chrome.icon(ren, "play", pic.x + pic.width * 0.5f, pic.y + pic.height * 0.5f, 22.f, white(0.85f));
        }
        // Where it is, and how much.
        rightText(lf, sizeText(item.size()), r.right() - 20.f, cy, white(1.f));
        float x1 = r.right() - 146.f;
        if (item.kind == V::Game) {
            if (item.memory > 0) {
                m_chrome.drawConsoleIcon(ren, x1, cy, 16.f, -1.f, 0.85f * a);
                x1 -= 44.f;
            }
            if (item.sd > 0) {
                m_chrome.drawMicroSdIcon(ren, x1 + (item.memory > 0 ? 4.f : 0.f), cy, 26.f, 0.85f * a);
                x1 -= 40.f;
            }
        }
        const float x0 = pic.right() + 16.f, room = x1 - x0;
        const bool busy = cartInstallActive() && m_cartInstall.id == item.id;
        const bool waits = !busy && std::any_of(m_moveQueue.begin(), m_moveQueue.end(), [&](const auto& q) { return q.id == item.id; });
        const float up = busy || waits ? 11.f : 0.f;
        if (chosen) m_chrome.textMarquee(ren, lf, item.title, x0, cy - up, room, white(1.f));
        else m_chrome.textMid(ren, lf, m_chrome.fit(lf, item.title, room), x0, cy - up, white(1.f));
        if (busy) {
            const float p = std::clamp(cartInstallFraction(), 0.f, 1.f);
            const nxui::Rect bar{x0, cy + 13.f, room * 0.40f, 5.f};
            ren.drawRoundedRect(bar, white(0.2f), 2.5f);
            ren.drawRoundedRect({bar.x, bar.y, std::max(5.f, bar.width * p), 5.f}, CardsChrome::kInstallInk.withAlpha(a), 2.5f);
            m_chrome.textWords(ren, sf, installStatusText(), bar.right() + 14.f, cy + 15.f, white(0.75f));
        } else if (waits) {
            m_chrome.textMid(ren, sf, t.tr("cards.sto_waiting", "Waiting its turn"), x0, cy + 14.f, white(0.6f));
        }
    }
    ren.popClipRect();
    if (s.most() > 0.f) {
        const float h = list.height - 8.f, part = static_cast<float>(kRows) / static_cast<float>(s.shown.size());
        const float bar = std::max(30.f, h * part);
        ren.drawRoundedRect({area.right() + 6.f, list.y + (h - bar) * std::clamp(s.drawn / s.most(), 0.f, 1.f), 4.f, bar}, white(0.35f), 2.f);
    }
    if (!inIt)
        return;
    std::vector<ui::glyph::ActionHint> hints;
    if (s.place >= 0) {
        if (drive.count > 0)
            hints.push_back({ui::glyph::button(nxui::Button::X), t.tr("cards.usb_eject_short", "Eject")});
        hints.push_back({ui::glyph::button(nxui::Button::A), t.tr("cards.open", "Open")});
    } else if (!s.shown.empty()) {
        hints.push_back({ui::glyph::button(nxui::Button::Y), t.tr("cards.sto_mark", "Select")});
        hints.push_back({ui::glyph::button(nxui::Button::X), s.marked.size() < s.shown.size() ? t.tr("cards.sto_mark_all", "All") : t.tr("cards.sto_mark_none", "None")});
        hints.push_back({ui::glyph::button(nxui::Button::A), t.tr("cards.options_btn", "Options")});
    }
    hints.push_back({ui::glyph::button(nxui::Button::B), s.marked.empty() ? t.tr("hint.back", "Back") : t.tr("cards.sto_unmark", "Clear selection")});
    ui::glyph::drawHintBar(ren, m_fontIcons, sf, hints, 1244.f, 700.f, a);
}

#endif

} // namespace cards
