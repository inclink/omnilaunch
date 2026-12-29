#pragma once
#include "core/GridModel.hpp"
#include <nxui/core/Texture.hpp>
#include <nxui/core/GpuDevice.hpp>
#include <nxui/core/Renderer.hpp>
#include <nxui/core/ThreadPool.hpp>
#include <vector>
#include <string>
#include <future>
#include <cstdint>
#include <functional>
#include <exception>
#include <memory>

struct PendingApp {
    std::string         id;
    std::string         title;
    std::string         englishTitle;
    uint64_t            titleId = 0;
    uint32_t            viewFlags = 0;
    bool                isUsb = false;
    bool                usbLoader = false;     // played from the drive by USB Loader NX
    bool                usbIconMarked = false; // that module's mark is in the icon
    bool                userRequired = true;
    bool                startupUserKnown = true;
    uint8_t             startupUserAccount = 1;
    uint8_t             startupUserAccountOption = 0;
    std::vector<uint8_t> iconData;
    GridEntryKind        kind = GridEntryKind::Application;
};

class AppListLoader {
public:
    using PendingTransform = std::function<void(std::vector<PendingApp>&)>;
    static std::vector<uint8_t> loadIconData(uint64_t titleId);

    void startAsync(nxui::ThreadPool& pool);

    bool isReady() const;

    /// Waits for an in-flight fetch without consuming its result (shutdown).
    void waitIdle() {
        if (m_future.valid())
            m_future.wait();
    }

    bool finalize(GridModel& model);

    void setPendingTransform(PendingTransform transform) {
        m_pendingTransform = std::move(transform);
    }
    void setPrefetchIcons(bool enabled) { m_prefetchIcons = enabled; }

private:
    static void fetchApps(std::vector<PendingApp>& output, bool prefetchIcons);

    struct AsyncLoadState {
        std::vector<PendingApp> pending;
        std::exception_ptr error;
    };

    std::future<void>       m_future;
    std::vector<PendingApp> m_pending;
    std::shared_ptr<AsyncLoadState> m_asyncState;
    PendingTransform        m_pendingTransform;
    bool                    m_prefetchIcons = true;
};
