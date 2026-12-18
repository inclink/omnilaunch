#include "cards/SongLibrary.hpp"
#include "cards/CardsMusicSheet.hpp" // readSongCoverFile
#include "core/SongInfo.hpp"
#include <nxui/core/Renderer.hpp>
#include <nxui/core/Texture.hpp>
#include <nxui/core/ThreadPool.hpp>
#include <algorithm>
#include <chrono>

namespace cards {

namespace {
constexpr std::size_t kCoversPerJob = 8; // covers go first: they are on screen
constexpr std::size_t kTagsPerJob = 32;  // then the tags of the rest of the library
constexpr int kUploadsPerFrame = 3;

int sideOf(int size) { return size == 1 ? SongLibrary::kLargeSide : SongLibrary::kSmallSide; }
int maxOf(int size) { return size == 1 ? SongLibrary::kMaxLarge : SongLibrary::kMaxSmall; }
} // namespace

nxui::DecodedImage decodeCover(const std::uint8_t* bytes, std::size_t size, int side) {
    // A first, rough shrink to about three times the size keeps the memory
    // small for big pictures; the average below makes it smooth.
    nxui::DecodedImage src = nxui::Texture::decodeMemory(bytes, size, side * 3);
    if (!src.valid() || side <= 0 || (src.width <= side && src.height <= side))
        return src;
    const float scale = std::min(static_cast<float>(side) / src.width, static_cast<float>(side) / src.height);
    const int dw = std::max(1, static_cast<int>(src.width * scale + 0.5f));
    const int dh = std::max(1, static_cast<int>(src.height * scale + 0.5f));
    nxui::DecodedImage out;
    out.width = dw;
    out.height = dh;
    out.status = src.status;
    out.rgba.assign(static_cast<std::size_t>(dw) * dh * 4, 0);
    // Each new pixel: the average of the source pixels it covers (whole
    // pixels; the edges of the window round to the nearest).
    for (int y = 0; y < dh; ++y) {
        const int y0 = y * src.height / dh;
        const int y1 = std::max(y0 + 1, (y + 1) * src.height / dh);
        for (int x = 0; x < dw; ++x) {
            const int x0 = x * src.width / dw;
            const int x1 = std::max(x0 + 1, (x + 1) * src.width / dw);
            unsigned r = 0, g = 0, b = 0, a = 0, n = 0;
            for (int sy = y0; sy < y1; ++sy) {
                const std::uint8_t* p = &src.rgba[(static_cast<std::size_t>(sy) * src.width + x0) * 4];
                for (int sx = x0; sx < x1; ++sx, p += 4) {
                    r += p[0]; g += p[1]; b += p[2]; a += p[3];
                    ++n;
                }
            }
            std::uint8_t* o = &out.rgba[(static_cast<std::size_t>(y) * dw + x) * 4];
            o[0] = static_cast<std::uint8_t>(r / n);
            o[1] = static_cast<std::uint8_t>(g / n);
            o[2] = static_cast<std::uint8_t>(b / n);
            o[3] = static_cast<std::uint8_t>(a / n);
        }
    }
    return out;
}

SongLibrary::SongLibrary() = default;
SongLibrary::~SongLibrary() = default;

std::shared_ptr<SongLibrary::Entry> SongLibrary::get(const std::string& path) {
    auto& e = m_all[path];
    if (!e) {
        e = std::make_shared<Entry>();
        m_tagQueue.emplace_back(path, e);
    }
    return e;
}

const nxui::Texture* SongLibrary::cover(const std::string& path, float now, float* fadeK, bool large) {
    auto e = get(path);
    const int size = large ? 1 : 0;
    Entry::Pic& p = e->pic[size];
    p.used = now;
    if (!p.asked) {
        p.asked = true;
        p.done = false;
        p.ready.store(false, std::memory_order_relaxed);
        m_coverQueue.push_back({path, e, size});
    }
    if (fadeK)
        *fadeK = p.tex ? std::clamp((now - p.at) / 0.25f, 0.f, 1.f) : 0.f;
    return p.tex ? p.tex.get() : nullptr;
}

bool SongLibrary::coverSettled(const std::string& path, bool large) {
    const auto e = get(path);
    const Entry::Pic& p = e->pic[large ? 1 : 0];
    return p.asked && p.done;
}

void SongLibrary::dropOldCovers() {
    for (int size = 0; size < 2; ++size) {
        if (m_covers[size] <= maxOf(size))
            continue;
        // The ones drawn longest ago go first; anything drawn in the last two
        // seconds stays (it is on screen).
        std::vector<Entry::Pic*> held;
        for (auto& [path, e] : m_all)
            if (e->pic[size].tex && m_now - e->pic[size].used > 2.f)
                held.push_back(&e->pic[size]);
        std::sort(held.begin(), held.end(), [](const Entry::Pic* a, const Entry::Pic* b) { return a->used < b->used; });
        for (Entry::Pic* p : held) {
            if (m_covers[size] <= maxOf(size))
                break;
            p->tex.reset(); // retired by the renderer once the GPU is done with it
            p->asked = false;
            p->done = false;
            --m_covers[size];
        }
    }
}

void SongLibrary::pump(nxui::Renderer& ren, nxui::ThreadPool& pool, float now) {
    m_now = now;
    // Covers that arrived: to the GPU, a few a frame.
    int uploads = 0;
    for (auto& [path, e] : m_all) {
        for (int size = 0; size < 2 && uploads < kUploadsPerFrame; ++size) {
            Entry::Pic& p = e->pic[size];
            if (p.done || !p.asked || !p.ready.load(std::memory_order_acquire))
                continue;
            p.done = true;
            if (p.img && p.img->valid()) {
                auto tex = std::make_unique<nxui::Texture>();
                if (tex->loadFromDecoded(ren.gpu(), ren, *p.img)) {
                    p.tex = std::move(tex);
                    p.at = now;
                    ++m_covers[size];
                }
                ++uploads;
            }
            p.img.reset();
        }
        if (uploads >= kUploadsPerFrame)
            break;
    }
    dropOldCovers();

    if (m_job.valid()) {
        if (m_job.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
            return;
        try { m_job.get(); } catch (...) {}
    }
    // Tags read by the last job: lists grouped by artist or album rebuild.
    bool fresh = false;
    for (auto& e : m_waitingTags)
        fresh = fresh || e->ready.load(std::memory_order_acquire);
    m_waitingTags.clear();
    if (fresh)
        ++m_tagsGen;

    if (m_tagQueue.empty() && m_coverQueue.empty())
        return;
    // The covers drawn most recently go first (the list moved on from the others).
    std::vector<CoverAsk> covers;
    std::vector<std::pair<std::string, std::shared_ptr<Entry>>> tags;
    std::stable_sort(m_coverQueue.begin(), m_coverQueue.end(), [](const CoverAsk& a, const CoverAsk& b) {
        return a.e->pic[a.size].used > b.e->pic[b.size].used;
    });
    const std::size_t nc = std::min(kCoversPerJob, m_coverQueue.size());
    covers.assign(std::make_move_iterator(m_coverQueue.begin()), std::make_move_iterator(m_coverQueue.begin() + static_cast<long>(nc)));
    m_coverQueue.erase(m_coverQueue.begin(), m_coverQueue.begin() + static_cast<long>(nc));
    const std::size_t nt = std::min(kTagsPerJob, m_tagQueue.size());
    tags.assign(std::make_move_iterator(m_tagQueue.begin()), std::make_move_iterator(m_tagQueue.begin() + static_cast<long>(nt)));
    m_tagQueue.erase(m_tagQueue.begin(), m_tagQueue.begin() + static_cast<long>(nt));
    for (auto& [p, e] : tags)
        m_waitingTags.push_back(e);
    try {
        m_job = pool.submit([covers, tags]() {
            for (const auto& c : covers) {
                Entry::Pic& p = c.e->pic[c.size];
                std::vector<std::uint8_t> bytes;
                if (readSongCoverFile(c.path, bytes) && !bytes.empty()) {
                    auto img = std::make_shared<nxui::DecodedImage>(decodeCover(bytes.data(), bytes.size(), sideOf(c.size)));
                    if (img->valid())
                        p.img = std::move(img);
                }
                p.ready.store(true, std::memory_order_release);
            }
            for (const auto& [path, e] : tags) {
                e->seconds = songinfo::seconds(path);
                songinfo::Tags t;
                if (songinfo::tags(path, t)) {
                    e->title = std::move(t.title);
                    e->artist = std::move(t.artist);
                    e->album = std::move(t.album);
                }
                e->ready.store(true, std::memory_order_release);
            }
        });
    } catch (...) {
        // Pool shutting down: nothing more to read.
        m_waitingTags.clear();
    }
}

} // namespace cards
