#pragma once
// What the menu knows about each of the owner's songs without playing it
// (Ronda 78; it grew out of the Ronda 75 list of Settings > Menu music):
// name, artist and album from the tags, length, and a small cover. Read on
// the pool, kept while the menu runs. One place for the Music app and the
// Settings lists, so a song is read once.
//
// - get(path): the tags and length (read once, in the background).
// - cover(path, fade, large): the cover, asked for only when something
//   shows it. Its time is the one of pump(): the Music app gave its own, far
//   behind, and its covers were taken for ones no longer on screen (5.7.3). Two sizes (Ronda 79): small for rows (kSmallSide) and large
//   for the album grid (kLargeSide), each shrunk smoothly (decodeCover) so
//   it is not jagged. Only the most recently drawn ones keep a texture; one
//   dropped is read again the next time it is drawn.
// - pump(): once a frame on the main thread (uploads and the next jobs).
//
// Prisma HOME 2.2: what was read stays on the card (config/OmniLaunch/cache):
// songs.txt has the tags of every song, and covers/ each picture already
// shrunk, one file per different picture (the songs of an album share it). So
// a song is opened only the first time or when its file changes; after that
// the albums are there at once and a cover is one small read. Covers have
// their own two jobs and never wait for the tags.

#include <atomic>
#include <cstdint>
#include <future>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include <nxui/core/DecodedImage.hpp>

namespace nxui {
class Renderer;
class Texture;
class ThreadPool;
}

namespace cards {

// A cover picture decoded and shrunk to fit `side` with an average of the
// pixels under each one (the menu's own shrink picks one pixel in N and
// leaves the edges jagged). CPU only (worker thread). Ronda 79.
nxui::DecodedImage decodeCover(const std::uint8_t* bytes, std::size_t size, int side);

class SongLibrary {
public:
    struct Entry {
        std::atomic<bool> ready{false}; // tags and length filled
        double seconds = 0.0;
        std::string title, artist, album; // from the tags; empty when the file has none
        // Cover, in two sizes (0 small, 1 large): asked for, decoded on the
        // worker, uploaded here.
        struct Pic {
            bool asked = false;
            std::atomic<bool> ready{false};
            std::shared_ptr<nxui::DecodedImage> img;
            std::unique_ptr<nxui::Texture> tex; // main thread only
            bool done = false;                  // uploaded (or none in the file)
            float at = 0.f;                     // when the picture arrived (fades in)
            float used = 0.f;                   // last time something drew it
        };
        Pic pic[2];
        std::uint64_t coverId = 0; // which picture it has (0: not known yet, 1: none)
        std::int64_t size = -1, changed = 0; // of its file when it was read (-1: not read)
    };

    static constexpr int kSmallSide = 96;   // rows, 46-60 px (twice the size: sharp, not jagged)
    static constexpr int kLargeSide = 224;  // the album grid, 164-174 px
    static constexpr int kMaxSmall = 150;   // textures kept (about 5.5 MB)
    static constexpr int kMaxLarge = 48;    // (about 9.5 MB)

    SongLibrary();
    ~SongLibrary();

    // The entry of a song; its tags are read in the background the first
    // time. Never null.
    std::shared_ptr<Entry> get(const std::string& path);
    // Its cover, or null while it loads or when the song has none. `fadeK`
    // (optional) gets 0..1 for its fade-in. `large` for the album grid.
    const nxui::Texture* cover(const std::string& path, float* fadeK = nullptr, bool large = false);
    // Whether the cover of that size was already looked for (found or not).
    bool coverSettled(const std::string& path, bool large = false);
    // Grows each time new tags arrive: lists grouped by artist or album are
    // built again when it changes.
    unsigned tagsGen() const { return m_tagsGen; }

    void pump(nxui::Renderer& ren, nxui::ThreadPool& pool, float now);

private:
    using EntryPtr = std::shared_ptr<Entry>;
    // What songs.txt says about a song.
    struct Record {
        std::int64_t size = -1, changed = 0;
        double seconds = 0.0;
        std::string title, artist, album;
        std::uint64_t cover = 0;
    };
    struct CoverAsk {
        std::string path;
        EntryPtr e;
        int size = 0;            // 0 small, 1 large
        std::uint64_t known = 0; // Entry::coverId when it was asked
        std::shared_ptr<std::atomic<std::uint64_t>> found; // the worker's answer
    };
    struct TagAsk {
        std::string path;
        EntryPtr e;
        Record rec;          // what is known; the worker fills it in when the file changed
        bool fresh = false;  // the worker read it
    };
    using Index = std::map<std::string, Record>;
    void apply(Entry& e, const Record& r);
    void startIndex(nxui::ThreadPool& pool);
    void takeIndex();
    void saveIndex(nxui::ThreadPool& pool);
    void uploadCovers(nxui::Renderer& ren);
    void startCovers(nxui::ThreadPool& pool);
    void takeTags();
    void startTags(nxui::ThreadPool& pool);
    void dropOldCovers();

    std::map<std::string, EntryPtr> m_all;
    std::vector<std::pair<std::string, EntryPtr>> m_tagQueue;   // never read
    std::vector<std::pair<std::string, EntryPtr>> m_checkQueue; // known: has the file changed?
    std::vector<CoverAsk> m_coverQueue;
    std::vector<CoverAsk> m_loading; // given to a job, not uploaded yet
    static constexpr int kCoverJobs = 2;
    std::future<void> m_coverJobs[kCoverJobs];
    std::future<void> m_tagJob, m_indexJob, m_saveJob;
    std::shared_ptr<std::vector<TagAsk>> m_tagsAsked;
    std::shared_ptr<Index> m_indexRead;
    Index m_index;
    bool m_indexAsked = false, m_indexReady = false;
    bool m_dirty = false;    // songs.txt is behind
    float m_dirtyAt = 0.f;
    bool m_tagsWaiting = false; // tags arrived since m_tagsGen last grew
    float m_tagsAt = -10.f;
    unsigned m_tagsGen = 0;
    int m_covers[2] = {0, 0};
    float m_now = 0.f;
};

} // namespace cards
