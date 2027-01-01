// CardsHomeActivity, Settings › Updates (version 1.1): Prisma HOME and the
// homebrew in one place, drawn inside the section (CardsSheet::Panel). It was
// two windows, each behind a row. On the left what there is; on the right the
// details of what is chosen: what is new in Prisma HOME, or the homebrew list.

#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsHomeShared.hpp"
#include "cards/TouchScroll.hpp"
#include "core/ButtonGlyph.hpp"
#include "core/DebugLog.hpp"
#include "core/UpdateSource.hpp"
#include "home/HomeCore.hpp"
#include "net/NetService.hpp"
#include <nlohmann/json.hpp>
#include <nxui/core/I18n.hpp>
#include <nxui/core/ThreadPool.hpp>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <mutex>
#include <utility>

namespace cards {

namespace {

constexpr float kAgain = 600.f;     // looked at less than this ago: not asked again by itself
constexpr float kSettle = 0.6f;     // only passing by the section asks for nothing
constexpr float kLeftW = 396.f, kHeadH = 132.f, kItemH = 56.f, kItemStep = 64.f;
constexpr float kNoteLine = 30.f, kEntryH = 62.f, kEntryStep = 68.f;
constexpr float kCardHead = 62.f;   // the title of the card on the right
enum Item { kPrisma, kHomebrew, kAuto, kItemCount };
const nxui::Color kWarn(1.f, 0.72f, 0.30f, 1.f);

nxui::Rect headRect(const nxui::Rect& a) { return {a.x, a.y, kLeftW, kHeadH}; }
nxui::Rect itemRect(const nxui::Rect& a, int i) {
    return {a.x, a.y + kHeadH + 14.f + static_cast<float>(i) * kItemStep, kLeftW, kItemH};
}
nxui::Rect cardRect(const nxui::Rect& a) { return {a.x + kLeftW + 16.f, a.y, a.width - kLeftW - 16.f, a.height}; }
nxui::Rect listRect(const nxui::Rect& a) {
    const nxui::Rect c = cardRect(a);
    return {c.x + 12.f, c.y + kCardHead + 8.f, c.width - 24.f, c.height - kCardHead - 20.f};
}

std::string mbText(std::uint64_t bytes) {
    char text[32];
    std::snprintf(text, sizeof(text), "%.1f MB", static_cast<double>(bytes) / 1e6);
    return text;
}

// The groups of a version's notes, as the commit writes them: 0 new, 1
// better, 2 fixed, -1 any other line.
int noteGroup(std::string l) {
    if (!l.empty() && l.back() == ':') l.pop_back();
    return l == "Nuevo" || l == "New" ? 0 : l == "Mejorado" || l == "Improved" ? 1 : l == "Corregido" || l == "Fixed" ? 2 : -1;
}

} // namespace

struct CardsHomeActivity::Updates {
    struct Release { int build; std::string date, body, version; };
    // What the worker leaves for the frame.
    struct Shared {
        std::mutex mutex;
        std::atomic<bool> busy{false};
        bool done = false, failed = false;
        std::vector<Release> releases;
    };
    struct Line { std::string text; int style; }; // 0 heading, 1 text, 2 a point, 3 its next lines, 10-12 a group
    std::shared_ptr<Shared> shared = std::make_shared<Shared>();
    float shownAt = -1.f;         // since when it is on screen, -1 it is not
    float askedAt = -10000.f;
    int focus = kPrisma;
    bool inCard = false;          // the controller is in the details
    int entry = 0;                // homebrew: the row chosen
    std::vector<Line> lines;      // the notes, laid out once for the card's width
    bool laidOut = false;
    nxui::Rect area{353.f, 24.f, 876.f, 620.f}; // CardsSheet::panelArea, as wide as it was drawn last
    float linesW = 0.f;           // the width `lines` were laid out for
    float scroll = 0.f, scrollTo = 0.f, most = 0.f; // most: how far down it goes, from the last frame
    TouchScroll finger;           // they go with it, and glide after it (4.8)
    bool free = false;            // where the finger left them, not where the chosen one is

