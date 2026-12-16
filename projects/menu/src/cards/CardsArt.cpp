#include "cards/CardsArt.hpp"
#include "cards/RetroSystems.hpp"
#include "core/DebugLog.hpp"
#include "core/Config.hpp"
#include "steamgriddb/SteamGridDbManager.hpp"
#include <nxui/core/GpuDevice.hpp>
#include <nxui/core/Renderer.hpp>
#include <nxui/core/ThreadPool.hpp>
#include <algorithm>
#include <cstdio>
#include <sys/stat.h>

namespace cards {

namespace {

// Covers are 600x900 or larger; a card is 250x354 at most. Decoding at 512
// keeps one cover near 1 MB of GPU memory instead of 2-4 MB.
constexpr int kCoverMaxSide = 512;
// The background is drawn full screen. 1920 keeps wide 1920x620 heroes at their
// full size (capping the long side at 1280 left them 413 px tall, then blown up
// to 720). Only the focused title's background stays resident.
constexpr int kBackgroundMaxSide = 1920;
// Snapshot covers only bridge the first frames; 320 px keeps a page file small.
constexpr int kSnapCoverMaxSide = 320;

bool isFile(const std::string& path) {
    struct stat st{};
    return !path.empty() && stat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode);
}

// Blur source (OmniLaunch-Mod): the art reduced to ~40 px on its long side by
// box averaging, then softened with a few box passes. Drawn stretched over the
// screen with linear filtering it looks like a strong gaussian blur, for
// almost no memory and no shader.
void makeBlur(const nxui::DecodedImage& src, nxui::DecodedImage& out) {
    constexpr int kSide = 40;
    if (!src.valid())
        return;
    const float k = static_cast<float>(kSide) / static_cast<float>(std::max(src.width, src.height));
    const int w = std::max(2, static_cast<int>(src.width * k + 0.5f));
    const int h = std::max(2, static_cast<int>(src.height * k + 0.5f));
    std::vector<float> acc(static_cast<std::size_t>(w) * h * 4, 0.f);
    std::vector<int> cnt(static_cast<std::size_t>(w) * h, 0);
    for (int y = 0; y < src.height; ++y) {
        const int ty = std::min(h - 1, y * h / src.height);
        const std::uint8_t* row = src.rgba.data() + static_cast<std::size_t>(y) * src.width * 4;
        for (int x = 0; x < src.width; ++x) {
            const int tx = std::min(w - 1, x * w / src.width);
            const std::size_t i = static_cast<std::size_t>(ty) * w + tx;
            for (int c = 0; c < 4; ++c) acc[i * 4 + c] += row[x * 4 + c];
            ++cnt[i];
        }
    }
    for (std::size_t i = 0; i < cnt.size(); ++i)
        for (int c = 0; c < 4; ++c)
            acc[i * 4 + c] = cnt[i] ? acc[i * 4 + c] / cnt[i] : 0.f;
    std::vector<float> tmp(acc.size());
    for (int pass = 0; pass < 3; ++pass) {
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
                for (int c = 0; c < 4; ++c) {
                    float sum = 0.f; int n = 0;
                    for (int dy = -1; dy <= 1; ++dy)
                        for (int dx = -1; dx <= 1; ++dx) {
                            const int xx = std::clamp(x + dx, 0, w - 1), yy = std::clamp(y + dy, 0, h - 1);
                            sum += acc[(static_cast<std::size_t>(yy) * w + xx) * 4 + c]; ++n;
                        }
                    tmp[(static_cast<std::size_t>(y) * w + x) * 4 + c] = sum / n;
                }
        acc.swap(tmp);
    }
    out.width = w;
    out.height = h;
    out.rgba.resize(acc.size());
    for (std::size_t i = 0; i < acc.size(); ++i)
        out.rgba[i] = static_cast<std::uint8_t>(std::clamp(acc[i], 0.f, 255.f));
    out.rgba.shrink_to_fit();
    out.status = src.status;
}

} // namespace

