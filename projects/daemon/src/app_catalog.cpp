// The list of installed games: records, views, the file the menu reads, and
// the worker that caches names and icons.
#include "daemon_state.hpp"
#include <switchu/usb_loader.hpp>

namespace switchu::daemon::core {

struct DaemonAppCatalogEntry {
    uint64_t titleId = 0;
    uint32_t viewFlags = 0;
    bool startupUserKnown = false;
    uint8_t startupUserAccount = 1;
    uint8_t startupUserAccountOption = 0;
    std::string name;
};

static uint32_t g_lastViewFlags[1024]  = {};
static constexpr s32 kApplicationRecordChunkCount = 30;
static std::vector<DaemonAppCatalogEntry> g_appCatalog;
// The first rebuild of a boot only records what is installed; it has nothing to
// compare against. Invalidating cached names and icons starts from the second.
static bool g_catalogBaselineTaken = false;
static constexpr const char* kAppCatalogPath = smi::kAppCatalogPath;
static constexpr const char* kAppCatalogTmpPath = smi::kAppCatalogTmpPath;
static std::mutex g_controlCacheQueueMutex;
static std::vector<uint64_t> g_controlCacheQueue;


bool shouldDeferViewPolling() {
    return daemon::app::isRunning() &&
           daemon::app::hasForeground() &&
           !daemon::menu_la::isActive() &&
           !g_foregroundAppletActive;
}

bool listApplicationRecords(std::vector<switchu::ns::ExtApplicationRecord>& records,
                            const char* tag) {
    records.clear();

    switchu::ns::ExtApplicationRecord chunk[kApplicationRecordChunkCount] = {};
    s32 offset = 0;
    while (offset < kMaxTrackedApplicationRecords) {
        s32 readCount = 0;
        Result rc = nsListApplicationRecord(
            reinterpret_cast<NsApplicationRecord*>(chunk),
            kApplicationRecordChunkCount,
            offset,
            &readCount);
        if (R_FAILED(rc)) {
            switchu::FileLog::log("[%s] nsListApplicationRecord FAIL: 0x%X offset=%d",
                                  tag, rc, offset);
            records.clear();
            return false;
        }
        if (readCount <= 0)
            break;

        const s32 remaining = kMaxTrackedApplicationRecords - offset;
        const s32 appendCount = readCount > remaining ? remaining : readCount;
        records.insert(records.end(), chunk, chunk + appendCount);
        offset += readCount;

        if (readCount < kApplicationRecordChunkCount)
            break;
    }

    std::sort(records.begin(), records.end(),
              [](const switchu::ns::ExtApplicationRecord& a,
                 const switchu::ns::ExtApplicationRecord& b) {
                  return a.id < b.id;
              });
    return true;
}

bool queryApplicationViews(const std::vector<switchu::ns::ExtApplicationRecord>& records,
                           std::vector<switchu::ns::ExtApplicationView>& views,
                           const char* tag) {
    views.clear();
    if (records.empty())
        return true;

    std::vector<uint64_t> tids(records.size());
    for (size_t i = 0; i < records.size(); ++i)
        tids[i] = records[i].id;

    views.resize(records.size());
    Result rc = switchu::ns::queryApplicationViews(
        tids.data(),
        static_cast<int>(tids.size()),
        views.data());
    if (R_FAILED(rc)) {
        switchu::FileLog::log("[%s] queryApplicationViews FAIL: 0x%X", tag, rc);
        std::fill(views.begin(), views.end(), switchu::ns::ExtApplicationView{});
        return false;
    }

    return true;
}

static void enqueueControlCacheTitles(const std::vector<uint64_t>& titleIds) {
    std::lock_guard<std::mutex> lock(g_controlCacheQueueMutex);
    for (uint64_t titleId : titleIds) {
        if (titleId == 0)
            continue;
        if (std::find(g_controlCacheQueue.begin(), g_controlCacheQueue.end(), titleId) ==
            g_controlCacheQueue.end()) {
            g_controlCacheQueue.push_back(titleId);
        }
    }
}

static std::size_t controlCacheQueueSize() {
    std::lock_guard<std::mutex> lock(g_controlCacheQueueMutex);
    return g_controlCacheQueue.size();
}

static bool popControlCacheTitle(uint64_t& outTitleId) {
    std::lock_guard<std::mutex> lock(g_controlCacheQueueMutex);
    if (g_controlCacheQueue.empty())
        return false;

    outTitleId = g_controlCacheQueue.front();
    g_controlCacheQueue.erase(g_controlCacheQueue.begin());
    return true;
}

static bool writeAppCatalogFile() {
    std::error_code fsEc;
    std::filesystem::create_directory("sdmc:/config", fsEc);
    fsEc.clear();
    std::filesystem::create_directory("sdmc:/config/OmniLaunch", fsEc);

    std::ofstream f(kAppCatalogTmpPath, std::ios::binary | std::ios::trunc);
    if (!f.is_open()) {
        switchu::FileLog::log("[catalog] fopen tmp FAIL");
        return false;
    }

    uint32_t count = static_cast<uint32_t>(g_appCatalog.size());
    bool ok = static_cast<bool>(f.write(reinterpret_cast<const char*>(&count), sizeof(count)));
    for (const auto& ent : g_appCatalog) {
        if (!ok) break;

        smi::AppEntryHeader eh{};
        eh.title_id = ent.titleId;
        eh.name_len = static_cast<uint32_t>(ent.name.size());
        eh.icon_data_len = 0;
        eh.view_flags = ent.viewFlags;
        eh.startup_user_account = ent.startupUserAccount;
        eh.startup_user_account_option = ent.startupUserAccountOption;
        eh.startup_user_known = ent.startupUserKnown ? 1 : 0;

        ok = static_cast<bool>(f.write(reinterpret_cast<const char*>(&eh), sizeof(eh)));
        if (ok && eh.name_len > 0)
            ok = static_cast<bool>(f.write(ent.name.data(), static_cast<std::streamsize>(eh.name_len)));
    }

    f.close();
    ok = ok && static_cast<bool>(f);
    if (!ok) {
        fsEc.clear();
        std::filesystem::remove(kAppCatalogTmpPath, fsEc);
        switchu::FileLog::log("[catalog] write FAIL");
        return false;
    }

    // Back to the author's swap: one remove, one rename. The .bak parking
    // dance I added tripled the directory operations per rebuild, and the
    // author's build — which does not corrupt — never did any of it. The
    // window it was closing (a reader finding no catalog mid-swap) costs a
    // retry in getAppList; corrupting the card costs a reflash.
    fsEc.clear();
    std::filesystem::remove(kAppCatalogPath, fsEc);
    fsEc.clear();
    std::filesystem::rename(kAppCatalogTmpPath, kAppCatalogPath, fsEc);
    if (fsEc) {
        fsEc.clear();
        std::filesystem::remove(kAppCatalogTmpPath, fsEc);
        switchu::FileLog::log("[catalog] rename FAIL");
        return false;
    }

    return true;
}

bool usbTitlesMoving(int& missing) {
    missing = 0;
    const auto usb = switchu::usb_loader::loadTitleIds();
    std::vector<switchu::ns::ExtApplicationRecord> records;
    if (usb.empty() || !listApplicationRecords(records, "usb"))
        return false;
    const s32 known = std::min(g_lastRecordCount, kMaxTrackedApplicationRecords);
    bool moving = false;
    std::vector<uint64_t> unnamed;
    for (const auto& r : records) {
        if (!usb.count(r.id) || std::find(g_lastRecordTids, g_lastRecordTids + known, r.id) != g_lastRecordTids + known)
            continue;
        moving = true;
        if (!switchu::control_cache::hasMeta(r.id))
            unnamed.push_back(r.id);
    }
    for (s32 i = 0; i < known && !moving; ++i)
        moving = usb.count(g_lastRecordTids[i]) &&
                 std::none_of(records.begin(), records.end(), [&](const auto& r) { return r.id == g_lastRecordTids[i]; });
    missing = static_cast<int>(unnamed.size());
    enqueueControlCacheTitles(unnamed);
    return moving;
}

bool rebuildAppCatalog(const char* reason, bool* outChanged) {
    std::vector<switchu::ns::ExtApplicationRecord> records;
    if (!listApplicationRecords(records, "catalog"))
        return false;

    std::vector<switchu::ns::ExtApplicationView> views;
    queryApplicationViews(records, views, "catalog");

    const s32 count = static_cast<s32>(records.size());

    // A title that just arrived or just left loses whatever was cached for it.
    //
    // The cache is keyed by title id and never expired, which is fine until an
    // id comes back meaning something else. A forwarder shortcut deleted and
    // recreated for a different app keeps its id, hasMeta() then says the work
    // is done, and the shortcut wears the old app's name and icon. Reported
    // exactly that way.
    //
    // Only from the second rebuild of a boot: the first one has no previous
    // list to compare against, and treating every title as new there would
    // re-download every icon on every boot.
    if (g_catalogBaselineTaken) {
        // The games of a USB drive come and go with it and are always the
        // same ones: theirs stays, so they come back with their icons.
        const auto usb = switchu::usb_loader::loadTitleIds();
        auto wasPresent = [&](uint64_t tid) {
            for (s32 i = 0; i < g_lastRecordCount && i < kMaxTrackedApplicationRecords; ++i)
                if (g_lastRecordTids[i] == tid) return true;
            return false;
        };
        auto isPresent = [&](uint64_t tid) {
            for (s32 i = 0; i < count; ++i)
                if (records[i].id == tid) return true;
            return false;
        };
        for (s32 i = 0; i < count; ++i) {
            const uint64_t tid = records[i].id;
            if (tid != 0 && !wasPresent(tid) && !usb.count(tid)) {
                switchu::control_cache::forget(tid);
                switchu::FileLog::log("[control-cache] forgot 0x%016lX (new record)", tid);
            }
        }
        for (s32 i = 0; i < g_lastRecordCount && i < kMaxTrackedApplicationRecords; ++i) {
            const uint64_t tid = g_lastRecordTids[i];
            if (tid != 0 && !isPresent(tid) && !usb.count(tid)) {
                switchu::control_cache::forget(tid);
                switchu::FileLog::log("[control-cache] forgot 0x%016lX (record gone)", tid);
            }
        }
    }
    g_catalogBaselineTaken = true;
    g_appCatalog.clear();
    g_appCatalog.reserve(count);

    // Resolve display name and startup-user policy here, on the daemon, so the
    // menu can build its grid straight from applist.bin. Otherwise every menu
    // cold start reopens one .meta file per installed title.
    std::vector<uint64_t> missingMeta;
    for (s32 i = 0; i < count; ++i) {
        const uint64_t tid = records[i].id;
        DaemonAppCatalogEntry ent;
        ent.titleId = tid;
        ent.viewFlags = views[i].flags;
        char fallbackName[17] = {};
        std::snprintf(fallbackName, sizeof(fallbackName), "%016lX",
                      static_cast<unsigned long>(tid));
        ent.name = fallbackName;

        switchu::control_cache::Meta meta{};
        if (tid != 0 && switchu::control_cache::readMeta(tid, meta)) {
            if (meta.name[0] != '\0')
                ent.name = meta.name;
            ent.startupUserKnown = true;
            ent.startupUserAccount = meta.startup_user_account;
            ent.startupUserAccountOption = meta.startup_user_account_option;
        } else if (tid != 0) {
            const char* known = switchu::control_cache::getKnownTitleName(tid);
            if (known)
                ent.name = known;
            missingMeta.push_back(tid);
        }

        g_appCatalog.push_back(std::move(ent));
    }
    enqueueControlCacheTitles(missingMeta);

    const s32 prevCount = g_lastRecordCount;
    bool changed = prevCount != count;
    if (!changed) {
        for (s32 i = 0; i < count; ++i) {
            if (g_lastRecordTids[i] != records[i].id) {
                changed = true;
                break;
            }
        }
    }
    g_lastRecordCount = count;
    for (s32 i = 0; i < count; ++i) {
        g_lastRecordTids[i] = records[i].id;
        g_lastViewFlags[i] = views[i].flags;
    }
    for (s32 i = count; i < prevCount && i < kMaxTrackedApplicationRecords; ++i) {
        g_lastRecordTids[i] = 0;
        g_lastViewFlags[i] = 0;
    }

    std::error_code catEc;
    const bool catExists = std::filesystem::exists(kAppCatalogPath, catEc);
    // The title-ID list alone misses renamed titles, view-flag flips and
    // startup-user changes, and never repairs a bad file. Fingerprint what
    // actually lands in the file. The static starts at 0, so the first rebuild
    // after every daemon boot always rewrites the catalog.
    static uint64_t s_lastCatalogHash = 0;
    uint64_t catHash = 1469598103934665603ULL;
    auto mix = [&catHash](const void* p, size_t n) {
        const unsigned char* b = static_cast<const unsigned char*>(p);
        for (size_t k = 0; k < n; ++k) { catHash ^= b[k]; catHash *= 1099511628211ULL; }
    };
    for (const auto& ent : g_appCatalog) {
        mix(&ent.titleId, sizeof(ent.titleId));
        mix(ent.name.data(), ent.name.size());
        mix(&ent.viewFlags, sizeof(ent.viewFlags));
        mix(&ent.startupUserAccount, sizeof(ent.startupUserAccount));
        mix(&ent.startupUserAccountOption, sizeof(ent.startupUserAccountOption));
        const unsigned char known = ent.startupUserKnown ? 1 : 0;
        mix(&known, 1);
    }
    const bool contentChanged = (catHash != s_lastCatalogHash);
    const bool shouldWrite = (changed || contentChanged || !catExists);
    const bool ok = shouldWrite ? writeAppCatalogFile() : true;
    if (ok) s_lastCatalogHash = catHash;
    switchu::FileLog::log("[catalog] rebuilt %d/%d apps reason=%s write=%d changed=%d",
                          (int)g_appCatalog.size(), (int)count, reason,
                          shouldWrite ? (ok ? 1 : 0) : 0, changed ? 1 : 0);
    g_appCatalog.clear();
    g_appCatalog.shrink_to_fit();
    if (outChanged)
        *outChanged = changed || contentChanged;
    return ok;
}

void cancelViewPolling(const char* reason) {
    const bool hadPendingEvent = g_eventRefreshPending.exchange(false);
    if (hadPendingEvent || g_eventPollsRemaining > 0) {
        switchu::FileLog::log("[views] cancelling background poll (%s) pending=%d remaining=%d",
                              reason,
                              hadPendingEvent ? 1 : 0,
                              g_eventPollsRemaining);
    }
    g_eventPollCountdown = 0;
    g_eventPollsRemaining = 0;
}

bool sendViewFlagsUpdates() {
    std::vector<switchu::ns::ExtApplicationRecord> records;
    if (!listApplicationRecords(records, "views"))
        return false;

    std::vector<switchu::ns::ExtApplicationView> views;
    queryApplicationViews(records, views, "views");

    const s32 count = static_cast<s32>(records.size());

    if (count != g_lastRecordCount) {
        const s32 prevCount = g_lastRecordCount;
        switchu::FileLog::log("[views] title count changed %d -> %d, full reload needed",
                              g_lastRecordCount, count);

        for (s32 i = 0; i < count; ++i) {
            g_lastRecordTids[i] = records[i].id;
            g_lastViewFlags[i]  = views[i].flags;
        }
        for (s32 i = count; i < prevCount && i < kMaxTrackedApplicationRecords; ++i) {
            g_lastRecordTids[i] = 0;
            g_lastViewFlags[i]  = 0;
        }
        g_lastRecordCount = count;

        return true;
    }

    int pushed = 0;
    for (s32 i = 0; i < count; ++i) {
        uint32_t newFlags = views[i].flags;
        uint32_t oldFlags = 0;
        for (s32 j = 0; j < g_lastRecordCount; ++j) {
            if (g_lastRecordTids[j] == records[i].id) {
                oldFlags = g_lastViewFlags[j];
                break;
            }
        }
        if (newFlags != oldFlags) {
            pushNotification(smi::MenuMessage::AppViewFlagsUpdate,
                             records[i].id, newFlags);
            ++pushed;
        }
        g_lastRecordTids[i] = records[i].id;
        g_lastViewFlags[i]  = newFlags;
    }
    g_lastRecordCount = count;

    switchu::FileLog::log("[views] checked %d titles, pushed %d flag updates",
                          count, pushed);
    return false;
}

bool refreshControlData(uint64_t titleId, bool keepOld) {
    // ns keeps a copy of its own, and answers from it.
    Service am{};
    if (R_SUCCEEDED(nsGetApplicationManagerInterface(&am))) {
        const Result rc = serviceDispatchIn(&am, 404, titleId); // InvalidateApplicationControlCache
        serviceClose(&am);
        if (R_FAILED(rc))
            switchu::FileLog::log("[control-cache] ns keeps 0x%016lX rc=0x%X", titleId, rc);
    }
    std::unique_ptr<NsApplicationControlData> data(new (std::nothrow) NsApplicationControlData());
    size_t size = 0;
    Result rc = 0;
    bool done = false;
    if (data && R_SUCCEEDED(rc = nsGetApplicationControlData(NsApplicationControlSource_Storage, titleId, data.get(),
                                                            sizeof(*data), &size)) && size > sizeof(NacpStruct)) {
        switchu::control_cache::writeFromControlData(titleId, *data, size);
        switchu::FileLog::log("[control-cache] read 0x%016lX again", titleId);
        done = true;
    } else if (keepOld) {
        return false;
    } else {
        switchu::FileLog::log("[control-cache] could not read 0x%016lX again rc=0x%X", titleId, rc);
        switchu::control_cache::forget(titleId);
        enqueueControlCacheTitles({titleId});
    }
    g_controlCacheRefreshPending.store(true);
    g_controlCacheRefreshDelay.store(60);
    return done;
}

static Thread g_controlCacheThread = {};
static std::atomic<bool> g_controlCacheRunning{false};
static bool g_controlCacheStarted = false;

static void controlCacheThreadFunc(void* arg) {
    (void)arg;
    switchu::FileLog::log("[control-cache] thread alive");
    switchu::control_cache::ensureDirectory();

    while (g_controlCacheRunning.load()) {
        // Nothing while a game holds the foreground.
        //
        // The catalogue rebuild already stands aside for this, through
        // shouldDeferViewPolling, and this worker did not -- an asymmetry, not
        // a decision. It keeps chewing whatever was queued before the game
        // started, and each title costs an nsGetApplicationControlData, which
        // reads the icon and NACP from storage, plus a .meta and a .jpg written
        // to the card. That is ns IPC and SD writes underneath a running game,
        // while ams_mitm is serving that game's LayeredFS from the same card.
        //
        // Whether it is what produced the aborts and the kernel panic is not
        // established. Doing this work behind a game is worth stopping either
        // way: none of it is needed until the player is back in the menu.
        if (shouldDeferViewPolling()) {
            svcSleepThread(500'000'000ULL);
            continue;
        }

        uint64_t titleId = 0;
        if (!popControlCacheTitle(titleId)) {
            svcSleepThread(100'000'000ULL);
            continue;
        }

        if (titleId == 0 || switchu::control_cache::hasMeta(titleId))
            continue;

        auto* controlData = new NsApplicationControlData();
        if (!controlData) {
            switchu::FileLog::log("[control-cache] alloc FAIL title=0x%016lX", titleId);
            svcSleepThread(250'000'000ULL);
            continue;
        }

        // Storage is what official software asks for, and it answers from the
        // system's own control cache when that has an entry. A title downgraded
        // to an older build was reported stuck with no name at all, which is
        // what a stale or empty entry there looks like -- so the other two
        // sources are tried before giving up on the name. StorageOnly ignores
        // that cache and reads the installed content; CacheOnly is the last
        // resort, and can still hold the name the title had before.
        static constexpr NsApplicationControlSource kSources[] = {
            NsApplicationControlSource_Storage,
            NsApplicationControlSource_StorageOnly,
            NsApplicationControlSource_CacheOnly,
        };

        bool named = false;
        bool cached = false;
        for (const NsApplicationControlSource source : kSources) {
            size_t controlSize = 0;
            const uint64_t startTick = armGetSystemTick();
            const Result rc = nsGetApplicationControlData(source,
                                                          titleId,
                                                          controlData,
                                                          sizeof(*controlData),
                                                          &controlSize);
            const uint64_t elapsedMs =
                armTicksToNs(armGetSystemTick() - startTick) / 1'000'000ULL;
            if (R_FAILED(rc) || controlSize < sizeof(NacpStruct)) {
                switchu::FileLog::log(
                    "[control-cache] GetControlData FAIL title=0x%016lX source=%d rc=0x%X size=%zu elapsed=%lums",
                    titleId,
                    static_cast<int>(source),
                    rc,
                    controlSize,
                    static_cast<unsigned long>(elapsedMs));
                continue;
            }

            const auto outcome = switchu::control_cache::writeFromControlData(
                titleId,
                *controlData,
                controlSize);
            named = outcome == switchu::control_cache::CacheOutcome::Named;
            cached = cached || named ||
                     outcome == switchu::control_cache::CacheOutcome::Unnamed;
            switchu::FileLog::log(
                "[control-cache] cached 0x%016lX source=%d size=%zu elapsed=%lums named=%d written=%d",
                titleId,
                static_cast<int>(source),
                controlSize,
                static_cast<unsigned long>(elapsedMs),
                named ? 1 : 0,
                cached ? 1 : 0);
            if (named)
                break;
        }

        // Switch 2 Edition titles can leave the legacy control slot without a
        // name; theirs sits in ACD slots 1..3, reachable only through
        // ControlData2 (19.0.0+). From PoloNX/SwitchU#111 by tomvita. The
        // legacy result stays if no slot has a name either.
        if (!named && hosversionAtLeast(19, 0, 0)) {
            for (u8 acdIndex = 1; acdIndex <= 3 && !named; ++acdIndex) {
                u64 alternateSize = 0;
                u32 unk = 0;
                const Result alternateRc = nsGetApplicationControlData2(
                    NsApplicationControlSource_Storage, titleId, controlData,
                    sizeof(*controlData), 0, acdIndex, &alternateSize, &unk);
                if (R_FAILED(alternateRc) || alternateSize < sizeof(NacpStruct))
                    continue;
                const auto outcome = switchu::control_cache::writeFromControlData(
                    titleId, *controlData, static_cast<size_t>(alternateSize));
                if (outcome == switchu::control_cache::CacheOutcome::Named) {
                    named = true;
                    cached = true;
                    switchu::FileLog::log("[control-cache] 0x%016lX name from acd slot %u",
                                          titleId, static_cast<unsigned>(acdIndex));
                }
            }
        }

        if (cached) {
            // An unnamed entry is kept as it is: the grid falls back to the id
            // for the label, and the title is not asked for again every time the
            // catalogue is rebuilt. Reload games and shortcuts forgets it and
            // starts this over, which is the way back once the content that
            // carries the name is installed again.
            //
            // Each notification makes the menu rebuild its entire grid, so while
            // there is still a queue the next one is held back: a full rebuild
            // was telling the menu about once a second for minutes, and the grid
            // spent that time being torn down and built again.
            g_controlCacheRefreshPending.store(true);
            g_controlCacheRefreshDelay.store(controlCacheQueueSize() > 0 ? 800 : 60);
        }
        if (!named) {
            switchu::FileLog::log("[control-cache] no name for 0x%016lX from any source",
                                  titleId);
        }
        switchu::FileLog::flush();

        delete controlData;
        svcSleepThread(10'000'000ULL);
    }

    switchu::FileLog::log("[control-cache] thread exiting");
}

Result startControlCacheWorker() {
    g_controlCacheRunning.store(true);
    Result rc = threadCreate(&g_controlCacheThread, controlCacheThreadFunc, nullptr,
                             nullptr, 0x10000, 0x2D, 3);
    if (R_FAILED(rc)) {
        switchu::FileLog::log("[control-cache] threadCreate FAIL: 0x%X", rc);
        return rc;
    }

    rc = threadStart(&g_controlCacheThread);
    if (R_FAILED(rc)) {
        switchu::FileLog::log("[control-cache] threadStart FAIL: 0x%X", rc);
        threadClose(&g_controlCacheThread);
        return rc;
    }

    switchu::FileLog::log("[control-cache] thread started");
    g_controlCacheStarted = true;
    return 0;
}

void stopControlCacheWorker() {
    if (!g_controlCacheStarted)
        return;
    g_controlCacheRunning.store(false);
    threadWaitForExit(&g_controlCacheThread);
    threadClose(&g_controlCacheThread);
    g_controlCacheStarted = false;
}

} // namespace switchu::daemon::core
