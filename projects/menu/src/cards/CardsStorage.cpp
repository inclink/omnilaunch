// Settings > System > Manage storage: what each game and ROM takes, on the
// micro SD card and in the system memory, the biggest first. From here a game
// is moved from one to the other (the daemon does it, cart_install.cpp there:
// the copy is read back before the old one goes) or deleted. Over Settings,
// which stays behind; B goes back to it.

#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsArt.hpp"
#include "cards/CardsMotion.hpp"
#include "core/ButtonGlyph.hpp"
#include "core/DebugLog.hpp"
#include "home/HomeCore.hpp"
#include "home/HomeFrontend.hpp"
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
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <sys/stat.h>

namespace cards {

#ifdef SWITCHU_MENU

std::vector<std::string> romFiles(const std::string& rom); // CardsSendGame.cpp

namespace {
const nxui::Rect kPanel{60.f, 44.f, 1160.f, 632.f};
constexpr float kListTop = 254.f, kRowH = 64.f, kStep = 71.f;
constexpr int kRows = 5;
const nxui::Rect kList{92.f, kListTop, 1096.f, kStep * kRows};
constexpr int kTabs = 4; // all, system memory, micro SD, ROMs

std::string sizeText(long long b) {
    char text[32];
    if (b >= 1ll << 30) std::snprintf(text, sizeof(text), "%.1f GB", static_cast<double>(b) / (1ll << 30));
    else if (b >= 1ll << 20) std::snprintf(text, sizeof(text), "%.0f MB", static_cast<double>(b) / (1ll << 20));
    else std::snprintf(text, sizeof(text), "%.0f KB", std::max(1.0, static_cast<double>(b) / 1024.0));
    return text;
}
} // namespace

struct CardsHomeActivity::StorageView {
    struct Item {
        std::uint64_t id = 0;
        std::string title, path; // path: a ROM's
        long long sd = 0, memory = 0;
        long long size() const { return sd + memory; }
    };
    struct Room { long long free = 0, total = 0; };
    // What the reader leaves for the frame; the screen may be gone by then.
    struct Shared {
        std::mutex mutex;
        std::atomic<bool> busy{false}, stop{false};
        std::atomic<int> done{0}, count{0};
        bool fresh = false;
        std::vector<Item> items;
        Room sd, memory;
    };
    struct Icon {
        std::shared_ptr<IconStreamer::DecodedIcon> decoded;
        std::future<void> job;
        std::unique_ptr<nxui::Texture> tex;
        float usedAt = 0.f;
        bool failed = false;
    };
    std::shared_ptr<Shared> shared = std::make_shared<Shared>();
    bool open = false, back = false, held = false, read = false, again = false;
    bool working = false; // something was being moved or deleted: read again after
    float in = 0.f;
    int tab = 0, sel = 0;
    float scroll = 0.f, drawn = 0.f; // in rows: where it goes and where it is
    bool touching = false, dragging = false;
    float touchY = 0.f, touchScroll = 0.f;
    std::vector<Item> items, shown;
    Room sd, memory;
    std::map<std::uint64_t, Icon> icons;
    nxui::Rect tabs[kTabs];
    ~StorageView() { shared->stop = true; }

