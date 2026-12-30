// CardsHomeActivity, the person (4.9): big at the start of Settings > Home with
// what has been played, and the window with the pictures that the console brings.
// The picture is Prisma HOME's: the user of the console keeps its own in games.
// Reading, cutting and saving are done on the pool (core/FacePicture, core/ConsoleFaces).

#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsHomeShared.hpp"
#include "cards/CardsPalette.hpp"
#include "cards/TouchScroll.hpp"
#include "core/ButtonGlyph.hpp"
#include "core/ConsoleFaces.hpp"
#include "core/DebugLog.hpp"
#include "core/PlayTime.hpp"
#include "home/HomeCore.hpp"
#include "widgets/OverlayDialog.hpp"
#ifdef SWITCHU_MENU
#include <switchu/sd_commit.hpp>
#endif
#include <nxui/Application.hpp>
#include <nxui/core/I18n.hpp>
#include <nxui/core/ThreadPool.hpp>
#include <algorithm>
#include <cmath>
#include <ctime>
#include <mutex>

namespace cards {

namespace {
// Behind a picture of the console, which has nothing there.
constexpr face::Colour kColours[] = {{61, 123, 240}, {27, 58, 107}, {108, 85, 217}, {31, 158, 158}, {62, 158, 98}, {224, 160, 48}, {208, 72, 78}, {232, 236, 244}};
constexpr int kColourCount = static_cast<int>(std::size(kColours));
nxui::Color ink(const face::Colour& k, float a) { return {k.r / 255.f, k.g / 255.f, k.b / 255.f, a}; }

const nxui::Rect kPanel{60.f, 44.f, 1160.f, 632.f};
constexpr int kCols = 6;
constexpr float kCell = 106.f, kStep = 121.f;
const nxui::Rect kGrid{462.f, 126.f, kStep * kCols, 482.f};
constexpr float kLeftX = 254.f, kFaceY = 262.f, kFaceR = 112.f, kDotsY = 440.f;
nxui::Vec2 colourAt(int i) { return {kLeftX - 84.f + 56.f * static_cast<float>(i % 4), kDotsY + 54.f * static_cast<float>(i / 4)}; }
} // namespace

struct CardsHomeActivity::FaceView {
    struct Shared { // what the pool leaves; the window may be gone by then
        std::atomic<bool> cancel{false};
        std::mutex mutex;
        bool listed = false;
        int opened = 0;
        std::vector<std::string> names;
        std::vector<std::pair<int, face::Pixels>> ready; // small ones, by their place
        ~Shared() { console_faces::close(opened); }
    };
    struct Entry { face::Pixels small; std::unique_ptr<nxui::Texture> tex; bool arrived = false; float at = 0.f; };
    std::shared_ptr<Shared> shared = std::make_shared<Shared>();
    std::vector<Entry> entries;
    std::vector<int> shown; // the ones that could be read, or are still to be
    bool listed = false, choosing = false;
    int sel = 0, colour = 0;
    float scroll = 0.f, drawn = 0.f;
    TouchScroll finger;
    int rows() const { return (static_cast<int>(shown.size()) + kCols - 1) / kCols; }
    float most() const { return std::max(0.f, static_cast<float>(rows()) * kStep - kGrid.height + 6.f); }
    nxui::Rect cell(int i) const {
        return {kGrid.x + kStep * static_cast<float>(i % kCols) + (kStep - kCell) * 0.5f,
                kGrid.y + 8.f + kStep * static_cast<float>(i / kCols) - drawn, kCell, kCell};
    }
    void reveal() {
        const float top = kStep * static_cast<float>(sel / kCols);
        scroll = std::clamp(scroll, std::max(0.f, top + kStep + 8.f - kGrid.height), top);
        scroll = std::clamp(scroll, 0.f, most());
    }
};

// ── In Settings > Home ──────────────────────────────────────────────────────

CardsSheet::Row CardsHomeActivity::profileRow() {
    auto& t = nxui::I18n::instance();
    ProfileFacts facts;
    const auto who = settingsProfile();
    facts.name = who.name;
    facts.console = who.console;
    // The hours are the console's own, of this user (core/PlayTime).
    const auto& config = m_core.config();
    std::uint64_t total = 0, week = 0, most = 0;
    int games = 0;
    for (const auto& [id, played] : config.playtime) {
        total += played;
        if (played == 0) continue;
        ++games;
        if (played <= most) continue;
        const auto& all = m_catalog.all();
        const auto it = std::find_if(all.begin(), all.end(), [id = id](const AppEntry& e) { return e.titleId == id; });
        if (it == all.end()) continue; // no longer here: it has no name
        most = played;
        facts.top = config.customTitle(id, it->title);
    }
    for (int i = 0; i < 7; ++i) {
        const std::time_t at = std::time(nullptr) - static_cast<std::time_t>(i) * 24 * 3600;
        std::tm day{};
        localtime_r(&at, &day);
        const int number = (day.tm_year + 1900) * 10000 + (day.tm_mon + 1) * 100 + day.tm_mday;
        for (const auto& [d, ns] : config.playDays)
            if (d == number) week += ns;
    }
    const auto time = [](std::uint64_t ns) {
        const std::string s = switchu::menu::playtime::format(ns);
        return s.empty() ? std::string("0 min") : s;
    };
    facts.total = time(total);
    facts.week = time(week);
    facts.games = std::to_string(games);
    facts.topTime = most > 0 ? time(most) : std::string();
    CardsSheet::Row row;
    row.label = t.tr("cards.profile_picture", "Profile picture");
    row.detail = t.tr("cards.profile_picture_desc", "Change it for one from the Gallery or from the console");
    row.opens = true;
    row.onA = [this]() { askFace(); };
    row.hero = [this, facts](nxui::Renderer& ren, const nxui::Rect& r, float a, bool focus) { drawProfile(ren, r, a, focus, facts); };
    return row;
}

void CardsHomeActivity::drawProfile(nxui::Renderer& ren, const nxui::Rect& r, float a, bool focus, const ProfileFacts& facts) {
    auto& t = nxui::I18n::instance();
    auto& tf = m_chrome.titleFont();
    auto& lf = m_chrome.labelFont();
    auto& sf = m_chrome.smallFont();
    const nxui::Color white = palette::text(a), soft = palette::soft(a);
    constexpr float kFace = 152.f;
    const nxui::Rect at{r.x + 26.f, r.y + (r.height - kFace) * 0.5f, kFace, kFace};
    const nxui::Vec2 mid{at.x + kFace * 0.5f, at.y + kFace * 0.5f};
    ren.drawCircle({mid.x, mid.y + 5.f}, kFace * 0.5f + 3.f, {0.f, 0.f, 0.f, 0.26f * a}, 64);
    ren.drawCircle(mid, kFace * 0.5f, {1.f, 1.f, 1.f, 0.10f * a}, 64);
    const nxui::Texture* big = bigFace();
    const float in = big ? std::clamp((m_time - m_faceAt) / 0.30f, 0.f, 1.f) : 0.f;
    if (in < 1.f && m_avatar && m_avatar->valid())
        ren.drawTextureRounded(m_avatar.get(), at, kFace * 0.5f, CardsChrome::kWhite.withAlpha(a));
    if (big)
        ren.drawTextureRounded(big, at, kFace * 0.5f, CardsChrome::kWhite.withAlpha(in * a));
    if (focus)
        ren.drawRoundedRectOutline(at.expanded(4.f), white, kFace * 0.5f + 4.f, 3.f);
    { // it can be changed
        const nxui::Vec2 c{mid.x + 54.f, mid.y + 54.f};
        ren.drawCircle(c, 21.f, palette::panel(a), 32);
        ren.drawCircle(c, 18.f, focus ? CardsChrome::accent(a) : nxui::Color(1.f, 1.f, 1.f, 0.20f * a), 32);
        if (m_faceMake)
            for (int k = 0; k < 3; ++k)
                ren.drawCircle({c.x - 8.f + 8.f * static_cast<float>(k), c.y}, 2.4f + 0.9f * std::sin(m_time * 5.2f - 0.9f * static_cast<float>(k)), white, 14);
        else
            m_chrome.icon(ren, "copy", c.x, c.y, 20.f, white);
    }
    const float x = at.right() + 34.f, w = r.right() - 26.f - x;
    m_chrome.textMarquee(ren, tf, facts.name, x, r.y + 42.f, w, white);
    m_chrome.textMarquee(ren, sf, facts.console, x, r.y + 76.f, w, soft);
    // What has been played: three numbers, and under them the one played the most.
    ren.drawRect({x, r.y + 98.f, w, 1.f}, {1.f, 1.f, 1.f, 0.10f * a});
    const std::pair<std::string, std::string> all[] = {{facts.total, t.tr("cards.profile_total", "Time played")},
                                                       {facts.week, t.tr("cards.profile_week", "Last 7 days")},
                                                       {facts.games, t.tr("cards.profile_games", "Games played")}};
    float fx = x;
    for (const auto& [value, name] : all) {
        m_chrome.textMarquee(ren, lf, value, fx, r.y + 122.f, w / 3.f - 16.f, white);
        m_chrome.textMarquee(ren, sf, name, fx, r.y + 149.f, w / 3.f - 16.f, soft);
        fx += w / 3.f;
    }
    if (!facts.top.empty()) {
        const std::string name = t.tr("cards.profile_top", "Most played") + ":  ", end = "  \u00B7  " + facts.topTime;
        const float nw = sf.measure(name).x, ew = sf.measure(end).x, tw = std::min(sf.measure(facts.top).x, w - nw - ew);
        m_chrome.textMid(ren, sf, name, x, r.y + 184.f, soft);
        m_chrome.textMarquee(ren, sf, facts.top, x + nw, r.y + 184.f, tw + 1.f, white);
        m_chrome.textMid(ren, sf, end, x + nw + tw, r.y + 184.f, soft);
    }
}

// The big one: read the first time that it is seen, and again once it changes.
const nxui::Texture* CardsHomeActivity::bigFace() {
    if (m_faceStale && !m_faceLoad && m_core.threadPool().acceptingTasks()) {
        m_faceStale = false;
        auto job = std::make_shared<FaceJob>();
        try {
            (void)m_core.threadPool().submit([job, data = m_faceData, path = m_facePath]() {
                try {
                    if (path == face::kFile) {
                        job->pixels = face::load(false);
                    } else {
                        const nxui::DecodedImage img = path.empty() ? nxui::Texture::decodeMemory(data.data(), data.size(), 512) : nxui::Texture::decodeFile(path, 512);
                        if (img.valid()) job->pixels = face::square(img.rgba.data(), img.width, img.height, face::kSide);
                    }
                } catch (...) {
                    job->pixels.clear();
                }
                job->done = true;
            });
            m_faceLoad = job;
        } catch (...) {
            // Pool shutting down: the small one stays.
        }
    }
    return m_face && m_face->valid() ? m_face.get() : nullptr;
}

void CardsHomeActivity::pumpFace() {
    if (m_faceLoad && m_faceLoad->done) {
        const auto job = std::move(m_faceLoad);
        m_faceLoad.reset();
        auto tex = std::make_unique<nxui::Texture>();
        if (!m_faceStale && job->pixels.size() == face::kBytes &&
            tex->loadFromPixels(app().gpu(), app().renderer(), job->pixels.data(), face::kSide, face::kSide)) {
            m_face = std::move(tex);
            m_faceAt = m_time;
        }
    }
    if (m_faceMake && m_faceMake->done) {
        const bool saved = m_faceMake->saved;
        m_faceMake.reset();
        auto& t = nxui::I18n::instance();
        DebugLog::log("[faces] the person's picture: %s", saved ? "saved" : "could not be made");
        if (saved) {
            m_core.config().cards.topUser = 101;
            saveConfig("cards face");
            m_face.reset(); // the new small one shows until the big one is read
            loadAvatar();
            m_audio.playSfx(Sfx::ConfirmPositive);
        } else {
            m_audio.playSfx(Sfx::ToggleOff);
            showToast(t.tr("cards.face_failed", "The picture could not be used"), "warning");
        }
        if (m_faces && m_faces->choosing) {
            m_faces->choosing = false;
            if (saved) closeScreen(true);
        }
    }
}

// `picture`, on the pool: 256 on a side, or empty.
void CardsHomeActivity::makeFace(std::function<std::vector<std::uint8_t>()> picture) {
    if (m_faceMake || !m_core.threadPool().acceptingTasks())
        return;
    auto job = std::make_shared<FaceJob>();
    try {
        (void)m_core.threadPool().submit([job, picture = std::move(picture)]() {
            try {
                job->saved = face::save(picture());
#ifdef SWITCHU_MENU
                if (job->saved) switchu::commitSdCard("cards face");
#endif
            } catch (...) {
                job->saved = false;
            }
            job->done = true;
        });
        m_faceMake = job;
    } catch (...) {
        // Pool shutting down.
    }
}

void CardsHomeActivity::useAccountFace() {
    m_core.config().cards.topUser = -1;
    saveConfig("cards face");
    m_face.reset();
    loadAvatar();
    m_audio.playSfx(Sfx::ConfirmPositive);
}

void CardsHomeActivity::askFace() {
    if (!m_userSelect || m_faceMake)
        return;
    auto& t = nxui::I18n::instance();
    std::vector<OverlayDialog::ButtonDef> buttons;
    buttons.push_back({t.tr("cards.face_gallery", "From the Gallery"), [this]() { openBackgroundGallery(3); }, true});
    buttons.push_back({t.tr("cards.face_console", "From the console"), [this]() { openScreen(SubScreenKind::Faces, true); }, true});
    if (m_core.config().cards.topUser >= 100)
        buttons.push_back({t.tr("cards.face_account", "The user's own"), [this]() { useAccountFace(); }, true});
    buttons.push_back({t.tr("button.cancel", "Cancel"), []() {}, true});
    m_audio.playSfx(Sfx::ModalShow);
    m_userSelect->show(t.tr("cards.profile_picture", "Profile picture"), t.tr("cards.face_where", "It is seen in Prisma HOME. Games keep the user's own"), std::move(buttons), 0, {});
    focusManager().setFocus(m_userSelect.get());
}

// ── The ones that the console brings ────────────────────────────────────────

void CardsHomeActivity::openFaces() {
    m_faces = std::make_shared<FaceView>();
    auto shared = m_faces->shared;
    try {
        (void)m_core.threadPool().submit([shared]() {
            std::vector<std::string> names;
            const int opened = console_faces::open(names);
            {
                std::lock_guard<std::mutex> lock(shared->mutex);
                shared->opened = opened;
                shared->names = names;
                shared->listed = true;
            }
            for (std::size_t i = 0; i < names.size() && !shared->cancel; ++i) {
                face::Pixels small;
                try {
                    const face::Pixels whole = console_faces::read(opened, names[i]);
                    if (!whole.empty()) small = face::square(whole.data(), face::kSide, face::kSide, face::kSmall);
                } catch (...) {
                    small.clear();
                }
                std::lock_guard<std::mutex> lock(shared->mutex);
                shared->ready.emplace_back(static_cast<int>(i), std::move(small));
            }
        });
    } catch (...) {
        shared->listed = true; // none
    }
}

void CardsHomeActivity::stopFaces() {
    if (m_faces) m_faces->shared->cancel = true;
}

void CardsHomeActivity::updateFaces() {
    if (!m_faces)
        return;
    FaceView& v = *m_faces;
    {
        std::lock_guard<std::mutex> lock(v.shared->mutex);
        if (v.shared->listed && !v.listed) {
            v.listed = true;
            v.entries.resize(v.shared->names.size());
            for (int i = 0; i < static_cast<int>(v.entries.size()); ++i) v.shown.push_back(i);
        }
        for (auto& [i, pixels] : v.shared->ready) {
            auto& e = v.entries[static_cast<std::size_t>(i)];
            e.arrived = true;
            e.small = std::move(pixels);
            if (e.small.empty()) std::erase(v.shown, i);
        }
        v.shared->ready.clear();
    }
    v.sel = std::clamp(v.sel, 0, std::max(0, static_cast<int>(v.shown.size()) - 1));
    if (float px = v.drawn; !v.finger.held() && v.finger.glide(m_inputDt, px, v.most()))
        v.scroll = v.drawn = px;
    v.drawn += (v.scroll - v.drawn) * 0.28f;
    if (std::abs(v.scroll - v.drawn) < 0.3f) v.drawn = v.scroll;
    // Only those in sight, and a row more each way, are on the GPU.
    int left = 3;
    std::vector<char> near(v.entries.size(), 0);
    for (int k = 0; k < static_cast<int>(v.shown.size()); ++k) {
        const nxui::Rect r = v.cell(k);
        if ((r.bottom() < kGrid.y - kStep || r.y > kGrid.bottom() + kStep) && k != v.sel) continue;
        auto& e = v.entries[static_cast<std::size_t>(v.shown[static_cast<std::size_t>(k)])];
        near[static_cast<std::size_t>(v.shown[static_cast<std::size_t>(k)])] = 1;
        if (e.tex || e.small.empty() || left <= 0) continue;
        --left;
        e.tex = std::make_unique<nxui::Texture>();
        (void)e.tex->loadFromPixels(app().gpu(), app().renderer(), e.small.data(), face::kSmall, face::kSmall);
        e.at = m_time;
    }
    for (std::size_t i = 0; i < v.entries.size(); ++i)
        if (!near[i]) v.entries[i].tex.reset();
}

void CardsHomeActivity::handleFacesInput(nxui::Input& in) {
    using B = nxui::Button;
    if (!m_faces || m_faces->choosing)
        return;
    FaceView& v = *m_faces;
    const int n = static_cast<int>(v.shown.size());
    const auto choose = [&]() {
        if (v.sel >= n) return;
        const int i = v.shown[static_cast<std::size_t>(v.sel)];
        if (!v.entries[static_cast<std::size_t>(i)].arrived) return; // still coming
        makeFace([shared = v.shared, i, k = kColours[v.colour]]() {
            face::Pixels p = console_faces::read(shared->opened, shared->names[static_cast<std::size_t>(i)]);
            face::over(p, k);
            return p;
        });
        v.choosing = m_faceMake != nullptr;
    };
    const auto colour = [&](int to) {
        v.colour = (to + kColourCount) % kColourCount;
        m_audio.playSfx(Sfx::Navigate);
    };
    if (in.touchDown() && kGrid.contains(in.touchX(), in.touchY()))
        v.finger.down(in.touchY(), m_time);
    if (float px = v.drawn; in.isTouching() && v.finger.held() && v.finger.drag(in.touchY(), m_time, px, v.most()))
        v.scroll = v.drawn = px;
    if (in.touchUp() && v.finger.held() && v.finger.up(m_time))
        return; // it slid
    if (in.tapped()) {
        const float x = in.touchX(), y = in.touchY();
        for (int i = 0; i < kColourCount; ++i)
            if (const nxui::Vec2 c = colourAt(i); std::hypot(x - c.x, y - c.y) < 27.f) {
                colour(i);
                return;
            }
        if (kGrid.contains(x, y)) {
            for (int i = 0; i < n; ++i)
                if (v.cell(i).contains(x, y)) {
                    if (i == v.sel) {
                        choose();
                    } else {
                        v.sel = i;
                        m_audio.playSfx(Sfx::Navigate);
                    }
                    return;
                }
        } else if (!kPanel.contains(x, y)) {
            closeScreen(true);
        }
        return;
    }
    int to = v.sel;
    if ((in.isStep(B::DLeft) || in.isStep(B::LStickL)) && to % kCols > 0) --to;
    else if ((in.isStep(B::DRight) || in.isStep(B::LStickR)) && to % kCols < kCols - 1 && to + 1 < n) ++to;
    else if ((in.isStep(B::DUp) || in.isStep(B::LStickU)) && to >= kCols) to -= kCols;
    else if ((in.isStep(B::DDown) || in.isStep(B::LStickD)) && to / kCols < (n - 1) / kCols) to = std::min(n - 1, to + kCols);
    if (to != v.sel) {
        v.sel = to;
        v.finger.stop();
        v.reveal();
        m_audio.playSfx(Sfx::Navigate);
        return;
    }
    if (in.isDown(B::L)) colour(v.colour - 1);
    else if (in.isDown(B::R)) colour(v.colour + 1);
    else if (in.isDown(B::A)) choose();
    else if (in.isDown(B::B)) closeScreen(true);
}

void CardsHomeActivity::drawFaces(nxui::Renderer& ren, float a) {
    if (!m_faces)
        return;
    FaceView& v = *m_faces;
    auto& t = nxui::I18n::instance();
    auto& lf = m_chrome.labelFont();
    auto& sf = m_chrome.smallFont();
    const float rise = (1.f - a) * 20.f;
    const nxui::Color white = CardsChrome::kWhite.withAlpha(a), soft(0.80f, 0.83f, 0.90f, 0.85f * a);
    const auto centred = [&](nxui::Font& f, const std::string& s, float cx, float cy, const nxui::Color& c) { m_chrome.textMid(ren, f, s, cx - f.measure(s).x * 0.5f, cy, c); };
    drawGlassCard(ren, {kPanel.x, kPanel.y + rise, kPanel.width, kPanel.height}, 32.f, a);
    m_chrome.textMid(ren, m_chrome.titleFont(), t.tr("cards.profile_picture", "Profile picture"), kPanel.x + 34.f, kPanel.y + 38.f + rise, white);
    const int n = static_cast<int>(v.shown.size());
    const float gx = kGrid.x + kGrid.width * 0.5f, gy = kGrid.y + kGrid.height * 0.5f + rise;
    if (!v.listed) {
        for (int k = 0; k < 3; ++k)
            ren.drawCircle({gx - 22.f + 22.f * static_cast<float>(k), gy}, 5.f + 2.f * std::sin(m_time * 5.2f - 0.9f * static_cast<float>(k)), white.withAlpha(0.8f * a), 20);
    } else if (n == 0) {
        m_chrome.icon(ren, "warning", 640.f, 300.f + rise, 60.f, white.withAlpha(0.5f * a));
        centred(lf, t.tr("cards.face_none", "The console did not hand over its pictures"), 640.f, 372.f + rise, white);
        centred(sf, t.tr("cards.face_none_desc", "One from the Gallery can be used instead"), 640.f, 408.f + rise, soft);
    }
    if (n > 0) {
        // Left: how it will look.
        const auto& entry = v.entries[static_cast<std::size_t>(v.shown[static_cast<std::size_t>(v.sel)])];
        const nxui::Vec2 c{kLeftX, kFaceY + rise};
        ren.drawCircle({c.x, c.y + 6.f}, kFaceR + 4.f, {0.f, 0.f, 0.f, 0.28f * a}, 72);
        ren.drawCircle(c, kFaceR, ink(kColours[v.colour], a), 72);
        if (entry.tex && entry.tex->valid())
            ren.drawTextureRounded(entry.tex.get(), {c.x - kFaceR, c.y - kFaceR, kFaceR * 2.f, kFaceR * 2.f}, kFaceR, white);
        if (v.choosing)
            ren.drawRoundedRectOutline(nxui::Rect{c.x - kFaceR, c.y - kFaceR, kFaceR * 2.f, kFaceR * 2.f}.expanded(8.f), white.withAlpha((0.5f + 0.5f * std::sin(m_time * 6.f)) * a), kFaceR + 8.f, 3.f);
        for (int i = 0; i < kColourCount; ++i) {
            nxui::Vec2 d = colourAt(i);
            d.y += rise;
            ren.drawCircle(d, 19.f, ink(kColours[i], a), 36);
            if (i == v.colour) ren.drawRoundedRectOutline({d.x - 24.f, d.y - 24.f, 48.f, 48.f}, white, 24.f, 3.f);
        }
        ren.pushClipRect({kGrid.x - 6.f, kGrid.y + rise, kGrid.width + 12.f, kGrid.height});
        for (int i = 0; i < n; ++i) {
            nxui::Rect r = v.cell(i);
            r.y += rise;
            if (r.bottom() < kGrid.y - 10.f || r.y > kGrid.bottom() + 10.f) continue;
            const auto& e = v.entries[static_cast<std::size_t>(v.shown[static_cast<std::size_t>(i)])];
            const bool chosen = i == v.sel;
            const float half = kCell * 0.5f, in = e.tex ? std::clamp((m_time - e.at) / 0.22f, 0.f, 1.f) : 0.f;
            ren.drawCircle({r.x + half, r.y + half}, half, chosen ? ink(kColours[v.colour], a) : nxui::Color(1.f, 1.f, 1.f, 0.09f * a), 48);
            if (e.tex && e.tex->valid())
                ren.drawTextureRounded(e.tex.get(), r, half, white.withAlpha(in * a));
            if (chosen)
                ren.drawRoundedRectOutline(r.expanded(3.f), CardsChrome::accent((0.8f + 0.2f * std::sin(m_time * 5.f)) * a), half + 3.f, 3.f);
        }
        ren.popClipRect();
        if (v.most() > 0.f) {
            const float tall = kGrid.height * kGrid.height / (kGrid.height + v.most());
            ren.drawRoundedRect({kGrid.right() + 10.f, kGrid.y + rise + (kGrid.height - tall) * std::clamp(v.drawn / v.most(), 0.f, 1.f), 4.f, tall}, white.withAlpha(0.30f * a), 2.f);
        }
    }
    using B = nxui::Button;
    std::vector<ui::glyph::ActionHint> hints;
    if (n > 0) {
        hints.push_back({ui::glyph::button(B::L) + " " + ui::glyph::button(B::R), t.tr("cards.face_colour", "Colour")});
        hints.push_back({ui::glyph::button(B::A), t.tr("hint.select", "Select")});
    }
    hints.push_back({ui::glyph::button(B::B), t.tr("hint.back", "Back")});
    ui::glyph::drawHintBar(ren, m_fontIcons, sf, hints, kPanel.right() - 28.f, kPanel.bottom() - 16.f + rise, a);
}

} // namespace cards