    void letGo() { finger.stop(); free = false; }
    void choose(int item) {
        if ((focus == kHomebrew) != (item == kHomebrew)) {
            letGo();
            scroll = scrollTo = 0.f; // other details
        }
        focus = item;
    }
};

bool CardsHomeActivity::updatesShown() const { return m_sheet.sectionKey() == "updates"; }

void CardsHomeActivity::openUpdates(bool homebrew) {
    m_audio.playSfx(Sfx::ModalShow);
    if (!m_updates)
        m_updates = std::make_shared<Updates>();
    m_updates->choose(homebrew ? kHomebrew : kPrisma);
    m_updates->inCard = homebrew;
    m_updates->entry = 0;
    openSettingsSection("updates");
}

// The notes of the last versions (the workflow writes them from the commit).
void CardsHomeActivity::loadReleaseNotes() {
    auto shared = m_updates->shared;
    if (shared->busy || !m_core.threadPool().acceptingTasks())
        return;
    net::NetService* service = &m_core.net();
    shared->busy = true;
    try {
        (void)m_core.threadPool().submit([shared, service]() {
            std::vector<Updates::Release> got;
            bool failed = true;
            try {
                const updates::Reply res = updates::releases(updateAsker(service), updates::readCode());
                if (res.error.empty() && res.status == 200) {
                    const auto json = nlohmann::json::parse(res.body);
                    if (json.is_array()) {
                        for (const auto& r : json) {
                            if (!r.is_object()) continue;
                            const auto text = [&r](const char* key) {
                                return r.contains(key) && r[key].is_string() ? r[key].get<std::string>() : std::string();
                            };
                            const int build = updates::buildOfTag(text("tag_name"));
                            if (build <= 0) continue;
                            const std::string when = text("published_at");
                            const std::string date = when.size() >= 10 ? when.substr(8, 2) + "/" + when.substr(5, 2) : std::string();
                            got.push_back({build, date, text("body"), versionOfTitle(text("name"))});
                        }
                        failed = false;
                    }
                } else {
                    DebugLog::log("[updates] notes: HTTP %d %s", res.status, res.error.c_str());
                }
            } catch (const std::exception& e) {
                DebugLog::log("[updates] notes: %s", e.what());
            } catch (...) {
            }
            std::sort(got.begin(), got.end(), [](const auto& a, const auto& b) { return a.build > b.build; });
            std::lock_guard<std::mutex> lock(shared->mutex);
            if (!failed)
                shared->releases = std::move(got); // offline now: the ones read before stay
            shared->failed = failed && shared->releases.empty();
            shared->done = true;
            shared->busy = false;
        });
    } catch (...) {
        std::lock_guard<std::mutex> lock(shared->mutex);
        shared->busy = false;
        shared->done = true;
        shared->failed = shared->releases.empty();
    }
}

void CardsHomeActivity::refreshReleaseNotes() {
    if (!m_updates) return;
    m_updates->askedAt = m_time;
    m_updates->laidOut = false;
    loadReleaseNotes();
}

void CardsHomeActivity::updateUpdates(float dt) {
    if (!updatesShown()) {
        if (m_updates) {
            m_updates->shownAt = -1.f;
            m_updates->inCard = false;
            m_updates->letGo();
        }
        return;
    }
    if (!m_updates)
        m_updates = std::make_shared<Updates>();
    Updates& u = *m_updates;
    if (u.shownAt < 0.f)
        u.shownAt = m_time;
    if (!m_sheet.isClosing() && m_time - u.shownAt >= kSettle && m_time - u.askedAt >= kAgain) {
        u.askedAt = m_time;
        const SysUpdateState st = sysUpdateState();
        if (st != SysUpdateState::Downloading && st != SysUpdateState::Ready && st != SysUpdateState::Checking)
            checkSystemUpdate(false);
        u.laidOut = false; // once they are here
        loadReleaseNotes();
        if (!homebrewStatus().known && homebrewStatus().phase == HbStatus::Phase::Idle)
            checkHomebrewUpdates(false, false);
    }
    if (u.finger.held() ? u.finger.moved() : u.finger.glide(dt, u.scroll, u.most)) {
        u.scrollTo = u.scroll;
        if (u.focus == kHomebrew) { // the chosen one, one of those in sight
            const float view = listRect(u.area).height;
            const int first = static_cast<int>(std::ceil(u.scroll / kEntryStep - 0.1f)), last = static_cast<int>((u.scroll + view - kEntryH) / kEntryStep + 0.1f);
            u.entry = std::clamp(std::clamp(u.entry, first, std::max(first, last)), 0, std::max(0, homebrewEntries() - 1));
        }
    } else {
        u.scroll += (u.scrollTo - u.scroll) * (1.f - std::exp(-dt * 16.f));
    }
}

// "Update all" (with two or more), each one, and "Check again".
int CardsHomeActivity::homebrewEntries() const {
    const int n = homebrewUpdateCount();
    return homebrewStatus().phase != HbStatus::Phase::Idle ? 0 : n + (n > 1 ? 1 : 0) + 1;
}

void CardsHomeActivity::pressHomebrewEntry(int entry) {
    if (entry < 0 || entry >= homebrewEntries())
        return;
    m_audio.playSfx(Sfx::Activate);
    const int n = homebrewUpdateCount();
    const int first = n > 1 ? 1 : 0;
    if (entry == homebrewEntries() - 1) {
        if (!m_core.net().online())
            showToast(nxui::I18n::instance().tr("cards.hb_offline", "No Internet connection"));
        else
            checkHomebrewUpdates(true, true);
        return;
    }
    std::vector<std::string> paths;
    for (int i = 0; i < n; ++i)
        if (entry < first || i == entry - first)
            paths.push_back(m_hbPending[static_cast<std::size_t>(i)].app.path);
    installHomebrewUpdates(std::move(paths));
}

void CardsHomeActivity::pressUpdatesItem(int item) {
    Updates& u = *m_updates;
    u.choose(item);
    if (item == kPrisma) {
        const SysUpdateState st = sysUpdateState();
        if (st == SysUpdateState::Checking || st == SysUpdateState::Downloading || st == SysUpdateState::Ready)
            return;
        m_audio.playSfx(Sfx::Activate);
        if (st == SysUpdateState::Checked && sysUpdateLatest() > localBuild()) {
            startSystemUpdate();
        } else if (st == SysUpdateState::NeedsCode) {
            typeUpdateCode();
        } else {
            checkSystemUpdate(true);
            refreshReleaseNotes();
        }
    } else if (item == kHomebrew) {
        u.inCard = true;
        u.entry = 0;
        m_audio.playSfx(Sfx::Navigate);
    } else {
        auto& c = m_core.config().cards;
        c.autoUpdateCheck = !c.autoUpdateCheck;
        saveConfig("cards auto update");
        m_audio.playSfx(c.autoUpdateCheck ? Sfx::Activate : Sfx::ToggleOff);
    }
}

bool CardsHomeActivity::handleUpdatesInput(nxui::Input& in) {
    using B = nxui::Button;
    if (!m_updates)
        return false;
    Updates& u = *m_updates;
    const bool up = in.isStep(B::DUp) || in.isStep(B::LStickU), down = in.isStep(B::DDown) || in.isStep(B::LStickD);
    const bool left = in.isStep(B::DLeft) || in.isStep(B::LStickL), right = in.isStep(B::DRight) || in.isStep(B::LStickR);
    const float tx = in.touchX(), ty = in.touchY();
    const bool homebrew = u.focus == kHomebrew;
    const int entries = homebrewEntries();

    // A finger: a row, an entry, or the details dragged.
    if (in.touchDown()) {
        if (cardRect(u.area).contains(tx, ty)) u.finger.down(ty, m_time);
        else u.finger.stop();
        return true;
    }
    if (in.isTouching()) {
        if (u.finger.drag(ty, m_time, u.scroll, u.most)) u.free = true;
        return true;
    }
    if (in.touchUp()) {
        if (u.finger.up(m_time) || !in.tapped())
            return true; // it was moving them
        for (int i = 0; i < kItemCount; ++i)
            if (itemRect(u.area, i).contains(tx, ty)) {
                u.inCard = false;
                pressUpdatesItem(i);
                return true;
            }
        const nxui::Rect list = listRect(u.area);
        if (homebrew && list.contains(tx, ty)) {
            const int i = static_cast<int>((ty - list.y + u.scroll) / kEntryStep);
            if (i >= 0 && i < entries) {
                u.inCard = true;
                u.entry = i;
                pressHomebrewEntry(i);
            }
        }
        return true;
    }

    if (u.inCard) {
        if (left || in.isDown(B::B)) {
            u.inCard = false;
            m_audio.playSfx(Sfx::Navigate);
            return true;
        }
        if (homebrew) {
            u.entry = std::clamp(u.entry, 0, std::max(0, entries - 1));
            const int to = std::clamp(u.entry + (down ? 1 : 0) - (up ? 1 : 0), 0, std::max(0, entries - 1));
            if (to != u.entry) {
                u.entry = to;
                u.letGo();
                m_audio.playSfx(Sfx::Navigate);
            }
            // The one chosen stays in sight.
            const float top = static_cast<float>(u.entry) * kEntryStep, view = listRect(u.area).height;
            if (!u.free) u.scrollTo = std::clamp(std::clamp(u.scrollTo, top + kEntryH - view, top), 0.f, std::max(0.f, u.most));
            if (in.isDown(B::A))
                pressHomebrewEntry(u.entry);
        } else if (up || down) {
            u.letGo();
            u.scrollTo = std::clamp(u.scrollTo + (down ? 60.f : -60.f), 0.f, u.most);
        }
        return true;
    }
    // The right stick reads the notes from anywhere.
    if (std::abs(in.rightStickY()) > 0.3f) {
        u.letGo();
        u.scrollTo = std::clamp(u.scrollTo - in.rightStickY() * 14.f, 0.f, u.most);
    }
    if (in.isDown(B::B) || left)
        return false;
    const int to = std::clamp(u.focus + (down ? 1 : 0) - (up ? 1 : 0), 0, kItemCount - 1);
    if (to != u.focus) {
        u.choose(to);
        m_audio.playSfx(Sfx::Navigate);
    }
    if (right && (homebrew || u.most > 0.f)) {
        u.inCard = true;
        u.entry = 0;
        m_audio.playSfx(Sfx::Navigate);
    } else if (in.isDown(B::A)) {
        pressUpdatesItem(u.focus);
    }
    return true;
}

void CardsHomeActivity::drawUpdates(nxui::Renderer& ren, const nxui::Rect& area, float a, bool inIt) {
    if (!m_updates || a <= 0.f)
        return;
    Updates& u = *m_updates;
    const bool still = u.area.x == area.x; // the places are not opening or shrinking
    u.area = {area.x, m_sheet.panelArea().y, area.width, area.height}; // where a finger finds it: at rest
    auto& t = nxui::I18n::instance();
    auto& lf = m_chrome.labelFont();
    auto& sf = m_chrome.smallFont();
    const nxui::Color white = CardsChrome::kWhite;
    const nxui::Color soft(0.80f, 0.83f, 0.90f, 1.f);
    const float pulse = 0.8f + 0.2f * std::sin(m_time * 5.f);
    auto centred = [&](nxui::Font& f, const std::string& str, float cx, float cy, const nxui::Color& c) {
        m_chrome.textMid(ren, f, str, cx - f.measure(str).x * 0.5f, cy, c);
    };
    const int installed = localBuild();
    const SysUpdateState st = sysUpdateState();
    const bool newer = sysUpdateLatest() > installed;
    const HbStatus hb = homebrewStatus();
    const int pending = homebrewUpdateCount();

    // What is installed, or what there is to install, how big it is and how it goes.
    {
        const nxui::Rect hd = headRect(area);
        ren.drawRoundedRect(hd, {1.f, 1.f, 1.f, 0.07f * a}, 24.f);
        m_chrome.icon(ren, "prisma", hd.x + 66.f, hd.y + 66.f, 84.f, white.withAlpha(a));
        const float hx = hd.x + 126.f, hw = hd.right() - 20.f - hx;
        const bool offer = newer && st != SysUpdateState::Checking;
        m_chrome.textMid(ren, lf, m_chrome.fit(lf, prismaName(offer ? sysUpdateVersion() : localVersion()), hw), hx,
                         hd.y + 43.f, white.withAlpha(a));
        std::string sub, more;
        nxui::Color sc = soft;
        if (st == SysUpdateState::Checking) {
            sub = t.tr("cards.sysupd_checking", "Checking...");
        } else if (st == SysUpdateState::Downloading) {
            sub = t.tr("cards.sysupd_dl", "Downloading") + "  \u00B7  " +
                  std::to_string(static_cast<int>(sysUpdateProgress() * 100.f)) + " %";
        } else if (st == SysUpdateState::Ready) {
            sub = t.tr("cards.sysupd_ready", "Ready: restarting");
            sc = CardsChrome::kGreen;
        } else if (st == SysUpdateState::NeedsCode) {
            sub = sysUpdateWrongCode() ? t.tr("cards.sysupd_code_no", "Incorrect code") : t.tr("cards.sysupd_code_missing", "Code needed");
            sc = kWarn;
        } else if (st == SysUpdateState::Failed) {
            sub = newer ? t.tr("cards.sysupd_failed_short", "The download did not finish")
                        : t.tr("cards.sysupd_unknown", "Could not be checked");
            more = t.tr("cards.sysupd_try_net", "Check the connection");
            sc = kWarn;
        } else if (newer) {
            sub = sysUpdateSize() > 0 ? mbText(sysUpdateSize()) : t.tr("cards.sysupd_available", "Update available");
            if (!localVersion().empty())
                more = t.tr("cards.sysupd_you_have", "You have version") + " " + localVersion();
        } else if (st == SysUpdateState::Checked) {
            sub = t.tr("cards.sysupd_up_to_date", "Up to date");
            sc = CardsChrome::kGreen;
        } else {
            sub = t.tr("cards.sysupd_not_checked", "Not checked");
        }
        m_chrome.textMid(ren, sf, m_chrome.fit(sf, sub, hw), hx, hd.y + 73.f, sc.withAlpha(0.9f * a));
        if (st == SysUpdateState::Downloading) {
            const nxui::Rect bar{hx, hd.y + 95.f, hw, 8.f};
            ren.drawRoundedRect(bar, {1.f, 1.f, 1.f, 0.14f * a}, 4.f);
            ren.drawRoundedRect({bar.x, bar.y, std::max(8.f, bar.width * sysUpdateProgress()), bar.height}, CardsChrome::accent(a), 4.f);
        } else if (!more.empty()) {
            m_chrome.textMid(ren, sf, m_chrome.fit(sf, more, hw), hx, hd.y + 100.f, soft.withAlpha(0.7f * a));
        }
    }

    // The rows under it.
    for (int i = 0; i < kItemCount; ++i) {
        const nxui::Rect r = itemRect(area, i);
        const bool sel = u.focus == i;
        ren.drawRoundedRect(r, {1.f, 1.f, 1.f, (sel && inIt ? 0.18f : 0.07f) * a}, 18.f);
        if (sel && inIt && !u.inCard)
            ren.drawRoundedRectOutline(r.expanded(2.f), CardsChrome::accent(pulse * a), 20.f, 2.5f);
        const float cy = r.y + r.height * 0.5f;
        float end = r.right() - 20.f;
        std::string label;
        float ia = a;
        if (i == kPrisma) {
            const bool busy = st == SysUpdateState::Checking || st == SysUpdateState::Downloading || st == SysUpdateState::Ready;
            label = st == SysUpdateState::Downloading || st == SysUpdateState::Ready
                        ? t.tr("cards.sysupd_downloading", "Downloading update...")
                  : st == SysUpdateState::NeedsCode ? t.tr("cards.sysupd_code_enter", "Enter code")
                  : st == SysUpdateState::Checked && newer ? t.tr("cards.sysupd_install", "Download and install")
                                                           : t.tr("cards.sysupd_check", "Check for updates");
            if (busy) ia *= 0.45f;
        } else if (i == kHomebrew) {
            label = "Homebrew";
            const std::string value = hb.phase == HbStatus::Phase::Checking ? t.tr("cards.sysupd_checking", "Checking...")
                                    : hb.phase == HbStatus::Phase::Installing ? std::to_string(hb.done) + "/" + std::to_string(hb.total)
                                    : pending == 1 ? "1 " + t.tr("cards.hb_available_one", "available")
                                    : pending > 1 ? std::to_string(pending) + " " + t.tr("cards.hb_available_short", "available") : std::string();
            m_chrome.textMid(ren, lf, "\u203A", end - lf.measure("\u203A").x, cy - 2.f, white.withAlpha(0.6f * a));
            end -= lf.measure("\u203A").x + 12.f;
            m_chrome.textMid(ren, sf, value, end - sf.measure(value).x, cy,
                             (pending > 0 ? CardsChrome::accent(1.f) : white.withAlpha(0.62f)).withAlpha(a));
            end -= sf.measure(value).x + 16.f;
        } else {
            label = t.tr("cards.sysupd_auto_short", "Check automatically");
            const bool on = m_core.config().cards.autoUpdateCheck;
            const nxui::Rect pill{r.right() - 74.f, cy - 16.f, 56.f, 32.f};
            ren.drawRoundedRect(pill, on ? CardsChrome::kGreen.withAlpha(a) : nxui::Color(1.f, 1.f, 1.f, 0.22f * a), 16.f);
            ren.drawCircle({on ? pill.right() - 16.f : pill.x + 16.f, cy}, 12.5f, white.withAlpha(a), 28);
            end = pill.x - 12.f;
        }
        m_chrome.textMid(ren, lf, m_chrome.fit(lf, label, end - r.x - 20.f), r.x + 20.f, cy, white.withAlpha(ia));
    }

    // The details.
    const nxui::Rect card = cardRect(area), list = listRect(area);
    ren.drawRoundedRect(card, {1.f, 1.f, 1.f, 0.06f * a}, 24.f);
    if (u.inCard && inIt && u.focus != kHomebrew)
        ren.drawRoundedRectOutline(card.expanded(2.f), CardsChrome::accent(pulse * a), 26.f, 2.5f);
    const float x0 = card.x + 26.f, x1 = card.right() - 26.f, mid = card.x + card.width * 0.5f;
    const bool homebrew = u.focus == kHomebrew;
    m_chrome.textMid(ren, lf, homebrew ? std::string("Homebrew") : t.tr("cards.sysupd_read_notes", "What's new"), x0, card.y + 34.f,
                     white.withAlpha(a));
    ren.drawRect({x0, card.y + kCardHead, x1 - x0, 1.f}, {1.f, 1.f, 1.f, 0.10f * a});
    float content = 0.f;
    if (homebrew) {
        if (hb.phase != HbStatus::Phase::Idle) {
            const bool installing = hb.phase == HbStatus::Phase::Installing;
            centred(lf, installing ? t.tr("cards.hb_installing", "Updating...") : t.tr("cards.hb_checking", "Checking for updates..."),
                    mid, card.y + 230.f, white.withAlpha(a));
            const float k = installing ? hb.progress : hb.total > 0 ? static_cast<float>(hb.done) / static_cast<float>(hb.total) : 0.f;
            const nxui::Rect bar{mid - 150.f, card.y + 262.f, 300.f, 8.f};
            ren.drawRoundedRect(bar, {1.f, 1.f, 1.f, 0.14f * a}, 4.f);
            ren.drawRoundedRect({bar.x, bar.y, std::max(8.f, bar.width * std::clamp(k, 0.f, 1.f)), bar.height}, CardsChrome::accent(a), 4.f);
            if (hb.total > 0)
                centred(sf, std::to_string(hb.done) + " / " + std::to_string(hb.total), mid, card.y + 298.f, soft.withAlpha(0.75f * a));
        } else {
            if (pending == 0)
                m_chrome.textMid(ren, sf, hb.known ? t.tr("cards.hb_none", "Everything is up to date") : t.tr("cards.hb_never", "Not checked"),
                                 x1 - sf.measure(hb.known ? t.tr("cards.hb_none", "Everything is up to date") : t.tr("cards.hb_never", "Not checked")).x,
                                 card.y + 34.f, (hb.known ? CardsChrome::kGreen : soft).withAlpha(0.9f * a));
            const int n = homebrewEntries(), first = pending > 1 ? 1 : 0;
            content = static_cast<float>(n) * kEntryStep - (kEntryStep - kEntryH);
            ren.pushClipRect({list.x - 4.f, list.y - 4.f, list.width + 8.f, list.height + 8.f});
            for (int i = 0; i < n; ++i) {
                const nxui::Rect r{list.x, list.y + static_cast<float>(i) * kEntryStep - u.scroll, list.width, kEntryH};
                if (r.bottom() < list.y - 4.f || r.y > list.bottom() + 4.f)
                    continue;
                const bool sel = u.inCard && inIt && u.entry == i;
                ren.drawRoundedRect(r, {1.f, 1.f, 1.f, (sel ? 0.16f : 0.06f) * a}, 16.f);
                if (sel)
                    ren.drawRoundedRectOutline(r.expanded(-1.f), CardsChrome::accent(pulse * a), 15.f, 2.5f);
                const float cy = r.y + r.height * 0.5f;
                if (i >= first && i < first + pending) {
                    const HbPending& p = m_hbPending[static_cast<std::size_t>(i - first)];
                    const std::string go = t.tr("cards.hb_update_one", "Update");
                    const float w = sf.measure(go).x + 28.f;
                    const nxui::Rect pill{r.right() - 14.f - w, cy - 16.f, w, 32.f};
                    ren.drawRoundedRect(pill, CardsChrome::accent((sel ? 0.95f : 0.22f) * a), 16.f);
                    m_chrome.textMid(ren, sf, go, pill.x + 14.f, cy, white.withAlpha(a));
                    const float w0 = pill.x - r.x - 30.f;
                    m_chrome.textMid(ren, lf, m_chrome.fit(lf, p.app.name.empty() ? p.app.path : p.app.name, w0), r.x + 18.f, cy - 12.f,
                                     white.withAlpha(a));
                    m_chrome.textMid(ren, sf, m_chrome.fit(sf, (p.app.version.empty() ? std::string("?") : p.app.version) + "  \u2192  " + p.offer.latest, w0),
                                     r.x + 18.f, cy + 14.f, soft.withAlpha(0.75f * a));
                } else {
                    std::string label = t.tr("cards.hb_check_again", "Check again");
                    if (i < first) {
                        label = t.tr("cards.hb_update_all", "Update all ({n})");
                        if (const auto at = label.find("{n}"); at != std::string::npos) label.replace(at, 3, std::to_string(pending));
                    }
                    centred(lf, label, r.x + r.width * 0.5f, cy, CardsChrome::accent(1.f).withAlpha(a));
                }
            }
            ren.popClipRect();
        }
    } else {
        bool done, failed;
        {
            std::lock_guard<std::mutex> lock(u.shared->mutex);
            done = u.shared->done;
            failed = u.shared->failed;
            if (still && u.linesW != list.width) u.laidOut = false; // for the new width, once it has settled
            if (done && !u.laidOut && !u.shared->busy) {
                u.laidOut = true;
                u.linesW = list.width;
                u.lines.clear();
                const auto& releases = u.shared->releases;
                // Those after the installed one; if there are none, the installed one.
                std::vector<const Updates::Release*> shown;
                for (const auto& r : releases)
                    if (r.build > installed) shown.push_back(&r);
                if (shown.empty())
                    for (const auto& r : releases)
                        if (r.build == installed) shown.push_back(&r);
                if (shown.empty() && !releases.empty())
                    shown.push_back(&releases.front());
                const float width = x1 - x0 - 14.f;
                for (const auto* r : shown) {
                    // Which version each part is of, only when there are several.
                    if (shown.size() > 1) {
                        std::string head = r->version.empty() ? t.tr("cards.sysupd_earlier", "Earlier version")
                                                              : t.tr("cards.sysupd_version", "Version") + " " + r->version;
                        if (!r->date.empty()) head += "  \u00B7  " + r->date;
                        if (!u.lines.empty()) u.lines.push_back({std::string(), 1});
                        u.lines.push_back({head, 0});
                    }
                    // The first line only names the version: with points under it, it is not news.
                    bool title = r->body.find("\n- ") != std::string::npos;
                    std::size_t at = 0;
                    while (at <= r->body.size()) {
                        std::size_t end = r->body.find('\n', at);
                        if (end == std::string::npos) end = r->body.size();
                        std::string l = r->body.substr(at, end - at);
                        at = end + 1;
                        while (!l.empty() && (l.back() == '\r' || l.back() == ' ')) l.pop_back();
                        l.erase(0, std::min(l.find_first_not_of(' '), l.size()));
                        if (l.empty())
                            continue;
                        const bool point = l.rfind("- ", 0) == 0 || l.rfind("* ", 0) == 0;
                        if (std::exchange(title, false) && !point && noteGroup(l) < 0)
                            continue;
                        if (const int group = noteGroup(l); group >= 0) {
                            if (!u.lines.empty() && u.lines.back().style != 0) u.lines.push_back({std::string(), 1});
                            u.lines.push_back({group == 0 ? t.tr("cards.sysupd_new_things", "New")
                                               : group == 1 ? t.tr("cards.sysupd_better", "Improved")
                                                            : t.tr("cards.sysupd_fixed", "Fixed"), 10 + group});
                            continue;
                        }
                        // The commit's attribution lines are not news (older versions still carry them).
                        if (l.rfind("Co-Authored-By:", 0) == 0 || l.rfind("Claude-Session:", 0) == 0 || l.rfind("Signed-off-by:", 0) == 0)
                            continue;
                        if (point) l.erase(0, 2);
                        const auto parts = m_chrome.wrap(sf, l, point ? width - 22.f : width, 12);
                        for (std::size_t p = 0; p < parts.size(); ++p)
                            u.lines.push_back({parts[p], point ? (p == 0 ? 2 : 3) : 1});
                    }
                }
            }
        }
        if (u.lines.empty()) {
            centred(sf, !done ? t.tr("cards.sysupd_notes_loading", "Loading what's new...")
                      : failed ? t.tr("cards.sysupd_notes_failed", "What's new could not be loaded")
                               : t.tr("cards.sysupd_notes_none", "This version has no notes"),
                    mid, card.y + card.height * 0.5f, white.withAlpha(0.55f * a));
        }
        content = static_cast<float>(u.lines.size()) * kNoteLine;
        ren.pushClipRect({card.x, list.y - 4.f, card.width, list.height + 8.f});
        float ly = list.y + 14.f - u.scroll;
        for (const auto& l : u.lines) {
            if (ly > list.y - 30.f && ly < list.bottom() + 30.f && !l.text.empty()) {
                if (l.style == 0) {
                    m_chrome.textMid(ren, sf, l.text, x0, ly, CardsChrome::accent(a));
                } else if (l.style >= 10) {
                    // Nuevo, Mejorado, Corregido: a pill in its own color.
                    const nxui::Color c = l.style == 10 ? CardsChrome::kGreen : l.style == 11 ? nxui::Color(0.36f, 0.68f, 1.f, 1.f)
                                                                                              : nxui::Color(1.f, 0.63f, 0.26f, 1.f);
                    ren.drawRoundedRect({x0, ly - 13.f, sf.measure(l.text).x + 26.f, 26.f}, c.withAlpha(0.20f * a), 13.f);
                    m_chrome.textMid(ren, sf, l.text, x0 + 13.f, ly, c.withAlpha(a));
                } else {
                    if (l.style == 2)
                        ren.drawCircle({x0 + 7.f, ly}, 3.5f, white.withAlpha(0.7f * a), 12);
                    m_chrome.textMid(ren, sf, l.text, l.style >= 2 ? x0 + 22.f : x0, ly, white.withAlpha(0.88f * a));
                }
            }
            ly += kNoteLine;
        }
        ren.popClipRect();
    }
    u.most = std::max(0.f, content - list.height);
    u.scrollTo = std::min(u.scrollTo, u.most);
    if (u.most > 0.f) { // how far down
        const float tall = std::max(30.f, list.height * list.height / content);
        const float sy = list.y + (list.height - tall) * std::clamp(u.scroll / u.most, 0.f, 1.f);
        ren.drawRoundedRect({card.right() - 8.f, sy, 4.f, tall}, {1.f, 1.f, 1.f, 0.30f * a}, 2.f);
    }

    if (!inIt)
        return; // the bar is the one of the sections
    std::vector<ui::glyph::ActionHint> hints;
    if (u.inCard && !homebrew)
        hints.push_back({ui::glyph::dpad(), t.tr("hint.scroll", "Scroll")});
    else if (u.focus == kAuto)
        hints.push_back({ui::glyph::button(nxui::Button::A), t.tr("hint.change", "Change")});
    else
        hints.push_back({ui::glyph::button(nxui::Button::A), t.tr("hint.select", "Select")});
    hints.push_back({ui::glyph::button(nxui::Button::B), t.tr("hint.back", "Back")});
    ui::glyph::drawHintBar(ren, m_fontIcons, sf, hints, 1244.f, 700.f, a);
}

} // namespace cards
