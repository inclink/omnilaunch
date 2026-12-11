#include "cart_install.hpp"

#include <switchu/file_log.hpp>
#include <switch.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <sys/stat.h>
#include <vector>

namespace switchu::daemon::cart_install {
namespace {

constexpr const char* kDir = "sdmc:/config/OmniLaunch/cart_install";
constexpr const char* kRequest = "sdmc:/config/OmniLaunch/cart_install/request.txt";
constexpr const char* kCancel = "sdmc:/config/OmniLaunch/cart_install/cancel";
constexpr const char* kProgress = "sdmc:/config/OmniLaunch/cart_install/progress.txt";

constexpr std::size_t kChunk = 1024 * 1024;

enum State { Copying = 1, Done = 2, Failed = 3, Cancelled = 4 };

Thread g_thread;
alignas(0x1000) u8 g_stack[0x8000];

bool exists(const char* path) {
    struct stat st{};
    return stat(path, &st) == 0;
}

void writeProgress(u64 id, s64 done, s64 total, int state, const char* reason) {
    mkdir(kDir, 0777);
    const std::string tmp = std::string(kProgress) + ".tmp";
    if (FILE* f = std::fopen(tmp.c_str(), "w")) {
        std::fprintf(f, "%016llx %lld %lld %d %s\n", static_cast<unsigned long long>(id),
                     static_cast<long long>(done), static_cast<long long>(total), state,
                     reason && *reason ? reason : "-");
        std::fclose(f);
        std::remove(kProgress);
        std::rename(tmp.c_str(), kProgress);
    }
}

// ns IApplicationManagerInterface commands libnx does not wrap.
struct ContentStorageRecord {
    NcmContentMetaKey key;
    u8 storageId;
    u8 pad[7];
};
static_assert(sizeof(ContentStorageRecord) == 0x18);

Result listRecordContentMeta(Service* srv, u64 appId, std::vector<ContentStorageRecord>& out) {
    out.clear();
    for (u64 offset = 0;; ) {
        ContentStorageRecord buf[16] = {};
        u32 read = 0;
        const struct { u64 offset; u64 id; } in = {offset, appId};
        const Result rc = serviceDispatchInOut(srv, 17, in, read,
            .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_Out},
            .buffers = {{buf, sizeof(buf)}});
        if (R_FAILED(rc))
            return rc;
        for (u32 i = 0; i < read && i < 16; ++i)
            out.push_back(buf[i]);
        if (read < 16)
            return 0;
        offset += read;
    }
}

Result deleteRecord(Service* srv, u64 appId) { return serviceDispatchIn(srv, 27, appId); }

Result pushRecord(Service* srv, u64 appId, const std::vector<ContentStorageRecord>& records) {
    const struct { u8 lastModifiedEvent; u8 pad[7]; u64 id; } in = {3, {}, appId};
    return serviceDispatchIn(srv, 16, in,
        .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_In},
        .buffers = {{records.data(), records.size() * sizeof(ContentStorageRecord)}});
}

bool sameKey(const NcmContentMetaKey& a, const NcmContentMetaKey& b) {
    return a.id == b.id && a.version == b.version && a.type == b.type;
}

struct Job {
    NcmContentMetaKey key;
    std::vector<u8> meta;
    std::vector<NcmContentInfo> contents;
};

// Copies one content from the card to the console. 0 ok, else the reason.
const char* copyContent(NcmContentStorage& src, NcmContentStorage& dst, const NcmContentInfo& info, u8* buf,
                        u64 appId, s64& done, s64 total, u64& lastWrite, bool& cancelled) {
    bool has = false;
    if (R_SUCCEEDED(ncmContentStorageHas(&dst, &has, &info.content_id)) && has) {
        u64 size = 0;
        ncmContentInfoSizeToU64(&info, &size);
        done += static_cast<s64>(size);
        return nullptr;
    }
    s64 size = 0;
    if (R_FAILED(ncmContentStorageGetSizeFromContentId(&src, &size, &info.content_id)))
        return "card";
    NcmPlaceHolderId ph{};
    if (R_FAILED(ncmContentStorageGeneratePlaceHolderId(&dst, &ph)))
        return "fail";
    Result rc = ncmContentStorageCreatePlaceHolder(&dst, &info.content_id, &ph, size);
    if (R_FAILED(rc)) {
        FileLog::log("[cart-install] create placeholder rc=0x%X", rc);
        return "space";
    }
    for (s64 off = 0; off < size;) {
        if (exists(kCancel)) {
            cancelled = true;
            ncmContentStorageDeletePlaceHolder(&dst, &ph);
            return "cancel";
        }
        const std::size_t n = static_cast<std::size_t>(std::min<s64>(static_cast<s64>(kChunk), size - off));
        rc = ncmContentStorageReadContentIdFile(&src, buf, n, &info.content_id, off);
        if (R_FAILED(rc)) {
            FileLog::log("[cart-install] read rc=0x%X at %lld", rc, static_cast<long long>(off));
            ncmContentStorageDeletePlaceHolder(&dst, &ph);
            return "card";
        }
        rc = ncmContentStorageWritePlaceHolder(&dst, &ph, static_cast<u64>(off), buf, n);
        if (R_FAILED(rc)) {
            FileLog::log("[cart-install] write rc=0x%X at %lld", rc, static_cast<long long>(off));
            ncmContentStorageDeletePlaceHolder(&dst, &ph);
            return "write";
        }
        off += static_cast<s64>(n);
        done += static_cast<s64>(n);
        const u64 now = armTicksToNs(armGetSystemTick()) / 1000000ULL;
        if (now - lastWrite >= 700) {
            lastWrite = now;
            writeProgress(appId, done, total, Copying, nullptr);
        }
    }
    rc = ncmContentStorageRegister(&dst, &info.content_id, &ph);
    if (R_FAILED(rc)) {
        FileLog::log("[cart-install] register rc=0x%X", rc);
        ncmContentStorageDeletePlaceHolder(&dst, &ph);
        return "fail";
    }
    return nullptr;
}

