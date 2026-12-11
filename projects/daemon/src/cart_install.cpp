#include "cart_install.hpp"

#include <switchu/file_log.hpp>
#include <switch.h>

#include <algorithm>
#include <cstdarg>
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

// The daemon has little memory of its own: the copy uses the biggest buffer
// it can get, down to a 64 KB one kept for this. (OmniLaunch-Mod)
alignas(0x1000) u8 g_fallbackBuf[64 * 1024];
std::size_t g_chunk = sizeof(g_fallbackBuf);

enum State { Copying = 1, Done = 2, Failed = 3, Cancelled = 4 };

Thread g_thread;
Result g_lastRc = 0; // the call that failed, shown to the owner with the reason

// Every step also goes to cart_install/log.txt, written straight away (the
// daemon's own log is buffered and only reaches the card later).
void dlog(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void dlog(const char* fmt, ...) {
    char line[256];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    FileLog::log("[cart-install] %s", line);
    if (FILE* f = std::fopen("sdmc:/config/OmniLaunch/cart_install/log.txt", "a")) {
        std::fprintf(f, "%s\n", line);
        std::fflush(f);
        std::fclose(f);
        // On the card now: if the console stops on the next step, this line
        // tells which one it was.
        fsdevCommitDevice("sdmc");
    }
}
alignas(0x1000) u8 g_stack[0x20000];

bool exists(const char* path) {
    struct stat st{};
    return stat(path, &st) == 0;
}

void writeProgress(u64 id, s64 done, s64 total, int state, const char* reason) {
    mkdir(kDir, 0777);
    const std::string tmp = std::string(kProgress) + ".tmp";
    if (FILE* f = std::fopen(tmp.c_str(), "w")) {
        std::fprintf(f, "%016llx %lld %lld %d %s %X\n", static_cast<unsigned long long>(id),
                     static_cast<long long>(done), static_cast<long long>(total), state,
                     reason && *reason ? reason : "-", state == Failed ? g_lastRc : 0);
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
    if (Result r = ncmContentStorageGetSizeFromContentId(&src, &size, &info.content_id); R_FAILED(r)) {
        g_lastRc = r;
        dlog("size rc=0x%X", r);
        return "card";
    }
    NcmPlaceHolderId ph{};
    if (Result r = ncmContentStorageGeneratePlaceHolderId(&dst, &ph); R_FAILED(r)) {
        g_lastRc = r;
        dlog("placeholder id rc=0x%X", r);
        return "placeholder";
    }
    Result rc = ncmContentStorageCreatePlaceHolder(&dst, &info.content_id, &ph, size);
    if (R_FAILED(rc)) {
        g_lastRc = rc;
        dlog("create placeholder rc=0x%X size=%lld", rc, static_cast<long long>(size));
        return "create";
    }
    dlog("copy content %02X%02X%02X%02X... %lld bytes", info.content_id.c[0], info.content_id.c[1],
         info.content_id.c[2], info.content_id.c[3], static_cast<long long>(size));
    for (s64 off = 0; off < size;) {
        if (exists(kCancel)) {
            cancelled = true;
            ncmContentStorageDeletePlaceHolder(&dst, &ph);
            return "cancel";
        }
        const std::size_t n = static_cast<std::size_t>(std::min<s64>(static_cast<s64>(g_chunk), size - off));
        rc = ncmContentStorageReadContentIdFile(&src, buf, n, &info.content_id, off);
        if (R_FAILED(rc)) {
            g_lastRc = rc;
            dlog("read rc=0x%X at %lld", rc, static_cast<long long>(off));
            ncmContentStorageDeletePlaceHolder(&dst, &ph);
            return "card";
        }
        rc = ncmContentStorageWritePlaceHolder(&dst, &ph, static_cast<u64>(off), buf, n);
        if (R_FAILED(rc)) {
            g_lastRc = rc;
            dlog("write rc=0x%X at %lld", rc, static_cast<long long>(off));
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
        g_lastRc = rc;
        dlog("register rc=0x%X", rc);
        ncmContentStorageDeletePlaceHolder(&dst, &ph);
        return "register";
    }
    return nullptr;
}


// The newest version of `id` installed on the console itself (micro SD or
// system memory), 0 if none. ns lists a game card's own update too, so ask
// ncm about each storage instead.
u32 installedVersion(u64 id) {
    u32 best = 0;
    for (NcmStorageId sid : {NcmStorageId_SdCard, NcmStorageId_BuiltInUser}) {
        NcmContentMetaDatabase db{};
        if (R_FAILED(ncmOpenContentMetaDatabase(&db, sid)))
            continue;
        NcmContentMetaKey key{};
        if (R_SUCCEEDED(ncmContentMetaDatabaseGetLatestContentMetaKey(&db, &key, id)))
            best = std::max(best, key.version);
        ncmContentMetaDatabaseClose(&db);
    }
    return best;
}

// A game card's update and DLC are encrypted with a title key: their tickets
// sit in the card's secure partition (<rights id>.tik / .cert). They are
// handed to es so the copies on the console can be opened without the card.
int importCardTickets() {
    FsDeviceOperator op{};
    if (Result r = fsOpenDeviceOperator(&op); R_FAILED(r)) {
        dlog("device operator rc=0x%X", r);
        return -1;
    }
    FsGameCardHandle handle{};
    Result r = fsDeviceOperatorGetGameCardHandle(&op, &handle);
    fsDeviceOperatorClose(&op);
    if (R_FAILED(r)) {
        dlog("game card handle rc=0x%X", r);
        return -1;
    }
    FsFileSystem fs{};
    if (r = fsOpenGameCardFileSystem(&fs, &handle, FsGameCardPartition_Secure); R_FAILED(r)) {
        dlog("secure partition rc=0x%X", r);
        return -1;
    }
    Service es{};
    if (r = smGetService(&es, "es"); R_FAILED(r)) {
        dlog("es rc=0x%X", r);
        fsFsClose(&fs);
        return -1;
    }
    int imported = 0;
    FsDir dir{};
    if (R_SUCCEEDED(fsFsOpenDirectory(&fs, "/", FsDirOpenMode_ReadFiles, &dir))) {
        FsDirectoryEntry entries[32];
        s64 n = 0;
        while (R_SUCCEEDED(fsDirRead(&dir, &n, 32, entries)) && n > 0) {
            for (s64 i = 0; i < n; ++i) {
                const std::string name = entries[i].name;
                if (name.size() < 5 || name.compare(name.size() - 4, 4, ".tik") != 0)
                    continue;
                const std::string stem = name.substr(0, name.size() - 4);
                auto readAll = [&](const std::string& path, std::vector<u8>& out) {
                    FsFile f{};
                    char p[0x301];
                    std::snprintf(p, sizeof(p), "/%s", path.c_str());
                    if (R_FAILED(fsFsOpenFile(&fs, p, FsOpenMode_Read, &f)))
                        return false;
                    s64 size = 0;
                    bool ok = R_SUCCEEDED(fsFileGetSize(&f, &size)) && size > 0 && size < 0x10000;
                    if (ok) {
                        out.resize(static_cast<std::size_t>(size));
                        u64 got = 0;
                        ok = R_SUCCEEDED(fsFileRead(&f, 0, out.data(), out.size(), FsReadOption_None, &got)) &&
                             got == out.size();
                    }
                    fsFileClose(&f);
                    return ok;
                };
                std::vector<u8> tik, cert;
                if (!readAll(name, tik) || !readAll(stem + ".cert", cert)) {
                    dlog("ticket %s: could not read", name.c_str());
                    continue;
                }
                // es ImportTicket (cmd 1): ticket and certificate chain.
                const Result ir = serviceDispatch(&es, 1,
                    .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_In,
                                     SfBufferAttr_HipcMapAlias | SfBufferAttr_In},
                    .buffers = {{tik.data(), tik.size()}, {cert.data(), cert.size()}});
                dlog("ticket %s import rc=0x%X", stem.c_str(), ir);
                if (R_SUCCEEDED(ir))
                    ++imported;
            }
        }
        fsDirClose(&dir);
    }
    serviceClose(&es);
    fsFsClose(&fs);
    return imported;
}

void install(u64 appId, NcmStorageId storage) {
    dlog("start %016llX to storage %d", static_cast<unsigned long long>(appId), storage);
    writeProgress(appId, 0, 0, Copying, nullptr);
    auto finish = [&](int state, const char* reason, s64 done, s64 total) {
        writeProgress(appId, done, total, state, reason);
        std::remove(kCancel);
        dlog("%016llX end state=%d reason=%s (%lld/%lld)", static_cast<unsigned long long>(appId),
                     state, reason ? reason : "-", static_cast<long long>(done), static_cast<long long>(total));
    };
    g_lastRc = 0;
    if (Result r = ncmInitialize(); R_FAILED(r)) {
        g_lastRc = r;
        finish(Failed, "ncm", 0, 0);
        return;
    }
    NcmContentMetaDatabase srcDb{}, dstDb{};
    NcmContentStorage srcCs{}, dstCs{};
    bool srcDbOk = false, dstDbOk = false, srcCsOk = false, dstCsOk = false;
    u8* buf = nullptr;
    bool bufOwned = false;
    s64 done = 0, total = 0;
    std::vector<Job> jobs;

    do {
        dlog("opening the game card");
        Result r1 = ncmOpenContentMetaDatabase(&srcDb, NcmStorageId_GameCard);
        Result r2 = ncmOpenContentStorage(&srcCs, NcmStorageId_GameCard);
        srcDbOk = R_SUCCEEDED(r1);
        srcCsOk = R_SUCCEEDED(r2);
        dlog("open card db rc=0x%X storage rc=0x%X", r1, r2);
        if (!srcDbOk || !srcCsOk) {
            g_lastRc = R_FAILED(r1) ? r1 : r2;
            finish(Failed, "card", 0, 0);
            break;
        }
        r1 = ncmOpenContentMetaDatabase(&dstDb, storage);
        r2 = ncmOpenContentStorage(&dstCs, storage);
        dstDbOk = R_SUCCEEDED(r1);
        dstCsOk = R_SUCCEEDED(r2);
        dlog("open target db rc=0x%X storage rc=0x%X", r1, r2);
        if (!dstDbOk || !dstCsOk) {
            g_lastRc = R_FAILED(r1) ? r1 : r2;
            finish(Failed, "storage", 0, 0);
            break;
        }

        // What the card holds for this game: the game, its update and its
        // DLC. An update older than the one already installed is left out.
        // An update already on the console (as new as the card's, or newer)
        // stays; otherwise the card's own update is installed too, so the
        // game opens at the same version without the card.
        const u32 installedPatch = installedVersion(appId | 0x800);
        dlog("update on the console: v%u", installedPatch);
        NcmContentMetaKey keys[64] = {};
        s32 listed = 0, written = 0;
        if (Result r = ncmContentMetaDatabaseList(&srcDb, &listed, &written, keys, 64, NcmContentMetaType_Unknown, 0, 0,
                                                  UINT64_MAX, NcmContentInstallType_Full);
            R_FAILED(r)) {
            g_lastRc = r;
            dlog("list card metas rc=0x%X", r);
            finish(Failed, "list", 0, 0);
            break;
        }
        dlog("card holds %d metas", written);
        for (s32 i = 0; i < written; ++i)
            dlog("  meta %016llX v%u type 0x%X", static_cast<unsigned long long>(keys[i].id), keys[i].version, keys[i].type);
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
            if (Result r = ncmContentMetaDatabaseGetSize(&srcDb, &metaSize, &k); R_FAILED(r) || metaSize == 0) {
                dlog("meta size rc=0x%X", r);
                continue;
            }
            job.meta.resize(metaSize);
            u64 got = 0;
            if (Result r = ncmContentMetaDatabaseGet(&srcDb, &k, &got, job.meta.data(), metaSize); R_FAILED(r)) {
                dlog("meta get rc=0x%X", r);
                continue;
            }
            job.meta.resize(got);
            NcmContentInfo infos[32] = {};
            s32 ni = 0;
            if (Result r = ncmContentMetaDatabaseListContentInfo(&srcDb, &ni, infos, 32, &k, 0); R_FAILED(r)) {
                dlog("content infos rc=0x%X", r);
                continue;
            }
            dlog("  %016llX: %d contents", static_cast<unsigned long long>(k.id), ni);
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
            finish(Failed, "nogame", 0, 0);
            break;
        }
        dlog("to copy: %zu metas, %lld bytes", jobs.size(), static_cast<long long>(total));
        s64 freeSpace = 0;
        if (R_SUCCEEDED(nsGetFreeSpaceSize(storage, &freeSpace)) && freeSpace < total + 64LL * 1024 * 1024) {
            finish(Failed, "space", 0, total);
            break;
        }
        bool owned = false;
        for (std::size_t want : {std::size_t(1) << 20, std::size_t(512) << 10, std::size_t(256) << 10,
                                 std::size_t(128) << 10}) {
            buf = static_cast<u8*>(std::malloc(want));
            if (buf) {
                g_chunk = want;
                owned = true;
                break;
            }
        }
        if (!buf) {
            buf = g_fallbackBuf;
            g_chunk = sizeof(g_fallbackBuf);
        }
        bufOwned = owned;
        dlog("copy buffer %zu KB", g_chunk / 1024);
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
        if (std::any_of(jobs.begin(), jobs.end(), [](const Job& j) { return j.key.type != NcmContentMetaType_Application; })) {
            const int t = importCardTickets();
            dlog("tickets imported: %d", t);
        }
        dlog("contents copied; recording the game");
        for (const auto& job : jobs) {
            const Result rc = ncmContentMetaDatabaseSet(&dstDb, &job.key, job.meta.data(), job.meta.size());
            if (R_FAILED(rc)) {
                g_lastRc = rc;
                dlog("meta set rc=0x%X", rc);
                reason = "metaset";
                break;
            }
        }
        if (!reason) {
            if (Result r = ncmContentMetaDatabaseCommit(&dstDb); R_FAILED(r)) {
                g_lastRc = r;
                dlog("commit rc=0x%X", r);
                reason = "commit";
            }
        }
        if (reason) {
            finish(Failed, reason, done, total);
            break;
        }

        Service am{};
        if (Result r = nsGetApplicationManagerInterface(&am); R_FAILED(r)) {
            g_lastRc = r;
            dlog("ns am rc=0x%X", r);
            finish(Failed, "ns", done, total);
            break;
        }
        std::vector<ContentStorageRecord> old, records;
        Result rc = listRecordContentMeta(&am, appId, old);
        if (R_FAILED(rc))
            dlog("list records rc=0x%X", rc);
        for (const auto& r : old) {
            dlog("  record %016llX v%u type 0x%X storage %u", static_cast<unsigned long long>(r.key.id), r.key.version,
                 r.key.type, r.storageId);
            const bool replaced = std::any_of(jobs.begin(), jobs.end(), [&](const Job& j) { return sameKey(j.key, r.key); });
            // What stays on the game card only is left out: with the card
            // out, ns would look for it there and the game would not open.
            // Putting the card back in adds it again by itself.
            if (!replaced && r.storageId != NcmStorageId_GameCard)
                records.push_back(r);
        }
        for (const auto& job : jobs) {
            ContentStorageRecord r{};
            r.key = job.key;
            r.storageId = static_cast<u8>(storage);
            records.push_back(r);
        }
        dlog("records listed (%zu)", old.size());
        rc = deleteRecord(&am, appId);
        dlog("delete record rc=0x%X (had %zu, now %zu)", rc, old.size(), records.size());
        rc = pushRecord(&am, appId, records);
        if (R_FAILED(rc)) {
            dlog("push record rc=0x%X; putting the old one back", rc);
            if (!old.empty())
                pushRecord(&am, appId, old);
            g_lastRc = rc;
            serviceClose(&am);
            finish(Failed, "record", done, total);
            break;
        }
        serviceClose(&am);
        finish(Done, nullptr, total, total);
    } while (false);

    if (bufOwned)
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
        if (n == 2 && id != 0 && (storage == NcmStorageId_SdCard || storage == NcmStorageId_BuiltInUser)) {
            dlog("request %016llX storage %d", id, storage);
            install(id, static_cast<NcmStorageId>(storage));
        }
    }
}

} // namespace

void start() {
    if (R_FAILED(threadCreate(&g_thread, worker, nullptr, g_stack, sizeof(g_stack), 0x3E, -2))) {
        dlog("threadCreate failed");
        return;
    }
    threadStart(&g_thread);
}

} // namespace switchu::daemon::cart_install
