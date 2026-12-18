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
} // namespace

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

const nxui::Texture* SongLibrary::cover(const std::string& path, float now, float* fadeK) {
    auto e = get(path);
    e->used = now;
    if (!e->coverAsked) {
        e->coverAsked = true;
        e->coverDone = false;
        e->coverReady.store(false, std::memory_order_relaxed);
        m_coverQueue.emplace_back(path, e);
    }
    if (fadeK)
        *fadeK = e->tex ? std::clamp((now - e->at) / 0.25f, 0.f, 1.f) : 0.f;
    return e->tex ? e->tex.get() : nullptr;
}

void SongLibrary::dropOldCovers() {
    if (m_covers <= kMaxCovers)
        return;
    // The ones drawn longest ago go first; anything drawn in the last two
    // seconds stays (it is on screen).
    std::vector<Entry*> held;
    for (auto& [path, e] : m_all)
        if (e->tex && m_now - e->used > 2.f)
            held.push_back(e.get());
    std::sort(held.begin(), held.end(), [](const Entry* a, const Entry* b) { return a->used < b->used; });
    for (Entry* e : held) {
        if (m_covers <= kMaxCovers)
            break;
        e->tex.reset(); // retired by the renderer once the GPU is done with it
        e->coverAsked = false;
        e->coverDone = false;
        --m_covers;
    }
}

void SongLibrary::pump(nxui::Renderer& ren, nxui::ThreadPool& pool, float now) {
    m_now = now;
    // Covers that arrived: to the GPU, a few a frame.
    int uploads = 0;
    for (auto& [path, e] : m_all) {
        if (uploads >= kUploadsPerFrame)
            break;
        if (e->coverDone || !e->coverAsked || !e->coverReady.load(std::memory_order_acquire))
            continue;
        e->coverDone = true;
        if (e->img && e->img->valid()) {
            auto tex = std::make_unique<nxui::Texture>();
            if (tex->loadFromDecoded(ren.gpu(), ren, *e->img)) {
                e->tex = std::move(tex);
                e->at = now;
                ++m_covers;
            }
            ++uploads;
        }
        e->img.reset();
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
    // Covers asked for long ago and no longer drawn wait (the list moved on).
    std::vector<std::pair<std::string, std::shared_ptr<Entry>>> covers, tags;
    std::stable_sort(m_coverQueue.begin(), m_coverQueue.end(),
                     [](const auto& a, const auto& b) { return a.second->used > b.second->used; });
    while (!m_coverQueue.empty() && covers.size() < kCoversPerJob) {
        covers.push_back(std::move(m_coverQueue.front()));
        m_coverQueue.erase(m_coverQueue.begin());
    }
    const std::size_t nt = std::min(kTagsPerJob, m_tagQueue.size());
    tags.assign(std::make_move_iterator(m_tagQueue.begin()), std::make_move_iterator(m_tagQueue.begin() + static_cast<long>(nt)));
    m_tagQueue.erase(m_tagQueue.begin(), m_tagQueue.begin() + static_cast<long>(nt));
    for (auto& [p, e] : tags)
        m_waitingTags.push_back(e);
    try {
        m_job = pool.submit([covers, tags]() {
            for (const auto& [path, e] : covers) {
                std::vector<std::uint8_t> bytes;
                if (readSongCoverFile(path, bytes) && !bytes.empty()) {
                    auto img = std::make_shared<nxui::DecodedImage>(
                        nxui::Texture::decodeMemory(bytes.data(), bytes.size(), kCoverSide));
                    if (img->valid())
                        e->img = std::move(img);
                }
                e->coverReady.store(true, std::memory_order_release);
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