void install(u64 appId, NcmStorageId storage) {
    FileLog::log("[cart-install] start %016llX to storage %d", static_cast<unsigned long long>(appId), storage);
    writeProgress(appId, 0, 0, Copying, nullptr);
    auto finish = [&](int state, const char* reason, s64 done, s64 total) {
        writeProgress(appId, done, total, state, reason);
        std::remove(kCancel);
        FileLog::log("[cart-install] %016llX end state=%d reason=%s (%lld/%lld)", static_cast<unsigned long long>(appId),
                     state, reason ? reason : "-", static_cast<long long>(done), static_cast<long long>(total));
    };
    if (R_FAILED(ncmInitialize())) {
        finish(Failed, "fail", 0, 0);
        return;
    }
    NcmContentMetaDatabase srcDb{}, dstDb{};
    NcmContentStorage srcCs{}, dstCs{};
    bool srcDbOk = false, dstDbOk = false, srcCsOk = false, dstCsOk = false;
    u8* buf = nullptr;
    s64 done = 0, total = 0;
    std::vector<Job> jobs;

    do {
        srcDbOk = R_SUCCEEDED(ncmOpenContentMetaDatabase(&srcDb, NcmStorageId_GameCard));
        srcCsOk = R_SUCCEEDED(ncmOpenContentStorage(&srcCs, NcmStorageId_GameCard));
        if (!srcDbOk || !srcCsOk) {
            finish(Failed, "card", 0, 0);
            break;
        }
        dstDbOk = R_SUCCEEDED(ncmOpenContentMetaDatabase(&dstDb, storage));
        dstCsOk = R_SUCCEEDED(ncmOpenContentStorage(&dstCs, storage));
        if (!dstDbOk || !dstCsOk) {
            finish(Failed, "storage", 0, 0);
            break;
        }

        // What the card holds for this game: the game, its update and its
        // DLC. An update older than the one already installed is left out.
        u32 installedPatch = 0;
        {
            NsApplicationContentMetaStatus st[32] = {};
            s32 n = 0;
            if (R_SUCCEEDED(nsListApplicationContentMetaStatus(appId, 0, st, 32, &n)))
                for (s32 i = 0; i < n; ++i)
                    if (st[i].meta_type == NcmContentMetaType_Patch && st[i].storageID != NcmStorageId_GameCard)
                        installedPatch = std::max(installedPatch, st[i].version);
        }
        NcmContentMetaKey keys[64] = {};
        s32 listed = 0, written = 0;
        if (R_FAILED(ncmContentMetaDatabaseList(&srcDb, &listed, &written, keys, 64, NcmContentMetaType_Unknown, 0, 0,
                                                UINT64_MAX, NcmContentInstallType_Full))) {
            finish(Failed, "card", 0, 0);
            break;
        }
        const u64 base = appId & ~0xFFFULL;
        for (s32 i = 0; i < written; ++i) {
            const auto& k = keys[i];
            const bool app = k.type == NcmContentMetaType_Application && k.id == appId;
            const bool patch = k.type == NcmContentMetaType_Patch && k.id == (appId | 0x800) && k.version > installedPatch;
            const bool dlc = k.type == NcmContentMetaType_AddOnContent && (k.id & ~0xFFFULL) == base + 0x1000;
            if (!app && !patch && !dlc)
                continue;
            Job job;
            job.key = k;
            u64 metaSize = 0;
            if (R_FAILED(ncmContentMetaDatabaseGetSize(&srcDb, &metaSize, &k)) || metaSize == 0)
                continue;
            job.meta.resize(metaSize);
            u64 got = 0;
            if (R_FAILED(ncmContentMetaDatabaseGet(&srcDb, &k, &got, job.meta.data(), metaSize)))
                continue;
            job.meta.resize(got);
            NcmContentInfo infos[32] = {};
            s32 ni = 0;
            if (R_FAILED(ncmContentMetaDatabaseListContentInfo(&srcDb, &ni, infos, 32, &k, 0)))
                continue;
            for (s32 c = 0; c < ni; ++c) {
                job.contents.push_back(infos[c]);
                u64 sz = 0;
                ncmContentInfoSizeToU64(&infos[c], &sz);
                total += static_cast<s64>(sz);
            }
            jobs.push_back(std::move(job));
        }
        if (jobs.empty() || std::none_of(jobs.begin(), jobs.end(), [](const Job& j) {
                return j.key.type == NcmContentMetaType_Application;
            })) {
            finish(Failed, "card", 0, 0);
            break;
        }
        s64 freeSpace = 0;
        if (R_SUCCEEDED(nsGetFreeSpaceSize(storage, &freeSpace)) && freeSpace < total + 64LL * 1024 * 1024) {
            finish(Failed, "space", 0, total);
            break;
        }
        buf = static_cast<u8*>(std::malloc(kChunk));
        if (!buf) {
            finish(Failed, "fail", 0, total);
            break;
        }
        writeProgress(appId, 0, total, Copying, nullptr);

        // Copy every content, then record the game as installed.
        u64 lastWrite = 0;
        bool cancelled = false;
        const char* reason = nullptr;
        for (const auto& job : jobs) {
            for (const auto& info : job.contents) {
                reason = copyContent(srcCs, dstCs, info, buf, appId, done, total, lastWrite, cancelled);
                if (reason) break;
            }
            if (reason) break;
        }
        if (cancelled) {
            finish(Cancelled, "cancel", done, total);
            break;
        }
        if (reason) {
            finish(Failed, reason, done, total);
            break;
        }
        for (const auto& job : jobs) {
            const Result rc = ncmContentMetaDatabaseSet(&dstDb, &job.key, job.meta.data(), job.meta.size());
            if (R_FAILED(rc)) {
                FileLog::log("[cart-install] meta set rc=0x%X", rc);
                reason = "fail";
                break;
            }
        }
        if (!reason && R_FAILED(ncmContentMetaDatabaseCommit(&dstDb)))
            reason = "fail";
        if (reason) {
            finish(Failed, reason, done, total);
            break;
        }

        Service am{};
        if (R_FAILED(nsGetApplicationManagerInterface(&am))) {
            finish(Failed, "fail", done, total);
            break;
        }
        std::vector<ContentStorageRecord> old, records;
        Result rc = listRecordContentMeta(&am, appId, old);
        if (R_FAILED(rc))
            FileLog::log("[cart-install] list records rc=0x%X", rc);
        for (const auto& r : old) {
            const bool replaced = std::any_of(jobs.begin(), jobs.end(), [&](const Job& j) { return sameKey(j.key, r.key); });
            if (!replaced)
                records.push_back(r);
        }
        for (const auto& job : jobs) {
            ContentStorageRecord r{};
            r.key = job.key;
            r.storageId = static_cast<u8>(storage);
            records.push_back(r);
        }
        rc = deleteRecord(&am, appId);
        FileLog::log("[cart-install] delete record rc=0x%X (had %zu, now %zu)", rc, old.size(), records.size());
        rc = pushRecord(&am, appId, records);
        if (R_FAILED(rc)) {
            FileLog::log("[cart-install] push record rc=0x%X; putting the old one back", rc);
            if (!old.empty())
                pushRecord(&am, appId, old);
            serviceClose(&am);
            finish(Failed, "fail", done, total);
            break;
        }
        serviceClose(&am);
        finish(Done, nullptr, total, total);
    } while (false);

    std::free(buf);
    if (dstCsOk) ncmContentStorageClose(&dstCs);
    if (srcCsOk) ncmContentStorageClose(&srcCs);
    if (dstDbOk) ncmContentMetaDatabaseClose(&dstDb);
    if (srcDbOk) ncmContentMetaDatabaseClose(&srcDb);
    ncmExit();
}

