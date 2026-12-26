#pragma once
#include <chrono>
#include <nxui/core/Texture.hpp>
#include <nxui/core/GpuDevice.hpp>
#include <nxui/core/Renderer.hpp>
#include <nxui/core/ThreadPool.hpp>
#include <vector>
#include <memory>
#include <cstdint>
#include <functional>
#include <future>
#include <atomic>
#include <unordered_map>

class GlossyIcon;

// Streams icon textures on demand based on the currently visible page.
// Loaded textures are kept for a small window around the current page, so
// nearby navigation is instant without letting GPU memory grow unbounded.
class IconStreamer {
public:
    using IconDataLoader = std::function<std::vector<uint8_t>(uint64_t titleId)>;

    struct DecodedIcon {
        std::vector<uint8_t> rgba;
        int w = 0, h = 0;
    };

    // CPU-only helper. Safe on a ThreadPool worker; upload stays on the UI thread.
    static DecodedIcon decodeIconData(const std::vector<uint8_t>& data);

    // Prepare icon metadata for all apps after the app list has been fetched.
    void init(int appCount);
    void setIconDataLoader(IconDataLoader loader);
    void setThreadPool(nxui::ThreadPool* pool) { m_threadPool = pool; }
    void setTitleId(int appIndex, uint64_t titleId);
    void setIconData(int appIndex, std::vector<uint8_t> compressed);
    // The dynamic line is a ring: the icons drawn either side of the first one
    // are the last ones. Without this the cache window stays linear and clamps
    // at both ends, so those wrapped neighbours are never requested and sit on
    // their loading spinner.
    void setRingMode(bool ring) { m_ringMode = ring; }

    // True while a complete page waits a moment before it is saved; the owner
    // keeps pumping onPageChanged until this clears.
    bool snapshotPending() const { return m_snapSettling; }

    // Release everything (textures + compressed data).
    void clear();
    void cancelPending();

    int  iconCount()         const { return (int)m_appToSlot.size(); }

private:
    struct DecodeState {
        DecodedIcon decoded;
        bool failed = false;
        bool customArtwork = false;
        // Hash of the source bytes (with the artwork flag). When it equals
        // expectKey the icon on screen, put there from the snapshot, is already
        // this one and the decode is skipped.
        std::uint64_t key = 0;
        std::uint64_t expectKey = 0;
        bool sameAsShown = false;
        std::atomic<bool> cancelled{false};
    };

public:
    struct SnapshotEntry {
        uint64_t titleId = 0;
        uint64_t key = 0;       // source-bytes hash mixed with the artwork flag
        bool customArtwork = false;
        std::shared_ptr<const DecodedIcon> icon;
    };
    using SnapshotList = std::vector<std::pair<uint64_t, uint64_t>>; // titleId, key

private:

    std::shared_ptr<std::vector<SnapshotEntry>> m_snapLoadResult;
    std::future<void> m_snapLoadFuture;
    std::chrono::steady_clock::time_point m_snapLoadDeadline{};
    std::unordered_map<uint64_t, SnapshotEntry> m_snapMap;      // read from SD, not on screen yet
    SnapshotList m_snapStored;                                  // what the file on SD holds
    std::unordered_map<uint64_t, SnapshotEntry> m_snapVerify;   // shown from SD, fresh decode pending
    std::unordered_map<uint64_t, uint64_t> m_shownKey;          // titleId -> key of its texture
    std::unordered_map<uint64_t, SnapshotEntry> m_snapCollect;  // pixels of shown icons, bounded
    std::vector<uint64_t> m_snapCollectOrder;                   // oldest first
    std::vector<uint64_t> m_snapWindowIds;                      // titles of the last window seen
    uint64_t m_snapPendingHash = 0;                             // window waiting to settle
    std::chrono::steady_clock::time_point m_snapSettleSince{};
    bool m_snapSettling = false;
    std::future<void> m_snapWriteFuture;
    static constexpr int kSnapshotUploadsPerFrame = 8;
    // The shown page first, then its neighbours, two 5x4 pages at most;
    // 256x256 RGBA is 256 KiB each, so the file stays under 10 MiB.
    static constexpr std::size_t kSnapshotMaxEntries = 40;
    static constexpr std::size_t kSnapshotCollectMax = 44;
    // Textures kept in the pool before anything outside the window is evicted.
    // 256 KiB each: 48 is 12 MiB of the 168 MiB image budget.
    static constexpr int kResidentTextures = 48;

    struct PendingDecode {
        uint64_t titleId = 0;
        std::shared_ptr<DecodeState> state;
        std::future<void> future;
    };

    // Transient compressed JPEG/PNG bytes, normally only used for prefetched
    // data. App icons are otherwise fetched on demand and released after upload.
    std::vector<std::vector<uint8_t>> m_compressed;
    std::vector<uint64_t> m_titleIds;
    IconDataLoader m_iconLoader;
    IconDataLoader m_artworkLoader;
    std::vector<bool> m_customArtwork;
    nxui::ThreadPool* m_threadPool = nullptr;
    std::vector<PendingDecode> m_pendingDecodes;
    std::vector<uint64_t> m_failedTitleIds;

    // Pool of reusable GPU textures.
    struct TexSlot {
        nxui::Texture texture;
        int appIndex = -1;   // which app currently occupies this slot (-1 = free)
    };
    std::vector<std::unique_ptr<TexSlot>> m_pool;

    // Maps app index → pool slot index (-1 = not loaded).
    std::vector<int> m_appToSlot;

    // Indices of free pool slots.
    std::vector<int> m_freeSlots;

    // Textures of titles that left the model (a folder opened or closed),
    // kept so they come back without a decode. Bounded, oldest freed first.
    struct ParkedTexture {
        int slot = -1;
        bool customArtwork = false;
    };
    std::unordered_map<uint64_t, ParkedTexture> m_parked;
    std::vector<uint64_t> m_parkedOrder;
    static constexpr std::size_t kParkedTextures = 40;

    int m_lastPage = -1;
    int m_lastIconsPerPage = -1;
    int m_pinnedIndex = -1;
    bool m_ringMode = false;

    static constexpr int kPageCacheRadius = 4;
    // The line view puts one icon on a logical page, so the radius above counts
    // icons there and kept only nine hot. Every fifth step evicted an icon and
    // reloaded it a moment later, which is the loading spinner that flashes
    // while scrolling the row. Thirty-three 160px textures is a few megabytes
    // and covers a small library outright.
    static constexpr int kLineCacheRadius = 16;
    // Last reported window state, so the diagnostic only speaks when it changes.
    mutable int m_lastWantedMissing = -1;
    mutable int m_lastNoData = -1;
    // Native Switch game icons from control data are 256x256. Keep full 256px
    // resolution for crisp rendering on high-DPI displays and enlarged tiles.
    static constexpr int kIconSize        = 256;
    // Two uploads and six decodes in flight. A mode switch evicts the whole
    // ring -- the grid model is a different size, so every icon leaves the
    // window and comes back -- and refilling sixteen icons one upload per frame
    // behind four decodes is the row of spinners seen while moving straight
    // after a switch. Uploads are synchronous on the render thread, so this
    // stays small: two is a second icon per frame, not a page of them.
    static constexpr int kUploadsPerFrame = 2;
    static constexpr int kMaxPendingDecodes = 6;
    static constexpr int kBurstUploadsPerFrame = 4;
    static constexpr int kBurstMaxPendingDecodes = 8;
    std::chrono::steady_clock::time_point m_burstUntil{};
    bool inBurst() const { return std::chrono::steady_clock::now() < m_burstUntil; }
};
