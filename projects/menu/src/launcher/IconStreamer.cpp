#include "IconStreamer.hpp"
#include "widgets/GlossyIcon.hpp"
#include "core/DebugLog.hpp"
#include <nxui/third_party/stb/stb_image.h>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <system_error>
#include <unordered_map>

void IconStreamer::init(int appCount) {
    clear();
    m_compressed.resize(appCount);
    m_titleIds.assign(appCount, 0);
    m_appToSlot.assign(appCount, -1);
    m_customArtwork.assign(appCount, false);
}

void IconStreamer::setIconDataLoader(IconDataLoader loader) {
    m_iconLoader = std::move(loader);
}

void IconStreamer::setTitleId(int appIndex, uint64_t titleId) {
    if (appIndex >= 0 && appIndex < (int)m_titleIds.size())
        m_titleIds[appIndex] = titleId;
}

void IconStreamer::setIconData(int appIndex, std::vector<uint8_t> compressed) {
    if (appIndex >= 0 && appIndex < (int)m_compressed.size())
        m_compressed[appIndex] = std::move(compressed);
}

void IconStreamer::clear() {
    cancelPending();
    // Snapshot data read from the SD (m_snapMap, the load in flight, what the
    // file holds) survives: init() runs this after beginSnapshotLoad(). What
    // describes textures in the pool goes with the pool.
    m_snapVerify.clear();
    m_shownKey.clear();
    m_snapSettling = false;
    m_pool.clear();
    m_parked.clear();
    m_parkedOrder.clear();
    m_compressed.clear();
    m_titleIds.clear();
    m_appToSlot.clear();
    m_customArtwork.clear();
    m_freeSlots.clear();
    m_pendingDecodes.clear();
    m_failedTitleIds.clear();
    m_lastPage = -1;
    m_lastIconsPerPage = -1;
    m_pinnedIndex = -1;
}

void IconStreamer::cancelPending() {
    for (auto& pending : m_pendingDecodes) {
        if (pending.state)
            pending.state->cancelled.store(true);
    }
}

// ---------------------------------------------------------------------------
// Decode a single compressed icon to RGBA, downscaling to kIconSize if needed.
// ---------------------------------------------------------------------------
IconStreamer::DecodedIcon IconStreamer::decodeIconData(const std::vector<uint8_t>& data) {
    DecodedIcon out{};
    if (data.empty()) return out;

    int w, h, ch;
    uint8_t* raw = stbi_load_from_memory(data.data(), (int)data.size(),
                                         &w, &h, &ch, 4);
    if (!raw) return out;
    std::unique_ptr<uint8_t, decltype(&stbi_image_free)> full(raw, &stbi_image_free);

    if (w != kIconSize || h != kIconSize) {
        int dstW = kIconSize, dstH = kIconSize;
        std::vector<uint8_t> scaled((size_t)dstW * dstH * 4);
        if (!scaled.empty()) {
            float scaleX = (float)w / dstW;
            float scaleY = (float)h / dstH;
            for (int y = 0; y < dstH; ++y) {
                float srcYf = (y + 0.5f) * scaleY - 0.5f;
                int y0 = (int)srcYf; if (y0 < 0) y0 = 0;
                int y1 = y0 + 1;     if (y1 >= h) y1 = h - 1;
                float fy = srcYf - y0;
                for (int x = 0; x < dstW; ++x) {
                    float srcXf = (x + 0.5f) * scaleX - 0.5f;
                    int x0 = (int)srcXf; if (x0 < 0) x0 = 0;
                    int x1 = x0 + 1;     if (x1 >= w) x1 = w - 1;
                    float fx = srcXf - x0;
                    const uint8_t* p00 = full.get() + ((size_t)y0 * w + x0) * 4;
                    const uint8_t* p10 = full.get() + ((size_t)y0 * w + x1) * 4;
                    const uint8_t* p01 = full.get() + ((size_t)y1 * w + x0) * 4;
                    const uint8_t* p11 = full.get() + ((size_t)y1 * w + x1) * 4;
                    uint8_t* dst = scaled.data() + ((size_t)y * dstW + x) * 4;
                    for (int c = 0; c < 4; ++c) {
                        dst[c] = (uint8_t)(
                            p00[c] * (1 - fx) * (1 - fy) +
                            p10[c] * fx       * (1 - fy) +
                            p01[c] * (1 - fx) * fy       +
                            p11[c] * fx       * fy       + 0.5f);
                    }
                }
            }
            out.rgba = std::move(scaled);
            out.w = dstW;
            out.h = dstH;
        }
    } else {
        out.rgba.assign(full.get(), full.get() + (size_t)w * h * 4);
        out.w = w;
        out.h = h;
    }
    return out;
}