std::string CardsArt::coverPath(std::uint64_t titleId) {
    if (titleId == 0)
        return {};
    // A ROM (OmniLaunch-Mod): the owner's picture beside it, or in covers/.
    // One chosen in the menu wins, as for any other game.
    if (retro::isRomId(titleId)) {
        const std::string chosen = SteamGridDbManager::coverPath(titleId);
        return isFile(chosen) ? chosen : retro::romCover(retro::romPathOf(titleId));
    }
    char upper[17];
    char lower[17];
    std::snprintf(upper, sizeof(upper), "%016llX", static_cast<unsigned long long>(titleId));
    std::snprintf(lower, sizeof(lower), "%016llx", static_cast<unsigned long long>(titleId));
    // Directory-first order: custom game_art/ takes absolute precedence over covers/
    static const char* const kExts[] = {".jpg", ".png", ".jpeg"};
    for (const char* ext : kExts) {
        for (const char* id : {upper, lower}) {
            const std::string p = std::string("sdmc:/config/OmniLaunch/game_art/") + id + "/cover" + ext;
            if (isFile(p)) return p;
        }
    }
    for (const char* ext : kExts) {
        for (const char* id : {upper, lower}) {
            const std::string p = std::string("sdmc:/config/OmniLaunch/covers/") + id + ext;
            if (isFile(p)) return p;
        }
    }
    for (const char* ext : kExts) {
        for (const char* id : {upper, lower}) {
            const std::string p = std::string("sdmc:/switch/OmniLaunch/covers/") + id + ext;
            if (isFile(p)) return p;
        }
    }
    for (const char* ext : kExts) {
        for (const char* id : {upper, lower}) {
            const std::string p = std::string("sdmc:/slaunch/covers/") + id + ext;
            if (isFile(p)) return p;
        }
    }
    const std::string sgdb = SteamGridDbManager::coverPath(titleId);
    return isFile(sgdb) ? sgdb : std::string();
}

std::string CardsArt::heroPath(std::uint64_t titleId) {
    const std::string p = SteamGridDbManager::heroPath(titleId);
    return isFile(p) ? p : std::string();
}

const nxui::Texture* CardsArt::cover(std::uint64_t titleId) const {
    auto it = m_covers.find(titleId);
    return it != m_covers.end() && it->second.tex && it->second.tex->valid() ? it->second.tex.get() : nullptr;
}

const nxui::Texture* CardsArt::background(std::uint64_t titleId) const {
    auto it = m_backgrounds.find(titleId);
    return it != m_backgrounds.end() && it->second.tex && it->second.tex->valid() ? it->second.tex.get()
                                                                                    : nullptr;
}

const nxui::Texture* CardsArt::backgroundBlur(std::uint64_t titleId) const {
    auto it = m_backgrounds.find(titleId);
    return it != m_backgrounds.end() && it->second.blur && it->second.blur->valid() ? it->second.blur.get()
                                                                                      : nullptr;
}

bool CardsArt::backgroundSettled(std::uint64_t titleId) const {
    auto it = m_backgrounds.find(titleId);
    return it != m_backgrounds.end() && (it->second.missing || (it->second.tex && it->second.tex->valid()));
}

float CardsArt::coverAge(std::uint64_t titleId, float now) const {
    auto it = m_covers.find(titleId);
    return it != m_covers.end() && it->second.tex ? now - it->second.shownAt : 0.f;
}

std::vector<std::uint64_t> CardsArt::residentCovers() const {
    std::vector<std::uint64_t> out;
    for (const auto& [id, slot] : m_covers)
        if (slot.tex && slot.tex->valid())
            out.push_back(id);
    return out;
}

float CardsArt::backgroundAge(std::uint64_t titleId, float now) const {
    auto it = m_backgrounds.find(titleId);
    return it != m_backgrounds.end() && it->second.tex ? now - it->second.shownAt : 0.f;
}

void CardsArt::request(nxui::ThreadPool& pool, std::uint64_t titleId, int kind) {
    // Rapid navigation cannot grow the worker queue indefinitely; cancelled
    // decodes still finishing count against the same budget.
    if (m_jobs.size() + m_retired.size() >= 16) return;
    auto& slot = (kind == 2 ? m_logos : kind == 1 ? m_backgrounds : m_covers)[titleId];
    // A snapshot cover is decoded again from its source, and replaced.
    if ((slot.tex && slot.fresh) || slot.requested || slot.missing || m_now < slot.retryAt)
        return;
    slot.requested = true;
    Job job;
    job.titleId = titleId;
    job.kind = kind;
    job.image = std::make_shared<nxui::DecodedImage>();
    job.cancelled = std::make_shared<std::atomic<bool>>(false);
    if (kind == 0)
        job.snap = std::make_shared<SnapItem>();
    if (kind == 1)
        job.blur = std::make_shared<nxui::DecodedImage>();
    auto image = job.image;
    auto blur = job.blur;
    auto snap = job.snap;
    auto cancelled = job.cancelled;
    const auto contains = [titleId](const std::vector<std::uint64_t>& list) {
        return std::find(list.begin(), list.end(), titleId) != list.end();
    };
    const bool coverBg = m_config && contains(m_config->cards.coverBackgroundTitles);
    try {
        job.future = pool.submit([image, blur, snap, cancelled, titleId, kind, coverBg]() {
            if (cancelled->load())
                return;
            std::string path = kind == 2 ? SteamGridDbManager::validLogoPath(titleId)
                             : kind == 1 ? (coverBg ? coverPath(titleId) : heroPath(titleId))
                             : coverPath(titleId);
            if (path.empty() || cancelled->load())
                return;
            *image = nxui::Texture::decodeFile(path, kind == 1 ? kBackgroundMaxSide : kCoverMaxSide);
            // Cover pixels for the page snapshot, reduced and made off the UI thread.
            if (blur && image->valid() && !cancelled->load())
                makeBlur(*image, *blur);
            if (snap && image->valid() && !cancelled->load())
                *snap = makeSnapItem(titleId, 1, image->rgba.data(), image->width, image->height, kSnapCoverMaxSide);
        });
    } catch (...) {
        slot.requested = false; // pool shutting down
        return;
    }
    m_jobs.push_back(std::move(job));
}

