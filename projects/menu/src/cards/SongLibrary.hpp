#pragma once
// What the menu knows about each of the owner's songs without playing it
// (Ronda 78; it grew out of the Ronda 75 list of Settings > Menu music):
// name, artist and album from the tags, length, and a small cover. Read on
// the pool, kept while the menu runs. One place for the Music app and the
// Settings lists, so a song is read once.
//
// - get(path): the tags and length (read once, in the background).
// - cover(path): the small cover, asked for only when a row shows it. Only
//   the most recently drawn ones keep a texture (kMaxCovers); one dropped is
//   read again the next time it is drawn.
// - pump(): once a frame on the main thread (uploads and the next job).

#include <atomic>
#include <cstdint>
#include <future>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace nxui {
class Renderer;
class Texture;
class ThreadPool;
struct DecodedImage;
}

namespace cards {

class SongLibrary {
public:
    struct Entry {
        std::atomic<bool> ready{false}; // tags and length filled (worker sets it last)
        double seconds = 0.0;
        std::string title, artist, album; // from the tags; empty when the file has none
        // Cover: asked for, decoded on the worker, uploaded here.
        bool coverAsked = false;
        std::atomic<bool> coverReady{false};
        std::shared_ptr<nxui::DecodedImage> img;
        std::unique_ptr<nxui::Texture> tex; // main thread only
        bool coverDone = false;             // uploaded (or none in the file)
        float at = 0.f;                     // when the picture arrived (fades in)
        float used = 0.f;                   // last time a row drew it
    };

    static constexpr int kCoverSide = 128;  // drawn at 46-180 px
    static constexpr int kMaxCovers = 150;  // textures kept (about 10 MB)

    SongLibrary();
    ~SongLibrary();

    // The entry of a song; its tags are read in the background the first
    // time. Never null.
    std::shared_ptr<Entry> get(const std::string& path);
    // Its small cover, or null while it loads or when the song has none.
    // `fadeK` (optional) gets 0..1 for its fade-in.
    const nxui::Texture* cover(const std::string& path, float now, float* fadeK = nullptr);
    // Grows each time new tags arrive: lists grouped by artist or album are
    // built again when it changes.
    unsigned tagsGen() const { return m_tagsGen; }

    void pump(nxui::Renderer& ren, nxui::ThreadPool& pool, float now);

private:
    std::map<std::string, std::shared_ptr<Entry>> m_all;
    std::vector<std::pair<std::string, std::shared_ptr<Entry>>> m_tagQueue, m_coverQueue;
    std::vector<std::shared_ptr<Entry>> m_waitingTags; // read by the running job
    std::future<void> m_job;
    unsigned m_tagsGen = 0;
    int m_covers = 0;
    float m_now = 0.f;
    void dropOldCovers();
};

} // namespace cards