void worker(void*) {
    // A copy cut off by a restart is not running any more.
    if (FILE* f = std::fopen(kProgress, "r")) {
        unsigned long long id = 0;
        long long d = 0, t = 0;
        int state = 0;
        const int n = std::fscanf(f, "%llx %lld %lld %d", &id, &d, &t, &state);
        std::fclose(f);
        if (n == 4 && state == Copying)
            writeProgress(id, d, t, Failed, "restart");
    }
    while (true) {
        svcSleepThread(1'000'000'000ULL);
        FILE* f = std::fopen(kRequest, "r");
        if (!f)
            continue;
        unsigned long long id = 0;
        int storage = 0;
        const int n = std::fscanf(f, "%llx %d", &id, &storage);
        std::fclose(f);
        std::remove(kRequest);
        std::remove(kCancel);
        if (n == 2 && id != 0 && (storage == NcmStorageId_SdCard || storage == NcmStorageId_BuiltInUser))
            install(id, static_cast<NcmStorageId>(storage));
    }
}

} // namespace

void start() {
    if (R_FAILED(threadCreate(&g_thread, worker, nullptr, g_stack, sizeof(g_stack), 0x3E, -2))) {
        FileLog::log("[cart-install] threadCreate failed");
        return;
    }
    threadStart(&g_thread);
}

} // namespace switchu::daemon::cart_install
