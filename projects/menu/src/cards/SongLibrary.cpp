#include "cards/SongLibrary.hpp"
#include "cards/CardsMusicSheet.hpp" // readSongCoverFile
#include "core/SongInfo.hpp"
#include <nxui/core/Renderer.hpp>
#include <nxui/core/Texture.hpp>
#include <nxui/core/ThreadPool.hpp>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <sys/stat.h>
#ifdef __SWITCH__
#include <switchu/sd_commit.hpp>
#endif

namespace cards {

namespace {
constexpr std::size_t kCoversPerJob = 2;
constexpr std::size_t kTagsPerJob = 12;
constexpr std::size_t kTagsWithCovers = 4; // fewer while covers wait: they are on screen
constexpr std::size_t kChecksPerJob = 64;
constexpr int kUploadsPerFrame = 4;
constexpr float kForget = 1.f; // a cover asked for and not drawn since is not read
#ifndef PRISMA_SONG_CACHE
#define PRISMA_SONG_CACHE "sdmc:/config/OmniLaunch/cache"
#endif
constexpr const char* kIndexFile = PRISMA_SONG_CACHE "/songs.txt";
constexpr const char* kIndexHead = "Prisma HOME songs 1";
constexpr const char* kCoverDir = PRISMA_SONG_CACHE "/covers";

int sideOf(int size) { return size == 1 ? SongLibrary::kLargeSide : SongLibrary::kSmallSide; }
int maxOf(int size) { return size == 1 ? SongLibrary::kMaxLarge : SongLibrary::kMaxSmall; }

bool busy(std::future<void>& job) {
    if (!job.valid())
        return false;
    if (job.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
        return true;
    try { job.get(); } catch (...) {}
    return false;
}

// Which picture it is, by its bytes (0 and 1 mean something else).
std::uint64_t pictureId(const std::vector<std::uint8_t>& bytes) {
    std::uint64_t h = 1469598103934665603ULL;
    for (const std::uint8_t b : bytes)
        h = (h ^ b) * 1099511628211ULL;
    return h < 2 ? h + 2 : h;
}

// A picture already shrunk: "PHC1", width and height (16 bits), then RGBA.
struct CoverHead { char magic[4]; std::uint16_t width, height; };

std::string coverFile(std::uint64_t id, int size) {
    char name[40];
    std::snprintf(name, sizeof(name), "/%016llx.%c", static_cast<unsigned long long>(id), size == 1 ? 'l' : 's');
    return std::string(kCoverDir) + name;
}

bool loadCover(const std::string& path, nxui::DecodedImage& out) {
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f)
        return false;
    std::setvbuf(f, nullptr, _IONBF, 0); // one read, straight to its place
    CoverHead head{};
    bool ok = std::fread(&head, sizeof(head), 1, f) == 1 && std::memcmp(head.magic, "PHC1", 4) == 0 &&
              head.width > 0 && head.height > 0 && head.width <= 512 && head.height <= 512;
    if (ok) {
        out.width = head.width;
        out.height = head.height;
        out.rgba.resize(static_cast<std::size_t>(head.width) * head.height * 4);
        ok = std::fread(out.rgba.data(), 1, out.rgba.size(), f) == out.rgba.size(); // a cut file is not used
        out.status = nxui::DecodeStatus::Ok;
    }
    std::fclose(f);
    return ok;
}

void storeCover(const std::string& path, const nxui::DecodedImage& img) {
    std::FILE* f = std::fopen(path.c_str(), "wb");
    if (!f)
        return;
    CoverHead head{{'P', 'H', 'C', '1'}, static_cast<std::uint16_t>(img.width), static_cast<std::uint16_t>(img.height)};
    const std::size_t bytes = static_cast<std::size_t>(img.width) * img.height * 4;
    const bool ok = std::fwrite(&head, sizeof(head), 1, f) == 1 && std::fwrite(img.rgba.data(), 1, bytes, f) == bytes;
    if (std::fclose(f) != 0 || !ok)
        std::remove(path.c_str());
}

// The cover of a song at one size, from the card's copy when there is one.
// Returns which picture it is (1: the song has none, 0: it could not be read
// now). `keep` names the card's copy when there is none yet.
std::uint64_t coverOf(const std::string& song, std::uint64_t known, int size, nxui::DecodedImage& out, std::string& keep) {
    if (known > 1 && loadCover(coverFile(known, size), out))
        return known;
    out = {};
    std::vector<std::uint8_t> bytes;
    if (!readSongCoverFile(song, bytes) || bytes.empty()) {
        std::FILE* f = std::fopen(song.c_str(), "rb"); // none in it, or a card that did not answer
        if (f) std::fclose(f);
        return f ? 1 : 0;
    }
    const std::uint64_t id = pictureId(bytes);
    const std::string kept = coverFile(id, size);
    if (loadCover(kept, out)) // another song of the album brought it
        return id;
    out = decodeCover(bytes.data(), bytes.size(), sideOf(size));
    if (out.valid() && out.width <= 512 && out.height <= 512)
        keep = kept;
    return id;
}

// One line of songs.txt, its parts with a tab between them.
std::string part(const std::string& s) {
    std::string out = s;
    for (char& c : out)
        if (c == '\t' || c == '\n' || c == '\r') c = ' ';
    return out;
}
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

void SongLibrary::apply(Entry& e, const Record& r) {
    e.size = r.size;
    e.changed = r.changed;
    e.seconds = r.seconds;
    e.title = r.title;
    e.artist = r.artist;
    e.album = r.album;
    e.coverId = r.cover;
    e.ready.store(true, std::memory_order_release);
}

std::shared_ptr<SongLibrary::Entry> SongLibrary::get(const std::string& path) {
    auto& e = m_all[path];
    if (!e) {
        e = std::make_shared<Entry>();
        const auto known = m_index.find(path);
        if (known != m_index.end()) {
            apply(*e, known->second);
            m_checkQueue.emplace_back(path, e);
        } else {
            m_tagQueue.emplace_back(path, e);
        }
    }
    return e;
}

const nxui::Texture* SongLibrary::cover(const std::string& path, float* fadeK, bool large) {
    const float now = m_now;
    auto e = get(path);
    const int size = large ? 1 : 0;
    Entry::Pic& p = e->pic[size];
    p.used = now;
    if (!p.asked) {
        p.asked = true;
        p.done = e->coverId == 1; // it has none: nothing to read
        p.ready.store(false, std::memory_order_relaxed);
        if (!p.done)
            m_coverQueue.push_back({path, e, size});
    }
    if (!p.tex && large && e->pic[0].tex) { // the small one, until the large one is here
        e->pic[0].used = now;
        if (fadeK) *fadeK = 1.f;
        return e->pic[0].tex.get();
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

// ── songs.txt ──

void SongLibrary::startIndex(nxui::ThreadPool& pool) {
    m_indexAsked = true;
    auto read = std::make_shared<Index>();
    m_indexRead = read;
    try {
        m_indexJob = pool.submit([read]() {
            std::error_code ec;
            std::filesystem::create_directories(kCoverDir, ec);
            std::FILE* f = std::fopen(kIndexFile, "rb");
            if (!f)
                return;
            std::string all;
            char block[16384];
            for (std::size_t n; (n = std::fread(block, 1, sizeof(block), f)) > 0;)
                all.append(block, n);
            std::fclose(f);
            std::size_t at = all.find('\n');
            if (at == std::string::npos || all.compare(0, at, kIndexHead) != 0)
                return;
            for (++at; at < all.size();) {
                const std::size_t end = all.find('\n', at);
                if (end == std::string::npos)
                    break; // a cut line
                std::string v[8];
                std::size_t from = at;
                int n = 0;
                for (; n < 8 && from <= end; ++n) {
                    const std::size_t tab = std::min(all.find('\t', from), end);
                    v[n] = all.substr(from, tab - from);
                    from = tab + 1;
                }
                at = end + 1;
                if (n != 8 || v[0].empty())
                    continue;
                Record r;
                r.size = std::strtoll(v[1].c_str(), nullptr, 10);
                r.changed = std::strtoll(v[2].c_str(), nullptr, 10);
                r.seconds = std::strtod(v[3].c_str(), nullptr);
                r.cover = std::strtoull(v[4].c_str(), nullptr, 16);
                r.title = std::move(v[5]);
                r.artist = std::move(v[6]);
                r.album = std::move(v[7]);
                (*read)[v[0]] = std::move(r);
            }
        });
    } catch (...) {
        m_indexRead.reset();
        m_indexReady = true;
    }
}

void SongLibrary::takeIndex() {
    m_indexReady = true;
    if (!m_indexRead)
        return;
    m_index = std::move(*m_indexRead);
    m_indexRead.reset();
    std::vector<std::pair<std::string, EntryPtr>> unknown;
    for (auto& [path, e] : m_tagQueue) {
        const auto known = m_index.find(path);
        if (known == m_index.end()) {
            unknown.emplace_back(path, e);
            continue;
        }
        apply(*e, known->second);
        m_checkQueue.emplace_back(path, e);
        m_tagsWaiting = true;
    }
    m_tagQueue = std::move(unknown);
    m_tagsAt = -10.f; // the albums show at once
}

void SongLibrary::saveIndex(nxui::ThreadPool& pool) {
    m_dirty = false;
    auto text = std::make_shared<std::string>(kIndexHead);
    *text += '\n';
    for (const auto& [path, r] : m_index) {
        if (path.find_first_of("\t\n\r") != std::string::npos)
            continue;
        char numbers[112];
        std::snprintf(numbers, sizeof(numbers), "\t%lld\t%lld\t%.3f\t%llx\t", static_cast<long long>(r.size),
                      static_cast<long long>(r.changed), r.seconds, static_cast<unsigned long long>(r.cover));
        *text += path + numbers + part(r.title) + '\t' + part(r.artist) + '\t' + part(r.album) + '\n';
    }
    try {
        m_saveJob = pool.submit([text]() {
            const std::string fresh = std::string(kIndexFile) + ".new";
            std::FILE* f = std::fopen(fresh.c_str(), "wb");
            if (!f)
                return;
            const bool ok = std::fwrite(text->data(), 1, text->size(), f) == text->size();
            if (std::fclose(f) != 0 || !ok) {
                std::remove(fresh.c_str());
                return;
            }
            std::remove(kIndexFile); // the card's rename does not replace
            std::rename(fresh.c_str(), kIndexFile);
#ifdef __SWITCH__
            switchu::commitSdCard("songs");
#endif
        });
    } catch (...) {
    }
}

// ── Covers ──

void SongLibrary::uploadCovers(nxui::Renderer& ren) {
    int uploads = 0;
    for (std::size_t i = 0; i < m_loading.size() && uploads < kUploadsPerFrame;) {
        CoverAsk& c = m_loading[i];
        Entry::Pic& p = c.e->pic[c.size];
        if (!p.ready.load(std::memory_order_acquire)) {
            ++i;
            continue;
        }
        p.done = true;
        if (p.img && p.img->valid()) {
            auto tex = std::make_unique<nxui::Texture>();
            if (tex->loadFromDecoded(ren.gpu(), ren, *p.img)) {
                p.tex = std::move(tex);
                // Over the small one there is nothing to fade in from.
                p.at = c.size == 1 && c.e->pic[0].tex ? m_now - 1.f : m_now;
                ++m_covers[c.size];
            }
            ++uploads;
        }
        p.img.reset();
        const std::uint64_t id = c.found->load(std::memory_order_acquire);
        if (id != 0 && id != c.e->coverId && c.known == c.e->coverId) {
            c.e->coverId = id;
            const auto r = m_index.find(c.path);
            if (r != m_index.end()) { // (else its tags write it when they arrive)
                r->second.cover = id;
                if (!m_dirty) m_dirtyAt = m_now;
                m_dirty = true;
            }
        }
        m_loading.erase(m_loading.begin() + static_cast<long>(i));
    }
}

void SongLibrary::startCovers(nxui::ThreadPool& pool) {
    // The list moved on from these: they are asked for again if it comes back.
    m_coverQueue.erase(std::remove_if(m_coverQueue.begin(), m_coverQueue.end(), [this](const CoverAsk& c) {
        Entry::Pic& p = c.e->pic[c.size];
        if (m_now - p.used <= kForget)
            return false;
        p.asked = false;
        return true;
    }), m_coverQueue.end());
    for (auto& job : m_coverJobs) {
        if (m_coverQueue.empty())
            return;
        if (busy(job))
            continue;
        const std::size_t n = std::min(kCoversPerJob, m_coverQueue.size()); // in the order they were drawn
        std::vector<CoverAsk> covers(std::make_move_iterator(m_coverQueue.begin()),
                                     std::make_move_iterator(m_coverQueue.begin() + static_cast<long>(n)));
        m_coverQueue.erase(m_coverQueue.begin(), m_coverQueue.begin() + static_cast<long>(n));
        for (auto& c : covers) {
            c.known = c.e->coverId;
            c.found = std::make_shared<std::atomic<std::uint64_t>>(0);
            m_loading.push_back(c);
        }
        try {
            job = pool.submit([covers]() {
                for (const auto& c : covers) {
                    auto img = std::make_shared<nxui::DecodedImage>();
                    std::uint64_t id = 0;
                    std::string keep;
                    try { id = coverOf(c.path, c.known, c.size, *img, keep); } catch (...) { *img = {}; } // no memory: no cover
                    Entry::Pic& p = c.e->pic[c.size];
                    if (img->valid())
                        p.img = img;
                    c.found->store(id, std::memory_order_release);
                    p.ready.store(true, std::memory_order_release); // on screen first, then to the card
                    if (!keep.empty())
                        storeCover(keep, *img);
                }
            });
        } catch (...) {
            return; // pool shutting down
        }
    }
}

// ── Tags ──

void SongLibrary::takeTags() {
    if (!m_tagsAsked)
        return;
    for (auto& t : *m_tagsAsked) {
        if (!t.fresh)
            continue;
        const bool again = t.e->size >= 0; // its file changed: its cover may have too
        if (!again)
            t.rec.cover = t.e->coverId; // found while the tags waited
        else
            for (int size = 0; size < 2; ++size) {
                Entry::Pic& p = t.e->pic[size];
                if (!p.asked || !p.done)
                    continue;
                if (p.tex) {
                    p.tex.reset();
                    --m_covers[size];
                }
                p.asked = p.done = false;
            }
        apply(*t.e, t.rec);
        m_index[t.path] = t.rec;
        m_tagsWaiting = true;
        if (!m_dirty) m_dirtyAt = m_now;
        m_dirty = true;
    }
    m_tagsAsked.reset();
}

void SongLibrary::startTags(nxui::ThreadPool& pool) {
    const bool checking = m_tagQueue.empty();
    auto& queue = checking ? m_checkQueue : m_tagQueue;
    if (queue.empty() || (checking && !m_coverQueue.empty()))
        return;
    const std::size_t n = std::min(checking ? kChecksPerJob : m_coverQueue.empty() ? kTagsPerJob : kTagsWithCovers,
                                   queue.size());
    auto asked = std::make_shared<std::vector<TagAsk>>();
    for (std::size_t i = 0; i < n; ++i) {
        TagAsk t;
        t.path = queue[i].first;
        t.e = queue[i].second;
        t.rec.size = t.e->size;
        t.rec.changed = t.e->changed;
        asked->push_back(std::move(t));
    }
    queue.erase(queue.begin(), queue.begin() + static_cast<long>(n));
    try {
        m_tagJob = pool.submit([asked]() {
            for (auto& t : *asked) {
                struct stat st{};
                const bool there = ::stat(t.path.c_str(), &st) == 0;
                const std::int64_t size = there ? static_cast<std::int64_t>(st.st_size) : 0;
                const std::int64_t changed = there ? static_cast<std::int64_t>(st.st_mtime) : 0;
                if (t.rec.size >= 0 && t.rec.size == size && t.rec.changed == changed)
                    continue;
                t.rec = {};
                t.rec.size = size;
                t.rec.changed = changed;
                t.rec.seconds = songinfo::seconds(t.path);
                songinfo::Tags tags;
                if (songinfo::tags(t.path, tags)) {
                    t.rec.title = std::move(tags.title);
                    t.rec.artist = std::move(tags.artist);
                    t.rec.album = std::move(tags.album);
                }
                t.fresh = true;
            }
        });
        m_tagsAsked = std::move(asked);
    } catch (...) {
        // Pool shutting down: nothing more to read.
    }
}

void SongLibrary::pump(nxui::Renderer& ren, nxui::ThreadPool& pool, float now) {
    m_now = now;
    if (m_all.empty())
        return;
    if (!m_indexAsked)
        startIndex(pool);
    if (!m_indexReady) {
        if (busy(m_indexJob))
            return;
        takeIndex();
    }
    uploadCovers(ren);
    dropOldCovers();
    startCovers(pool);
    if (!busy(m_tagJob)) {
        takeTags();
        startTags(pool);
    }
    // Lists grouped by artist or album are built again, not for every handful.
    if (m_tagsWaiting && (now - m_tagsAt > 0.6f || (m_tagQueue.empty() && !m_tagsAsked))) {
        m_tagsWaiting = false;
        m_tagsAt = now;
        ++m_tagsGen;
    }
    if (m_dirty && !busy(m_saveJob) &&
        (now - m_dirtyAt > 10.f || (now - m_dirtyAt > 1.5f && m_tagQueue.empty() && m_loading.empty())))
        saveIndex(pool);
}

} // namespace cards