void CardsArt::pump(nxui::GpuDevice& gpu, nxui::Renderer& ren, nxui::ThreadPool& pool,
                    const std::vector<std::uint64_t>& wanted, const std::vector<std::uint64_t>& keep,
                    std::uint64_t focused, float now, int uploadBudget, bool requestFocused) {
    m_now = now;
    // OmniLaunch-Mod: backgrounds and logos of titles that are no longer in
    // focus are not worth decoding or uploading. While scrolling far, each
    // title passed over queued a full-size background decode (and its blur)
    // and then uploaded it: the pool and the render thread fell behind and
    // the row stuttered until the queue drained.
    for (auto& j : m_jobs)
        if (j.kind != 0 && j.titleId != focused && j.cancelled)
            j.cancelled->store(true);
    // Cancelled decodes are collected once they end, never waited for here.
    for (auto it = m_retired.begin(); it != m_retired.end();) {
        if (!it->valid() || it->wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            try { if (it->valid()) it->get(); } catch (...) {}
            it = m_retired.erase(it);
        } else {
            ++it;
        }
    }
    // Uploads. A future is consumed only when its result is uploaded now.
    for (auto it = m_jobs.begin(); it != m_jobs.end();) {
        if (!it->future.valid() ||
            it->future.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
            ++it;
            continue;
        }
        if (it->kind != 0 && it->titleId != focused) {
            // Out of focus meanwhile: dropped, not uploaded (free for the budget).
            try { it->future.get(); } catch (...) {}
            auto& map = it->kind == 2 ? m_logos : m_backgrounds;
            const auto sit = map.find(it->titleId);
            if (sit != map.end()) {
                sit->second.requested = false;
                if (!sit->second.tex)
                    map.erase(sit);
            }
            it = m_jobs.erase(it);
            continue;
        }
        if (uploadBudget <= 0)
            break;
        try { it->future.get(); } catch (...) {}
        auto& slot = (it->kind == 2 ? m_logos : it->kind == 1 ? m_backgrounds : m_covers)[it->titleId];
        slot.requested = false;
        if (it->image->valid()) {
            auto tex = std::make_unique<nxui::Texture>();
            if (tex->loadFromDecoded(gpu, ren, *it->image)) {
                if (!slot.tex)
                    slot.shownAt = now; // replacing a snapshot cover: no second fade
                slot.tex = std::move(tex);
                slot.fresh = true;
                if (it->blur && it->blur->valid()) {
                    auto soft = std::make_unique<nxui::Texture>();
                    if (soft->loadFromDecoded(gpu, ren, *it->blur))
                        slot.blur = std::move(soft);
                }
                if (it->snap && it->snap->rgba)
                    slot.snap = it->snap;
            } else {
                slot.tex.reset();
                slot.snap.reset();
                slot.missing = true;
            }
            --uploadBudget;
        } else if (it->image->status == nxui::DecodeStatus::OutOfMemory && slot.retries < 5) {
            // The memory was full for a moment, the picture is fine: tried
            // again shortly (OmniLaunch-Mod; it used to count as missing).
            ++slot.retries;
            slot.retryAt = now + 1.5f * static_cast<float>(slot.retries);
        } else {
            // No cover any more: a snapshot cover must not stay.
            slot.tex.reset();
            slot.snap.reset();
            slot.missing = true;
        }
        it = m_jobs.erase(it);
    }

    // Pages are projections, not cache lifetimes. Keep recently used covers
    // across Games/Homebrew/Media/Applets; evict only past the session budget.
    for (auto id : keep) {
        const auto it = m_covers.find(id);
        if (it != m_covers.end()) it->second.usedAt = now;
    }
    auto resident = std::count_if(m_covers.begin(), m_covers.end(),
        [](const auto& entry) { return bool(entry.second.tex); });
    while (resident > 48 || m_covers.size() > 128) {
        auto victim = m_covers.end();
        for (auto it = m_covers.begin(); it != m_covers.end(); ++it) {
            if (it->second.requested || (resident > 48 && !it->second.tex) ||
                std::find(keep.begin(), keep.end(), it->first) != keep.end()) continue;
            if (victim == m_covers.end() || it->second.usedAt < victim->second.usedAt)
                victim = it;
        }
        if (victim == m_covers.end()) break;
        if (victim->second.tex) --resident;
        m_covers.erase(victim);
    }
    // Once the focused title's background has finished fading in, the
    // previous ones are no longer drawn. The fade is 0.9 s (OmniLaunch-Mod);
    // freeing the old art at 0.6 s made it vanish under the new one = a blink.
    const bool focusedSettled = focused != 0 && background(focused) &&
                                backgroundAge(focused, now) > 1.1f;
    for (auto it = m_backgrounds.begin(); it != m_backgrounds.end();) {
        const bool pinned = std::find(m_pinnedBg.begin(), m_pinnedBg.end(), it->first) != m_pinnedBg.end();
        if (it->first != focused && !(pinned && it->second.tex) &&
            (focusedSettled || (!it->second.tex && !it->second.requested))) {
            it = m_backgrounds.erase(it);
            continue;
        }
        ++it;
    }

    auto has = [](const std::vector<std::uint64_t>& v, std::uint64_t id) {
        return std::find(v.begin(), v.end(), id) != v.end();
    };
    for (std::uint64_t id : wanted)
        if (!m_config || !has(m_config->cards.iconTitles, id))
            request(pool, id, 0);
    if (focused != 0 && requestFocused) {
        if (!m_config || !has(m_config->cards.plainBackgroundTitles, focused))
            request(pool, focused, 1);
        if (m_config && m_config->cards.titlePics && has(m_config->cards.logoTitles, focused))
            request(pool, focused, 2);
    }
    for (auto it = m_logos.begin(); it != m_logos.end();)
        if (it->first != focused && !it->second.requested) it = m_logos.erase(it);
        else ++it;
}