    void filter() {
        const std::uint64_t keep = sel >= 0 && sel < static_cast<int>(shown.size()) ? shown[static_cast<std::size_t>(sel)].id : 0;
        shown.clear();
        for (const auto& i : items)
            if (tab == 0 || (tab == 1 && i.memory > 0) || (tab == 2 && i.path.empty() && i.sd > 0) || (tab == 3 && !i.path.empty()))
                shown.push_back(i);
        const auto it = std::find_if(shown.begin(), shown.end(), [keep](const Item& i) { return i.id == keep; });
        if (keep && it != shown.end()) sel = static_cast<int>(it - shown.begin());
        sel = std::clamp(sel, 0, std::max(0, static_cast<int>(shown.size()) - 1));
        follow();
    }
    float most() const { return std::max(0.f, static_cast<float>(static_cast<int>(shown.size()) - kRows)); }
    void follow() {
        scroll = std::clamp(scroll, static_cast<float>(sel - kRows + 1), static_cast<float>(sel));
        scroll = std::clamp(scroll, 0.f, most());
    }
    nxui::Rect row(int i) const { return {kList.x, kList.y + (static_cast<float>(i) - drawn) * kStep, kList.width, kRowH}; }
};

bool CardsHomeActivity::storageOpen() const { return m_storage && m_storage->open; }

void CardsHomeActivity::openStorage() {
    if (storageOpen())
        return;
    m_storage = std::make_shared<StorageView>();
    m_storage->open = m_storage->back = true;
    m_waitRelease = true;
    m_popupBackdropValid = false;
    m_audio.playSfx(Sfx::ModalShow);
    readStorage();
}

void CardsHomeActivity::closeStorage(bool back) {
    if (!storageOpen())
        return;
    m_storage->open = false;
    m_storage->shared->stop = true;
    m_waitRelease = true;
    if (back) {
        m_audio.playSfx(Sfx::ModalHide);
        reopenSettings();
    }
}

// The console says what each game takes in each place; it needs a moment for
// each, so away from the frame.
void CardsHomeActivity::readStorage() {
    auto& s = *m_storage;
    auto shared = s.shared;
    if (shared->busy) {
        s.again = true;
        return;
    }
    if (!m_core.threadPool().acceptingTasks())
        return;
    std::vector<StorageView::Item> ask;
    for (const auto& a : m_catalog.all())
        if (!a.isUsbGame() && !switchu::titles::isProtectedTitleId(a.titleId)) {
            StorageView::Item i;
            i.id = a.titleId;
            i.title = m_core.config().customTitle(a.titleId, a.title);
            ask.push_back(std::move(i));
        }
    for (const auto& [id, title, path] : m_catalog.romList()) {
        StorageView::Item i;
        i.id = id;
        i.title = m_core.config().customTitle(id, title);
        i.path = path;
        ask.push_back(std::move(i));
    }
    shared->busy = true;
    shared->done = 0;
    shared->count = static_cast<int>(ask.size());
    try {
        (void)m_core.threadPool().submit([shared, ask = std::move(ask)]() mutable {
            const bool ns = R_SUCCEEDED(switchu::menu::ensureNsService("cards-storage"));
            for (auto& i : ask) {
                if (shared->stop)
                    break;
                if (!i.path.empty()) {
                    for (const auto& f : romFiles(i.path)) {
                        struct stat st{};
                        if (stat(f.c_str(), &st) == 0) i.sd += static_cast<long long>(st.st_size);
                    }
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
            }
            std::erase_if(ask, [](const StorageView::Item& i) { return i.size() <= 0; });
            std::stable_sort(ask.begin(), ask.end(), [](const auto& a, const auto& b) { return a.size() > b.size(); });
            StorageView::Room room[2];
            const NcmStorageId where[2] = {NcmStorageId_SdCard, NcmStorageId_BuiltInUser};
            for (int k = 0; k < 2 && ns; ++k) {
                s64 v = 0;
                if (R_SUCCEEDED(nsGetFreeSpaceSize(where[k], &v))) room[k].free = v;
                if (R_SUCCEEDED(nsGetTotalSpaceSize(where[k], &v))) room[k].total = v;
            }
            std::lock_guard<std::mutex> lock(shared->mutex);
            shared->items = std::move(ask);
            shared->sd = room[0];
            shared->memory = room[1];
            shared->fresh = true;
            shared->busy = false;
        });
    } catch (...) {
        shared->busy = false;
    }
}

void CardsHomeActivity::updateStorage() {
    if (!m_storage)
        return;
    auto& s = *m_storage;
    if (!s.open) {
        if (s.in <= 0.f)
            m_storage.reset(); // faded out
        return;
    }
    const bool dialog = (m_userSelect && m_userSelect->isActive()) || (m_deleteProgress && m_deleteProgress->isActive());
    if (s.held && !dialog) {
        s.held = false;
        m_waitRelease = true; // the press that closed it
    }
    {
        std::lock_guard<std::mutex> lock(s.shared->mutex);
        if (s.shared->fresh) {
            s.shared->fresh = false;
            s.items = std::move(s.shared->items);
            s.sd = s.shared->sd;
            s.memory = s.shared->memory;
            s.read = true;
            s.filter();
        }
    }
    const bool working = cartInstallActive() || deleteRunning();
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
    for (auto& [id, icon] : s.icons) {
        if (!icon.job.valid() || icon.job.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
            continue;
        try { icon.job.get(); } catch (...) {}
        auto tex = std::make_unique<nxui::Texture>();
        if (icon.decoded && icon.decoded->w > 0 &&
            tex->loadFromPixels(app().gpu(), app().renderer(), icon.decoded->rgba.data(), icon.decoded->w, icon.decoded->h))
            icon.tex = std::move(tex);
        else
            icon.failed = true;
        icon.decoded.reset();
    }
    const int first = std::max(0, static_cast<int>(s.scroll) - 1);
    for (int i = first; i < std::min(first + kRows + 3, static_cast<int>(s.shown.size())); ++i) {
        const auto& item = s.shown[static_cast<std::size_t>(i)];
        auto& icon = s.icons[item.id];
        icon.usedAt = m_time;
        if (icon.tex || icon.failed || icon.job.valid() || !m_core.threadPool().acceptingTasks())
            continue;
        icon.decoded = std::make_shared<IconStreamer::DecodedIcon>();
        try {
            icon.job = m_core.threadPool().submit([out = icon.decoded, id = item.id]() { CardsCatalog::decodeCardIcon(*out, id, {}, {}); });
        } catch (...) {
            icon.failed = true;
        }
    }
    if (s.icons.size() > 24)
        std::erase_if(s.icons, [this](const auto& e) { return m_time - e.second.usedAt > 1.f && !e.second.job.valid(); });
}

// A on a row: what can be done with it.
void CardsHomeActivity::storageMenu(int row) {
    auto& s = *m_storage;
    if (row < 0 || row >= static_cast<int>(s.shown.size()) || !m_userSelect)
        return;
    const StorageView::Item item = s.shown[static_cast<std::size_t>(row)];
    auto& t = nxui::I18n::instance();
    const auto show = [&](const std::string& body, std::vector<OverlayDialog::ButtonDef> buttons, int first) {
        m_audio.playSfx(Sfx::ModalShow);
        m_userSelect->show(item.title, body, std::move(buttons), first, {});
        focusManager().setFocus(m_userSelect.get());
    };
    if (cartInstallActive() && m_cartInstall.id == item.id) {
        show(installStatusText(), {{t.tr("cards.receive_go_on", "Continue"), []() {}, true},
                                   {t.tr("cards.usb_move_cancel", "Stop copy"), [this]() { cancelCartInstall(); }, true}}, 0);
        return;
    }
    if (isRunningCard(item.id)) {
        m_audio.playSfx(Sfx::ToggleOff);
        showToast(t.tr("cards.usb_close_first", "Close the game first"));
        return;
    }
    std::string where;
    const auto add = [&](const std::string& name, long long b) {
        if (b > 0) where += (where.empty() ? "" : "\n") + name + ": " + sizeText(b);
    };
    add(t.tr("cards.install_nand", "System memory"), item.memory);
    add(t.tr("cards.install_sd", "micro SD card"), item.sd);
    std::vector<OverlayDialog::ButtonDef> buttons;
    buttons.push_back({t.tr("button.cancel", "Cancel"), []() {}, true});
    if (item.path.empty()) {
        const auto move = [&](int storage, long long bytes, long long room, const std::string& label) {
            if (bytes <= 0) return;
            buttons.push_back({label, [this, item, storage, bytes, room]() {
                auto& i18n = nxui::I18n::instance();
                if (usbBusy()) {
                    showToast(i18n.tr("cards.send_busy", "Wait for the current copy to end"));
                } else if (room < bytes + (64ll << 20)) {
                    m_audio.playSfx(Sfx::ToggleOff);
                    showToast(i18n.tr("cards.install_no_space", "Not enough free space"));
                } else {
                    requestDaemonCopy(item.id, item.title, storage, 9);
                }
            }, true});
        };
        move(4, item.sd, s.memory.free, t.tr("cards.sto_to_memory", "Move to the console"));
        move(5, item.memory, s.sd.free, t.tr("cards.sto_to_sd", "Move to the micro SD"));
    }
    buttons.push_back({t.tr("button.delete", "Delete"), [this, id = item.id]() {
        auto& v = *m_storage;
        for (int i = 0; i < static_cast<int>(v.shown.size()); ++i)
            if (v.shown[static_cast<std::size_t>(i)].id == id) {
                storageDelete(i);
                break;
            }
    }, true});
    show(where, std::move(buttons), 0);
}

void CardsHomeActivity::storageDelete(int row) {
    const StorageView::Item item = m_storage->shown[static_cast<std::size_t>(row)];
    auto& t = nxui::I18n::instance();
    if (usbBusy()) {
        showToast(t.tr("cards.send_busy", "Wait for the current copy to end"));
        return;
    }
    std::vector<OverlayDialog::ButtonDef> buttons;
    buttons.push_back({t.tr("button.cancel", "Cancel"), []() {}, true});
    buttons.push_back({t.tr("button.delete", "Delete"), [this, item]() {
        if (item.path.empty()) {
            startDeleteSoftware(item.id, item.title, true);
            return;
        }
        // A ROM: all of its files (a disc has several) and its box art.
        std::error_code ec;
        bool ok = true;
        for (const auto& f : romFiles(item.path))
            ok = std::filesystem::remove(f, ec) && !ec && ok;
        const std::filesystem::path p(item.path);
        for (const char* ext : {".png", ".jpg"})
            std::filesystem::remove(p.parent_path() / "covers" / (p.stem().string() + ext), ec);
        switchu::commitSdCard("cards rom delete");
        DebugLog::log("[storage] rom delete %s: %s", item.path.c_str(), ok ? "ok" : "failed");
        auto& i18n = nxui::I18n::instance();
        if (!ok) {
            showToast(i18n.tr("cards.rom_delete_failed", "The ROM could not be deleted"));
        } else {
            m_catalog.forgetRom(item.path);
            m_catalog.rebuild(m_core.config());
            m_selected = std::clamp(m_selected, 0, std::max(0, m_catalog.count() - 1));
            m_scroll = static_cast<float>(m_selected);
            m_audio.playSfx(Sfx::ConfirmPositive);
            showToast(i18n.tr("cards.hb_deleted", "Deleted") + ": " + item.title);
        }
        if (m_storage) m_storage->again = true;
    }, true});
    m_audio.playSfx(Sfx::ModalShow);
    m_userSelect->show(t.tr("dialog.delete_game", "Delete game?"),
                       item.title + "  (" + sizeText(item.size()) + ")\n\n" +
                           t.tr("dialog.delete_keeps_saves", "Your saved games stay on the console."),
                       std::move(buttons), 0, {});
    focusManager().setFocus(m_userSelect.get());
}

void CardsHomeActivity::handleStorageInput(nxui::Input& in) {
    using B = nxui::Button;
    const auto keep = m_storage;
    auto& s = *keep;
    if ((m_userSelect && m_userSelect->isActive()) || (m_deleteProgress && m_deleteProgress->isActive())) {
        s.held = true; // a question over it
        return;
    }
    if (s.held)
        return; // updateStorage lets go once it has closed
    if (m_waitRelease) {
        if (!home::anyInputHeld(in))
            m_waitRelease = false;
        return;
    }
    const auto toTab = [&](int tab) {
        if (tab < 0 || tab >= kTabs || tab == s.tab)
            return;
        s.tab = tab;
        s.sel = 0;
        s.shown.clear();
        s.scroll = s.drawn = 0.f;
        s.filter();
        m_audio.playSfx(Sfx::PageChange);
    };
    const int n = static_cast<int>(s.shown.size());
    const float tx = in.touchX(), ty = in.touchY();
    if (in.touchDown()) {
        s.touching = kList.contains(tx, ty);
        s.dragging = false;
        s.touchY = ty;
        s.touchScroll = s.scroll;
    } else if (s.touching && in.isTouching()) {
        if (std::abs(ty - s.touchY) > 12.f)
            s.dragging = true;
        if (s.dragging)
            s.scroll = std::clamp(s.touchScroll + (s.touchY - ty) / kStep, 0.f, s.most());
    }
    if (in.touchUp()) {
        const bool dragged = s.dragging;
        s.touching = s.dragging = false;
        if (dragged) {
            s.scroll = std::round(s.scroll);
            s.sel = std::clamp(s.sel, static_cast<int>(s.scroll), std::max(0, std::min(n - 1, static_cast<int>(s.scroll) + kRows - 1)));
            return;
        }
        for (int i = 0; i < kTabs; ++i)
            if (s.tabs[i].contains(tx, ty)) {
                toTab(i);
                return;
            }
        if (kList.contains(tx, ty)) {
            for (int i = 0; i < n; ++i)
                if (s.row(i).contains(tx, ty)) {
                    s.sel = i;
                    s.follow();
                    storageMenu(i);
                    return;
                }
        } else if (!kPanel.contains(tx, ty)) {
            closeStorage(true);
        }
        return;
    }
    if (in.isDown(B::L) || in.isStep(B::DLeft) || in.isStep(B::LStickL))
        toTab(s.tab - 1);
    else if (in.isDown(B::R) || in.isStep(B::DRight) || in.isStep(B::LStickR))
        toTab(s.tab + 1);
    const int to = s.sel + (in.isStep(B::DUp) || in.isStep(B::LStickU) ? -1
                          : in.isStep(B::DDown) || in.isStep(B::LStickD) ? 1 : 0);
    if (to != s.sel && to >= 0 && to < static_cast<int>(s.shown.size())) {
        s.sel = to;
        s.follow();
        m_audio.playSfx(Sfx::Navigate);
    }
    if (in.isDown(B::B))
        closeStorage(true);
    else if (in.isDown(B::A) && !s.shown.empty())
        storageMenu(s.sel);
}

void CardsHomeActivity::drawStorage(nxui::Renderer& ren) {
    if (!m_storage)
        return;
    auto& s = *m_storage;
    const float a = motion::step(s.in, s.open);
    if (a <= 0.f)
        return;
    auto& t = nxui::I18n::instance();
    auto& tf = m_chrome.titleFont();
    auto& lf = m_chrome.labelFont();
    auto& sf = m_chrome.smallFont();
    const float rise = (1.f - a) * 20.f;
    const auto white = [&](float k) { return CardsChrome::kWhite.withAlpha(k * a); };
    const auto lowered = [rise](nxui::Rect r) { r.y += rise; return r; };
    const auto rightText = [&](nxui::Font& f, const std::string& str, float right, float cy, const nxui::Color& c) {
        m_chrome.textMid(ren, f, str, right - f.measure(str).x, cy, c);
    };
    const nxui::Rect panel = lowered(kPanel);
    drawGlassCard(ren, panel, 32.f, a);
    m_chrome.textMid(ren, tf, t.tr("cards.sto_title", "Manage storage"), panel.x + 34.f, panel.y + 34.f, white(1.f));

    // The three places, always in this order: what is used and what is left.
    // The ROMs are on the micro SD card: their part of it.
    StorageView::Room roms;
    int romCount = 0;
    for (const auto& i : s.items)
        if (!i.path.empty()) {
            roms.free += i.sd;
            ++romCount;
        }
    for (int k = 0; k < 3; ++k) {
        const auto& room = k == 0 ? s.memory : s.sd;
        const nxui::Rect r = lowered({92.f + static_cast<float>(k) * 370.f, 100.f, 356.f, 88.f});
        ren.drawRoundedRect(r, white(0.07f), 20.f);
        if (k == 0) m_chrome.drawConsoleIcon(ren, r.x + 38.f, r.y + 34.f, 24.f, -1.f, a);
        else if (k == 1) m_chrome.drawMicroSdIcon(ren, r.x + 38.f, r.y + 34.f, 38.f, a);
        else m_chrome.icon(ren, "pad", r.x + 38.f, r.y + 34.f, 36.f, white(0.95f));
        const float x0 = r.x + 74.f, x1 = r.right() - 20.f;
        m_chrome.textMid(ren, lf, k == 0 ? t.tr("cards.install_nand", "System memory") : k == 1 ? t.tr("cards.install_sd", "micro SD card") : std::string("ROMs"),
                         x0, r.y + 24.f, white(1.f));
        const double total = static_cast<double>(room.total);
        const float used = total <= 0.0 ? 0.f
            : std::clamp(static_cast<float>(k == 2 ? static_cast<double>(roms.free) / total : 1.0 - static_cast<double>(room.free) / total), 0.f, 1.f);
        const std::string says = k == 2 ? (s.read ? sizeText(roms.free) + "  \u00B7  " + std::to_string(romCount) : std::string())
                               : room.total > 0 ? sizeText(room.free) + " " + t.tr("cards.install_free", "free") + " " + t.tr("cards.sto_of", "of") + " " + sizeText(room.total)
                                                : std::string();
        if (!says.empty())
            m_chrome.textMid(ren, sf, m_chrome.fit(sf, says, x1 - x0), x0, r.y + 48.f, white(0.7f));
        const nxui::Rect bar{r.x + 20.f, r.y + 68.f, r.width - 40.f, 8.f};
        ren.drawRoundedRect(bar, white(0.14f), 4.f);
        if (used > 0.f) {
            const nxui::Color ink = k == 2 || used <= 0.85f ? CardsChrome::accent(1.f) : used > 0.95f ? nxui::Color(1.f, 0.45f, 0.42f, 1.f) : nxui::Color(1.f, 0.72f, 0.30f, 1.f);
            ren.drawRoundedRect({bar.x, bar.y, std::max(8.f, bar.width * used), bar.height}, ink.withAlpha(a), 4.f);
        }
    }

    // What the list shows.
    const std::string names[kTabs] = {t.tr("cards.sto_all", "All"), t.tr("cards.install_nand", "System memory"),
                                      t.tr("cards.install_sd", "micro SD card"), "ROMs"};
    float tx = 92.f;
    for (int i = 0; i < kTabs; ++i) {
        const float w = sf.measure(names[i]).x + 40.f;
        const nxui::Rect r = lowered({tx, 202.f, w, 36.f});
        s.tabs[i] = r;
        ren.drawRoundedRect(r, i == s.tab ? CardsChrome::accent(0.9f * a) : white(0.08f), 18.f);
        m_chrome.textMid(ren, sf, names[i], r.x + 20.f, r.y + 18.f, white(i == s.tab ? 1.f : 0.75f));
        tx += w + 10.f;
    }
    if (s.read && !s.shown.empty()) {
        long long sum = 0;
        for (const auto& i : s.shown) sum += s.tab == 1 ? i.memory : s.tab == 2 ? i.sd : i.size();
        rightText(sf, std::to_string(s.shown.size()) + "  \u00B7  " + sizeText(sum), 1188.f, 220.f + rise, white(0.65f));
    }

    const nxui::Rect list = lowered(kList);
    const auto middle = [&](nxui::Font& f, const std::string& text, float dy, float k) {
        m_chrome.textMid(ren, f, text, 640.f - f.measure(text).x * 0.5f, list.y + list.height * 0.5f + dy, white(k));
    };
    if (!s.read) {
        middle(lf, t.tr("cards.sto_reading", "Calculating space"), -16.f, 1.f);
        const int count = std::max(1, s.shared->count.load());
        const nxui::Rect bar{500.f, list.y + list.height * 0.5f + 18.f, 280.f, 6.f};
        ren.drawRoundedRect(bar, white(0.16f), 3.f);
        ren.drawRoundedRect({bar.x, bar.y, std::max(6.f, bar.width * std::min(1.f, static_cast<float>(s.shared->done.load()) / static_cast<float>(count))), 6.f},
                            CardsChrome::accent(a), 3.f);
    } else if (s.shown.empty()) {
        middle(lf, t.tr("cards.sto_empty", "Nothing here"), 0.f, 0.6f);
    }
    ren.pushClipRect({list.x - 6.f, list.y - 6.f, list.width + 12.f, list.height + 4.f});
    for (int i = std::max(0, static_cast<int>(s.drawn) - 1); i < static_cast<int>(s.shown.size()); ++i) {
        const nxui::Rect r = lowered(s.row(i));
        if (r.y > list.bottom())
            break;
        const auto& item = s.shown[static_cast<std::size_t>(i)];
        const bool chosen = i == s.sel;
        ren.drawRoundedRect(r, white(chosen ? 0.18f : 0.06f), 18.f);
        if (chosen)
            ren.drawRoundedRectOutline(r.expanded(2.f), CardsChrome::accent((0.8f + 0.2f * std::sin(m_time * 5.f)) * a), 20.f, 2.5f);
        const nxui::Rect pic{r.x + 10.f, r.y + 8.f, 48.f, 48.f};
        const auto icon = s.icons.find(item.id);
        if (icon != s.icons.end() && icon->second.tex)
            ren.drawTextureRounded(icon->second.tex.get(), pic, 10.f, white(1.f));
        else
            ren.drawRoundedRect(pic, white(0.12f), 10.f);
        // Where it is, and how much.
        const float cy = r.y + r.height * 0.5f;
        const long long bytes = s.tab == 1 ? item.memory : s.tab == 2 ? item.sd : item.size();
        const std::string size = sizeText(bytes);
        rightText(lf, size, r.right() - 22.f, cy, white(1.f));
        float x1 = r.right() - 150.f;
        if (item.memory > 0) {
            m_chrome.drawConsoleIcon(ren, x1, cy, 17.f, -1.f, 0.85f * a);
            x1 -= 46.f;
        }
        if (item.sd > 0) {
            m_chrome.drawMicroSdIcon(ren, x1 + (item.memory > 0 ? 4.f : 0.f), cy, 28.f, 0.85f * a);
            x1 -= 42.f;
        }
        const float x0 = r.x + 74.f, room = x1 - x0;
        const bool busy = cartInstallActive() && m_cartInstall.id == item.id;
        const nxui::Color ink = white(1.f);
        if (chosen) m_chrome.textMarquee(ren, lf, item.title, x0, cy - (busy ? 10.f : 0.f), room, ink);
        else m_chrome.textMid(ren, lf, m_chrome.fit(lf, item.title, room), x0, cy - (busy ? 10.f : 0.f), ink);
        if (busy) {
            const float p = std::clamp(cartInstallFraction(), 0.f, 1.f);
            const nxui::Rect bar{x0, cy + 14.f, room * 0.45f, 5.f};
            ren.drawRoundedRect(bar, white(0.2f), 2.5f);
            ren.drawRoundedRect({bar.x, bar.y, std::max(5.f, bar.width * p), 5.f}, CardsChrome::kInstallInk.withAlpha(a), 2.5f);
            m_chrome.textWords(ren, sf, installStatusText(), bar.right() + 16.f, cy + 16.f, white(0.75f));
        }
    }
    ren.popClipRect();
    if (s.most() > 0.f) {
        const float h = list.height - 8.f, part = static_cast<float>(kRows) / static_cast<float>(s.shown.size());
        const float bar = std::max(30.f, h * part);
        ren.drawRoundedRect({1200.f, list.y + (h - bar) * s.drawn / s.most(), 4.f, bar}, white(0.35f), 2.f);
    }
    std::vector<ui::glyph::ActionHint> hints;
    hints.push_back({ui::glyph::button(nxui::Button::L) + ui::glyph::button(nxui::Button::R), t.tr("cards.sto_change", "Filter")});
    if (!s.shown.empty())
        hints.push_back({ui::glyph::button(nxui::Button::A), t.tr("cards.options_btn", "Options")});
    hints.push_back({ui::glyph::button(nxui::Button::B), t.tr("hint.back", "Back")});
    ui::glyph::drawHintBar(ren, m_fontIcons, sf, hints, 1200.f, 664.f, a);
}

#endif

} // namespace cards