bool CardsArt::adoptSnapshotCover(nxui::GpuDevice& gpu, nxui::Renderer& ren, const SnapItem& item, float now) {
    if (item.kind != 1 || !item.rgba)
        return false;
    if (m_config && std::find(m_config->cards.iconTitles.begin(), m_config->cards.iconTitles.end(), item.titleId) !=
                        m_config->cards.iconTitles.end())
        return false; // this card shows its icon, not a cover
    auto& slot = m_covers[item.titleId];
    if (slot.tex || slot.missing)
        return false;
    auto tex = std::make_unique<nxui::Texture>();
    if (!tex->loadFromPixels(gpu, ren, item.rgba->data(), item.w, item.h))
        return false;
    slot.tex = std::move(tex);
    slot.fresh = false;
    slot.shownAt = now - 10.f; // already "faded in": the card opens with its cover
    return true;
}

CardsArt::SnapState CardsArt::coverSnapshot(std::uint64_t titleId, std::shared_ptr<const SnapItem>& out) const {
    if (m_config && std::find(m_config->cards.iconTitles.begin(), m_config->cards.iconTitles.end(), titleId) !=
                        m_config->cards.iconTitles.end())
        return SnapState::None;
    const auto it = m_covers.find(titleId);
    if (it == m_covers.end())
        return SnapState::Pending;
    const Slot& slot = it->second;
    if (slot.missing)
        return SnapState::None;
    if (!slot.tex || !slot.fresh || !slot.snap)
        return SnapState::Pending;
    out = slot.snap;
    return SnapState::Ready;
}

const nxui::Texture* CardsArt::logo(std::uint64_t titleId) const {
    const auto it = m_logos.find(titleId);
    return it == m_logos.end() ? nullptr : it->second.tex.get();
}

void CardsArt::releaseAll() {
    for (auto& j : m_jobs)
        if (j.cancelled)
            j.cancelled->store(true);
    for (auto& j : m_jobs)
        if (j.future.valid())
            j.future.wait();
    for (auto& f : m_retired)
        if (f.valid())
            f.wait();
    m_jobs.clear();
    m_retired.clear();
    m_covers.clear();
    m_backgrounds.clear();
    m_logos.clear();
}

void CardsArt::invalidate() {
    ++m_generation;
    for (auto& j : m_jobs) {
        if (j.cancelled)
            j.cancelled->store(true);
        if (j.future.valid())
            m_retired.push_back(std::move(j.future));
    }
    m_jobs.clear();
    m_covers.clear();
    m_backgrounds.clear();
    m_logos.clear();
}

} // namespace cards
