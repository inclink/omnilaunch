#include "cart_install.hpp"
#include "daemon_state.hpp"
#include "usb_module.hpp"

#include <switchu/file_log.hpp>
#include <switchu/usb_loader.hpp>
#include <switch.h>

#include <algorithm>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string>
#include <sys/stat.h>
#include <utility>
#include <vector>

namespace switchu::daemon::cart_install {
namespace {

constexpr const char* kDir = "sdmc:/config/OmniLaunch/cart_install";
constexpr const char* kRequest = "sdmc:/config/OmniLaunch/cart_install/request.txt";
constexpr const char* kCancel = "sdmc:/config/OmniLaunch/cart_install/cancel";
constexpr const char* kDrive = "sdmc:/config/OmniLaunch/cart_install/drive.txt";
constexpr const char* kEject = "sdmc:/config/OmniLaunch/cart_install/eject.txt";
constexpr const char* kIconsFixed = "sdmc:/config/OmniLaunch/cart_install/usb_icons_fixed";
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

void writeProgress(u64 id, s64 done, s64 total, int state, const char* reason);

// A game in front (OmniLaunch-Mod): the install waits. Reading the card for
// both slows the game, and the game's record must not change while it runs.
std::atomic<bool> g_gameInFront{false};
std::atomic<u64> g_openGame{0}; // in front or behind HOME
// What the copy is doing, for the menu: "-" installing, "tousb" or "check".
const char* g_activity = nullptr;

void waitWhileGameInFront(u64 id, s64 done, s64 total) {
    if (!g_gameInFront.load())
        return;
    dlog("game in front: install paused");
    writeProgress(id, done, total, Copying, "paused");
    while (g_gameInFront.load() && !exists(kCancel))
        svcSleepThread(500'000'000ULL);
    dlog("install resumed");
    writeProgress(id, done, total, Copying, g_activity);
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


// ── Game card NCAs (OmniLaunch-Mod) ─────────────────────────────────────────
// Every NCA on a game card says so in its header ("distribution: game
// card"), and the system refuses to open such an NCA from the micro SD or
// the system memory. Installing one means changing that byte to "download",
// as the tools that turn a card dump into an installable package do. The
// header is encrypted with the console's header key, read from the owner's
// own prod.keys (made on this console with Lockpick_RCM); nothing of the
// sort ships with OmniLaunch. The header's signature no longer matches
// afterwards, which the signature patches (sys-patch) accept.
u8 g_headerKey[32];
bool g_headerKeyLoaded = false;

bool loadHeaderKey() {
    if (g_headerKeyLoaded)
        return true;
    for (const char* path : {"sdmc:/switch/prod.keys", "sdmc:/prod.keys", "sdmc:/switch/keys.txt"}) {
        FILE* f = std::fopen(path, "r");
        if (!f)
            continue;
        char line[512];
        while (std::fgets(line, sizeof(line), f)) {
            char name[96] = {}, hex[160] = {};
            if (std::sscanf(line, " %95[^ =] = %159s", name, hex) != 2)
                continue;
            if (std::strcmp(name, "header_key") != 0 || std::strlen(hex) < 64)
                continue;
            for (int i = 0; i < 32; ++i) {
                unsigned v = 0;
                std::sscanf(hex + i * 2, "%2x", &v);
                g_headerKey[i] = static_cast<u8>(v);
            }
            g_headerKeyLoaded = true;
            break;
        }
        std::fclose(f);
        if (g_headerKeyLoaded) {
            dlog("header key from %s", path);
            return true;
        }
    }
    return false;
}

void xtsHeader(u8* data, bool encrypt) {
    Aes128XtsContext ctx;
    aes128XtsContextCreate(&ctx, g_headerKey, g_headerKey + 16, encrypt);
    for (u64 sector = 0; sector < 6; ++sector) {
        aes128XtsContextResetSector(&ctx, sector, true);
        u8* p = data + sector * 0x200;
        if (encrypt)
            aes128XtsEncrypt(&ctx, p, p, 0x200);
        else
            aes128XtsDecrypt(&ctx, p, p, 0x200);
    }
}

// 1 game card NCA (patched in `data` when `patch`), 0 already a download
// one, -1 not an NCA header.
int gameCardHeader(u8* data, bool patch) {
    u8 hdr[0xC00];
    std::memcpy(hdr, data, sizeof(hdr));
    xtsHeader(hdr, false);
    if (std::memcmp(hdr + 0x200, "NCA3", 4) != 0 && std::memcmp(hdr + 0x200, "NCA2", 4) != 0)
        return -1;
    if (hdr[0x204] != 1)
        return 0;
    if (patch) {
        hdr[0x204] = 0; // download
        xtsHeader(hdr, true);
        std::memcpy(data, hdr, sizeof(hdr));
    }
    return 1;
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
        // Already there: kept only if it is a usable (download) NCA. One
        // copied as it is on the card by an earlier version is done again.
        static u8 head[0xC00];
        int kind = 0;
        if (R_SUCCEEDED(ncmContentStorageReadContentIdFile(&dst, head, sizeof(head), &info.content_id, 0)))
            kind = gameCardHeader(head, false);
        if (kind != 1) {
            u64 size = 0;
            ncmContentInfoSizeToU64(&info, &size);
            done += static_cast<s64>(size);
            return nullptr;
        }
        dlog("copy %02X%02X... is a game card NCA: copying it again", info.content_id.c[0], info.content_id.c[1]);
        ncmContentStorageDelete(&dst, &info.content_id);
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
        waitWhileGameInFront(appId, done, total);
        if (exists(kCancel)) {
            cancelled = true;
            ncmContentStorageDeletePlaceHolder(&dst, &ph);
            return "cancel";
        }
        const std::size_t n = static_cast<std::size_t>(std::min<s64>(static_cast<s64>(g_chunk), size - off));
        rc = ncmContentStorageReadContentIdFile(&src, buf, n, &info.content_id, off);
        // After the console sleeps the game card comes back with a new
        // handle: reopen it and go on from the same place (OmniLaunch-Mod).
        // Up to half a minute; a card taken out ends the install.
        for (int retry = 0; R_FAILED(rc) && retry < 30 && !exists(kCancel); ++retry) {
            if (retry == 0)
                dlog("read rc=0x%X at %lld: waiting for the game card", rc, static_cast<long long>(off));
            svcSleepThread(1'000'000'000ULL);
            ncmContentStorageClose(&src);
            if (R_SUCCEEDED(ncmOpenContentStorage(&src, NcmStorageId_GameCard)))
                rc = ncmContentStorageReadContentIdFile(&src, buf, n, &info.content_id, off);
        }
        if (R_FAILED(rc)) {
            g_lastRc = rc;
            dlog("read rc=0x%X at %lld", rc, static_cast<long long>(off));
            ncmContentStorageDeletePlaceHolder(&dst, &ph);
            return "card";
        }
        if (off == 0 && n >= 0xC00) {
            const int kind = gameCardHeader(buf, true);
            dlog("  header: %s", kind == 1 ? "game card -> download" : kind == 0 ? "download" : "not an NCA");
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
        if (!loadHeaderKey()) {
            dlog("no header_key: put prod.keys (Lockpick_RCM) in /switch on the micro SD");
            finish(Failed, "keys", 0, total);
            break;
        }
        // A copy left on the other storage by an earlier install (micro SD vs
        // system memory) is removed: one copy, where it was asked for.
        {
            const NcmStorageId other = storage == NcmStorageId_SdCard ? NcmStorageId_BuiltInUser : NcmStorageId_SdCard;
            NcmContentMetaDatabase odb{};
            NcmContentStorage ocs{};
            if (R_SUCCEEDED(ncmOpenContentMetaDatabase(&odb, other))) {
                if (R_SUCCEEDED(ncmOpenContentStorage(&ocs, other))) {
                    bool changed = false;
                    for (const auto& job : jobs) {
                        bool there = false;
                        if (R_FAILED(ncmContentMetaDatabaseHas(&odb, &there, &job.key)) || !there)
                            continue;
                        NcmContentInfo infos[32] = {};
                        s32 ni = 0;
                        ncmContentMetaDatabaseListContentInfo(&odb, &ni, infos, 32, &job.key, 0);
                        for (s32 c = 0; c < ni; ++c)
                            ncmContentStorageDelete(&ocs, &infos[c].content_id);
                        ncmContentMetaDatabaseRemove(&odb, &job.key);
                        changed = true;
                        dlog("removed the earlier copy of %016llX v%u from storage %d",
                             static_cast<unsigned long long>(job.key.id), job.key.version, other);
                    }
                    if (changed)
                        ncmContentMetaDatabaseCommit(&odb);
                    ncmContentStorageClose(&ocs);
                }
                ncmContentMetaDatabaseClose(&odb);
            }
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
        if (std::any_of(jobs.begin(), jobs.end(), [](const Job& j) { return j.key.type != NcmContentMetaType_Application; })) {
            const int t = importCardTickets();
            dlog("tickets imported: %d", t);
        }
        waitWhileGameInFront(appId, done, total);
        if (exists(kCancel)) {
            finish(Cancelled, "cancel", done, total);
            break;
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

// ── Games on a USB drive (USB Loader NX) ─────────────────────────────────────
// Its module lists them in the micro SD's content database and answers ncm's
// questions about them, so ncm says their contents are already on the card and
// reads them from the drive. What is really on the drive comes from the
// module's own list. The drive is only read: its copy stays, and the module
// ignores it from then on, since the installed one wins.
struct Staged {
    NcmContentId content;
    NcmPlaceHolderId placeholder;
};

// Copies one content to a placeholder, not registered yet: until every one is
// complete the game goes on being the one on the drive. 0 ok, else the reason.
const char* stageContent(NcmContentStorage& src, NcmContentStorage& dst, const NcmContentInfo& info, u8* buf, u64 appId,
                         std::vector<Staged>& staged, bool& checked, s64& done, s64 total, u64& lastWrite,
                         bool& cancelled) {
    s64 size = 0;
    if (Result r = ncmContentStorageGetSizeFromContentId(&src, &size, &info.content_id); R_FAILED(r)) {
        g_lastRc = r;
        dlog("size rc=0x%X", r);
        return "drive";
    }
    Staged item{info.content_id, {}};
    Result rc = ncmContentStorageGeneratePlaceHolderId(&dst, &item.placeholder);
    if (R_SUCCEEDED(rc))
        rc = ncmContentStorageCreatePlaceHolder(&dst, &info.content_id, &item.placeholder, size);
    if (R_FAILED(rc)) {
        g_lastRc = rc;
        dlog("create placeholder rc=0x%X size=%lld", rc, static_cast<long long>(size));
        return "create";
    }
    staged.push_back(item); // from here on the caller deletes it if this fails
    dlog("usb content %02X%02X%02X%02X... %lld bytes", info.content_id.c[0], info.content_id.c[1],
         info.content_id.c[2], info.content_id.c[3], static_cast<long long>(size));
    Sha256Context sha;
    sha256ContextCreate(&sha);
    for (s64 off = 0; off < size;) {
        waitWhileGameInFront(appId, done, total);
        if (exists(kCancel)) {
            cancelled = true;
            return "cancel";
        }
        const std::size_t n = static_cast<std::size_t>(std::min<s64>(static_cast<s64>(g_chunk), size - off));
        rc = ncmContentStorageReadContentIdFile(&src, buf, n, &info.content_id, off);
        // The drive comes back on its own after the console sleeps.
        for (int retry = 0; R_FAILED(rc) && retry < 30 && !exists(kCancel); ++retry) {
            if (retry == 0)
                dlog("read rc=0x%X at %lld: waiting for the drive", rc, static_cast<long long>(off));
            svcSleepThread(1'000'000'000ULL);
            rc = ncmContentStorageReadContentIdFile(&src, buf, n, &info.content_id, off);
        }
        if (R_FAILED(rc)) {
            g_lastRc = rc;
            dlog("read rc=0x%X at %lld", rc, static_cast<long long>(off));
            return "drive";
        }
        sha256ContextUpdate(&sha, buf, n); // as it is on the drive
        if (off == 0 && n >= 0xC00) {
            const int kind = gameCardHeader(buf, true);
            dlog("  header: %s", kind == 1 ? "game card -> download" : kind == 0 ? "download" : "not an NCA");
        }
        rc = ncmContentStorageWritePlaceHolder(&dst, &item.placeholder, static_cast<u64>(off), buf, n);
        if (R_FAILED(rc)) {
            g_lastRc = rc;
            dlog("write rc=0x%X at %lld", rc, static_cast<long long>(off));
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
    // A content is named after its own SHA-256. A dump repacked with another
    // header does not match and still plays, so it is said, not refused.
    u8 hash[SHA256_HASH_SIZE];
    sha256ContextGetHash(&sha, hash);
    if (std::memcmp(hash, info.content_id.c, sizeof(info.content_id.c)) != 0) {
        dlog("  its SHA-256 is not its name: not checked");
        checked = false;
    }
    return nullptr;
}

void installFromUsb(u64 appId, NcmStorageId storage) {
    dlog("start %016llX from USB to storage %d", static_cast<unsigned long long>(appId), storage);
    writeProgress(appId, 0, 0, Copying, nullptr);
    auto finish = [&](int state, const char* reason, s64 done, s64 total) {
        writeProgress(appId, done, total, state, reason);
        std::remove(kCancel);
        dlog("%016llX end state=%d reason=%s (%lld/%lld)", static_cast<unsigned long long>(appId), state,
             reason ? reason : "-", static_cast<long long>(done), static_cast<long long>(total));
    };
    g_lastRc = 0;
    const auto onDrive = usb_loader::loadContentsOf(appId);
    if (onDrive.empty()) {
        finish(Failed, "nogame", 0, 0);
        return;
    }
    if (!loadHeaderKey()) {
        finish(Failed, "keys", 0, 0);
        return;
    }
    if (Result r = ncmInitialize(); R_FAILED(r)) {
        g_lastRc = r;
        finish(Failed, "ncm", 0, 0);
        return;
    }
    NcmContentMetaDatabase sdDb{}, dstDb{};
    NcmContentStorage sdCs{}, dstCs{};
    Service am{};
    bool sdDbOk = false, dstDbOk = false, sdCsOk = false, dstCsOk = false, amOk = false;
    u8* buf = nullptr;
    s64 done = 0, total = 0;
    std::vector<Job> jobs;
    std::vector<Staged> staged;

    do {
        Result r1 = ncmOpenContentMetaDatabase(&sdDb, NcmStorageId_SdCard);
        Result r2 = ncmOpenContentStorage(&sdCs, NcmStorageId_SdCard);
        Result r3 = ncmOpenContentMetaDatabase(&dstDb, storage);
        Result r4 = ncmOpenContentStorage(&dstCs, storage);
        sdDbOk = R_SUCCEEDED(r1);
        sdCsOk = R_SUCCEEDED(r2);
        dstDbOk = R_SUCCEEDED(r3);
        dstCsOk = R_SUCCEEDED(r4);
        dlog("open sd rc=0x%X 0x%X target rc=0x%X 0x%X", r1, r2, r3, r4);
        if (!sdDbOk || !sdCsOk || !dstDbOk || !dstCsOk) {
            g_lastRc = R_FAILED(r1) ? r1 : R_FAILED(r2) ? r2 : R_FAILED(r3) ? r3 : r4;
            finish(Failed, "storage", 0, 0);
            break;
        }
        // The game, its update and its DLC, as far as the drive has them whole.
        std::vector<NcmContentMetaKey> keys(256);
        s32 listed = 0, written = 0;
        if (Result r = ncmContentMetaDatabaseList(&sdDb, &listed, &written, keys.data(), static_cast<s32>(keys.size()),
                                                  NcmContentMetaType_Unknown, appId, 0, UINT64_MAX,
                                                  NcmContentInstallType_Full);
            R_FAILED(r)) {
            g_lastRc = r;
            finish(Failed, "list", 0, 0);
            break;
        }
        if (listed > written) { // never part of a game without saying so
            finish(Failed, "toomany", 0, 0);
            break;
        }
        const char* reason = nullptr;
        for (s32 i = 0; i < written && !reason; ++i) {
            Job job;
            job.key = keys[static_cast<std::size_t>(i)];
            u64 metaSize = 0, got = 0;
            Result r = ncmContentMetaDatabaseGetSize(&sdDb, &metaSize, &job.key);
            if (R_SUCCEEDED(r)) {
                job.meta.resize(metaSize);
                r = ncmContentMetaDatabaseGet(&sdDb, &job.key, &got, job.meta.data(), metaSize);
                job.meta.resize(R_SUCCEEDED(r) ? got : 0);
            }
            NcmContentInfo infos[32] = {};
            s32 ni = 0;
            for (s32 start = 0; R_SUCCEEDED(r); start += ni) {
                r = ncmContentMetaDatabaseListContentInfo(&sdDb, &ni, infos, 32, &job.key, start);
                if (R_FAILED(r) || ni <= 0)
                    break;
                job.contents.insert(job.contents.end(), infos, infos + ni);
                if (ni < 32)
                    break;
            }
            if (R_FAILED(r)) {
                g_lastRc = r;
                dlog("meta %016llX rc=0x%X", static_cast<unsigned long long>(job.key.id), r);
                reason = "list";
                break;
            }
            std::size_t here = 0;
            s64 bytes = 0;
            for (const auto& info : job.contents) {
                usb_loader::ContentId id;
                std::memcpy(id.data(), info.content_id.c, id.size());
                here += onDrive.count(id);
                u64 sz = 0;
                ncmContentInfoSizeToU64(&info, &sz);
                bytes += static_cast<s64>(sz);
            }
            dlog("  %016llX v%u type 0x%X: %zu of %zu contents on the drive", static_cast<unsigned long long>(job.key.id),
                 job.key.version, job.key.type, here, job.contents.size());
            if (here == 0)
                continue; // really installed on the micro SD: not touched
            if (here != job.contents.size()) {
                reason = "parts";
                break;
            }
            total += bytes;
            jobs.push_back(std::move(job));
        }
        if (!reason && std::none_of(jobs.begin(), jobs.end(), [appId](const Job& j) {
                return j.key.type == NcmContentMetaType_Application && j.key.id == appId;
            }))
            reason = "nogame";
        s64 freeSpace = 0;
        if (!reason && R_SUCCEEDED(nsGetFreeSpaceSize(storage, &freeSpace)) && freeSpace < total + 64LL * 1024 * 1024)
            reason = "space";
        if (reason) {
            finish(Failed, reason, 0, total);
            break;
        }
        for (std::size_t want : {std::size_t(512) << 10, std::size_t(256) << 10, std::size_t(128) << 10}) {
            buf = static_cast<u8*>(std::malloc(want));
            if (buf) {
                g_chunk = want;
                break;
            }
        }
        u8* const data = buf ? buf : g_fallbackBuf;
        if (!buf)
            g_chunk = sizeof(g_fallbackBuf);
        writeProgress(appId, 0, total, Copying, nullptr);

        u64 lastWrite = 0;
        bool cancelled = false, checked = true;
        for (const auto& job : jobs) {
            for (const auto& info : job.contents) {
                reason = stageContent(sdCs, dstCs, info, data, appId, staged, checked, done, total, lastWrite, cancelled);
                if (reason) break;
            }
            if (reason) break;
        }
        if (!reason) {
            waitWhileGameInFront(appId, done, total);
            cancelled = exists(kCancel);
        }
        if (cancelled || reason) {
            finish(cancelled ? Cancelled : Failed, cancelled ? "cancel" : reason, done, total);
            break;
        }
        if (Result r = nsGetApplicationManagerInterface(&am); R_FAILED(r)) {
            g_lastRc = r;
            finish(Failed, "ns", done, total);
            break;
        }
        amOk = true;
        std::vector<ContentStorageRecord> old, records;
        if (Result r = listRecordContentMeta(&am, appId, old); R_FAILED(r)) {
            g_lastRc = r;
            finish(Failed, "record", done, total);
            break;
        }

        // All of it is here: hand the game over. Deleting a content that only
        // the drive has makes the module forget it (nothing is deleted from
        // the drive), and a real leftover makes room for the new one.
        dlog("contents copied (%s); handing the game over", checked ? "all match" : "some not checked");
        while (!staged.empty()) {
            const Staged item = staged.back();
            ncmContentStorageDelete(&sdCs, &item.content);
            if (storage != NcmStorageId_SdCard)
                ncmContentStorageDelete(&dstCs, &item.content);
            if (Result r = ncmContentStorageRegister(&dstCs, &item.content, &item.placeholder); R_FAILED(r)) {
                g_lastRc = r;
                dlog("register rc=0x%X", r);
                reason = "register";
                break;
            }
            staged.pop_back();
        }
        for (std::size_t i = 0; i < jobs.size() && !reason; ++i)
            if (Result r = ncmContentMetaDatabaseSet(&dstDb, &jobs[i].key, jobs[i].meta.data(), jobs[i].meta.size());
                R_FAILED(r)) {
                g_lastRc = r;
                reason = "metaset";
            }
        if (!reason)
            if (Result r = ncmContentMetaDatabaseCommit(&dstDb); R_FAILED(r)) {
                g_lastRc = r;
                reason = "commit";
            }
        if (reason) {
            finish(Failed, reason, done, total);
            break;
        }
        for (const auto& r : old)
            if (r.storageId != NcmStorageId_GameCard &&
                std::none_of(jobs.begin(), jobs.end(), [&](const Job& j) { return sameKey(j.key, r.key); }))
                records.push_back(r);
        for (const auto& job : jobs) {
            ContentStorageRecord r{};
            r.key = job.key;
            r.storageId = static_cast<u8>(storage);
            records.push_back(r);
        }
        deleteRecord(&am, appId);
        if (Result r = pushRecord(&am, appId, records); R_FAILED(r)) {
            dlog("push record rc=0x%X", r);
            g_lastRc = r;
            if (!old.empty())
                pushRecord(&am, appId, old);
            finish(Failed, "record", done, total);
            break;
        }
        if (storage != NcmStorageId_SdCard) {
            // The module's entries for the drive's copy in the micro SD list.
            for (const auto& job : jobs)
                ncmContentMetaDatabaseRemove(&sdDb, &job.key);
            ncmContentMetaDatabaseCommit(&sdDb);
        }
        // The icon kept until now carries the module's USB mark.
        std::free(std::exchange(buf, nullptr));
        core::refreshControlData(appId);
        finish(Done, checked ? nullptr : "unchecked", total, total);
    } while (false);

    for (const auto& item : staged)
        ncmContentStorageDeletePlaceHolder(&dstCs, &item.placeholder);
    std::free(buf);
    if (amOk) serviceClose(&am);
    if (dstCsOk) ncmContentStorageClose(&dstCs);
    if (sdCsOk) ncmContentStorageClose(&sdCs);
    if (dstDbOk) ncmContentMetaDatabaseClose(&dstDb);
    if (sdDbOk) ncmContentMetaDatabaseClose(&sdDb);
    ncmExit();
}

// ── From the console to a USB drive ──────────────────────────────────────────
// The game, its update and its DLC go into one NSP in the drive's games
// folder; the module checks and serves that file like any other. Nothing leaves
// the console until the owner says so, after the copy has been read back.
// Tickets stay in the console's own store: such a game plays from the drive on
// this console only. Saved games are never touched.
usb_module::Client g_usb;

struct Piece {
    NcmContentInfo info;
    NcmStorageId storage;
    s64 size = 0;
    u8 hash[SHA256_HASH_SIZE] = {};
};
struct Installed {
    NcmContentMetaKey key;
    NcmStorageId storage;
    std::vector<Piece> pieces;
};

struct Storages {
    NcmContentMetaDatabase db[2]{};
    NcmContentStorage cs[2]{};
    bool dbOk[2] = {}, csOk[2] = {};
    static constexpr NcmStorageId kIds[2] = {NcmStorageId_SdCard, NcmStorageId_BuiltInUser};

    bool open() {
        for (int i = 0; i < 2; ++i) {
            dbOk[i] = R_SUCCEEDED(ncmOpenContentMetaDatabase(&db[i], kIds[i]));
            csOk[i] = R_SUCCEEDED(ncmOpenContentStorage(&cs[i], kIds[i]));
        }
        return (dbOk[0] && csOk[0]) || (dbOk[1] && csOk[1]);
    }
    ~Storages() {
        for (int i = 0; i < 2; ++i) {
            if (csOk[i]) ncmContentStorageClose(&cs[i]);
            if (dbOk[i]) ncmContentMetaDatabaseClose(&db[i]);
        }
    }
    static int index(NcmStorageId id) { return id == NcmStorageId_SdCard ? 0 : 1; }
};

// Everything the console itself has of a game, 0 ok, else the reason.
const char* listInstalled(Storages& st, u64 appId, std::vector<Installed>& out) {
    const auto served = usb_loader::loadContentsOf(appId);
    for (int i = 0; i < 2; ++i) {
        if (!st.dbOk[i] || !st.csOk[i])
            continue;
        std::vector<NcmContentMetaKey> keys(256);
        s32 listed = 0, written = 0;
        if (Result r = ncmContentMetaDatabaseList(&st.db[i], &listed, &written, keys.data(), static_cast<s32>(keys.size()),
                                                  NcmContentMetaType_Unknown, appId, 0, UINT64_MAX,
                                                  NcmContentInstallType_Full);
            R_FAILED(r)) {
            g_lastRc = r;
            return "list";
        }
        if (listed > written)
            return "toomany";
        for (s32 k = 0; k < written; ++k) {
            Installed item{keys[static_cast<std::size_t>(k)], Storages::kIds[i], {}};
            NcmContentInfo infos[32] = {};
            s32 ni = 0;
            bool onDrive = false;
            for (s32 start = 0;; start += ni) {
                if (Result r = ncmContentMetaDatabaseListContentInfo(&st.db[i], &ni, infos, 32, &item.key, start); R_FAILED(r)) {
                    g_lastRc = r;
                    return "list";
                }
                for (s32 c = 0; c < ni; ++c) {
                    if (infos[c].content_type == NcmContentType_DeltaFragment)
                        continue;
                    usb_loader::ContentId id;
                    std::memcpy(id.data(), infos[c].content_id.c, id.size());
                    onDrive = onDrive || served.count(id) != 0;
                    Piece piece{infos[c], Storages::kIds[i]};
                    bool has = false;
                    Result r = ncmContentStorageHas(&st.cs[i], &has, &infos[c].content_id);
                    if (R_SUCCEEDED(r) && has)
                        r = ncmContentStorageGetSizeFromContentId(&st.cs[i], &piece.size, &infos[c].content_id);
                    if (R_FAILED(r) || !has) {
                        g_lastRc = r;
                        dlog("  %016llX: a content is missing (rc=0x%X)", static_cast<unsigned long long>(item.key.id), r);
                        return "incomplete";
                    }
                    item.pieces.push_back(piece);
                }
                if (ni < 32)
                    break;
            }
            dlog("  %016llX v%u type 0x%X storage %d: %zu contents%s", static_cast<unsigned long long>(item.key.id),
                 item.key.version, item.key.type, item.storage, item.pieces.size(), onDrive ? ", on a drive" : "");
            if (!onDrive)
                out.push_back(std::move(item));
        }
    }
    if (std::none_of(out.begin(), out.end(), [appId](const Installed& i) {
            return i.key.type == NcmContentMetaType_Application && i.key.id == appId;
        }))
        return "nogame";
    return nullptr;
}

// What goes to the drive: each content once, of the newest of each title.
std::vector<Piece> piecesToCopy(const std::vector<Installed>& installed) {
    std::vector<Piece> pieces;
    for (const auto& item : installed) {
        const bool older = std::any_of(installed.begin(), installed.end(), [&](const Installed& o) {
            return o.key.id == item.key.id && o.key.type == item.key.type && o.key.version > item.key.version;
        });
        if (older)
            continue;
        for (const auto& p : item.pieces)
            if (std::none_of(pieces.begin(), pieces.end(), [&](const Piece& q) {
                    return std::memcmp(&q.info.content_id, &p.info.content_id, sizeof(NcmContentId)) == 0;
                }))
                pieces.push_back(p);
    }
    return pieces;
}

std::vector<NcmContentId> idsOf(const std::vector<Piece>& pieces) {
    std::vector<NcmContentId> ids;
    for (const auto& p : pieces)
        ids.push_back(p.info.content_id);
    return ids;
}

// The header of the NSP (PFS0), padded so the contents start on a sector.
std::vector<u8> nspHeader(const std::vector<Piece>& pieces) {
    std::string names;
    struct Entry { s64 offset, size; u32 name, pad; };
    static_assert(sizeof(Entry) == 0x18);
    std::vector<Entry> entries;
    s64 offset = 0;
    for (const auto& p : pieces) {
        char name[48] = {};
        for (int i = 0; i < 16; ++i)
            std::snprintf(name + i * 2, 3, "%02x", p.info.content_id.c[i]);
        std::strcat(name, p.info.content_type == NcmContentType_Meta ? ".cnmt.nca" : ".nca");
        entries.push_back({offset, p.size, static_cast<u32>(names.size()), 0});
        offset += p.size;
        names.append(name, std::strlen(name) + 1);
    }
    const std::size_t fixed = 0x10 + entries.size() * sizeof(Entry);
    names.resize(((fixed + names.size() + 0x1FF) & ~std::size_t{0x1FF}) - fixed, '\0');
    const u32 head[4] = {0x30534650, static_cast<u32>(entries.size()), static_cast<u32>(names.size()), 0}; // "PFS0"
    std::vector<u8> out(fixed + names.size());
    std::memcpy(out.data(), head, sizeof(head));
    std::memcpy(out.data() + 0x10, entries.data(), entries.size() * sizeof(Entry));
    std::memcpy(out.data() + fixed, names.data(), names.size());
    return out;
}

// "Name [0100...].nsp", with nothing a drive's file system refuses.
std::string nspName(u64 appId, int copy) {
    std::string name;
    control_cache::Meta meta{};
    if (control_cache::readMeta(appId, meta))
        for (const char* p = meta.name; *p; ++p) {
            const unsigned char c = static_cast<unsigned char>(*p);
            name += c < 0x20 || c == 0x7F || std::strchr("\\/:*?\"<>|", c) ? ' ' : static_cast<char>(c);
        }
    if (name.size() > 120) {
        std::size_t cut = 120;
        while (cut > 0 && (static_cast<unsigned char>(name[cut]) & 0xC0) == 0x80)
            --cut;
        name.resize(cut);
    }
    const auto first = name.find_first_not_of(" .");
    name = first == std::string::npos ? std::string() : name.substr(first);
    while (!name.empty() && name.back() == ' ')
        name.pop_back();
    char id[40];
    if (copy > 1)
        std::snprintf(id, sizeof(id), "[%016llX] (%d).nsp", static_cast<unsigned long long>(appId), copy);
    else
        std::snprintf(id, sizeof(id), "[%016llX].nsp", static_cast<unsigned long long>(appId));
    return name.empty() ? id : name + " " + id;
}

struct Pace {
    u64 appId;
    s64 done = 0, total = 0;
    u64 lastWrite = 0;
    void add(s64 n) {
        done += n;
        const u64 now = armTicksToNs(armGetSystemTick()) / 1000000ULL;
        if (now - lastWrite >= 700) {
            lastWrite = now;
            writeProgress(appId, done, total, Copying, g_activity);
        }
    }
};

const char* writeReason(Result r) {
    g_lastRc = r;
    return r == usb_module::kNoSpace ? "usbspace" : r == usb_module::kTooLarge ? "fat32" : "usbwrite";
}

// Writes the NSP and leaves the hash of each content, as it left the console.
const char* writeNsp(Storages& st, std::vector<Piece>& pieces, s32 drive, u8* buf, Pace& pace) {
    const auto header = nspHeader(pieces);
    s64 size = static_cast<s64>(header.size()), at = 0;
    for (const auto& p : pieces)
        size += p.size;
    if (Result r = g_usb.begin(drive, size); R_FAILED(r))
        return writeReason(r);
    if (Result r = g_usb.write(0, header.data(), header.size()); R_FAILED(r))
        return writeReason(r);
    at = static_cast<s64>(header.size());
    for (auto& p : pieces) {
        Sha256Context sha;
        sha256ContextCreate(&sha);
        for (s64 off = 0; off < p.size;) {
            waitWhileGameInFront(pace.appId, pace.done, pace.total);
            if (exists(kCancel))
                return "cancel";
            const std::size_t n = static_cast<std::size_t>(std::min<s64>(static_cast<s64>(g_chunk), p.size - off));
            if (Result r = ncmContentStorageReadContentIdFile(&st.cs[Storages::index(p.storage)], buf, n, &p.info.content_id, off);
                R_FAILED(r)) {
                g_lastRc = r;
                return "read";
            }
            sha256ContextUpdate(&sha, buf, n);
            if (Result r = g_usb.write(at, buf, n); R_FAILED(r))
                return writeReason(r);
            off += static_cast<s64>(n);
            at += static_cast<s64>(n);
            pace.add(static_cast<s64>(n));
        }
        sha256ContextGetHash(&sha, p.hash);
    }
    for (int copy = 1;; ++copy) {
        const std::string name = nspName(pace.appId, copy);
        const Result r = g_usb.finish(name.data(), name.size());
        if (R_SUCCEEDED(r)) {
            dlog("written: %s", name.c_str());
            return nullptr;
        }
        // Another file has that name (an incomplete dump, say): it stays.
        if (r == usb_module::kExists && copy < 9)
            continue;
        g_lastRc = r;
        return "usbwrite";
    }
}

// Reads the drive's copy back. `written`: just copied, its hashes are known.
const char* verifyDrive(Storages& st, const std::vector<Piece>& pieces, bool written, u8* buf, Pace& pace) {
    auto hashOf = [&](const Piece& p, bool fromDrive, u8* out) -> const char* {
        Sha256Context sha;
        sha256ContextCreate(&sha);
        for (s64 off = 0; off < p.size;) {
            waitWhileGameInFront(pace.appId, pace.done, pace.total);
            if (exists(kCancel))
                return "cancel";
            const std::size_t n = static_cast<std::size_t>(std::min<s64>(static_cast<s64>(g_chunk), p.size - off));
            const Result r = fromDrive
                ? g_usb.read(p.info.content_id, off, buf, n)
                : ncmContentStorageReadContentIdFile(&st.cs[Storages::index(p.storage)], buf, n, &p.info.content_id, off);
            if (R_FAILED(r)) {
                g_lastRc = r;
                dlog("check: read rc=0x%X at %lld (%s)", r, static_cast<long long>(off), fromDrive ? "drive" : "console");
                return fromDrive ? "drive" : "read";
            }
            sha256ContextUpdate(&sha, buf, n);
            off += static_cast<s64>(n);
            if (fromDrive)
                pace.add(static_cast<s64>(n));
        }
        sha256ContextGetHash(&sha, out);
        return nullptr;
    };
    for (const auto& p : pieces) {
        u8 drive[SHA256_HASH_SIZE], console[SHA256_HASH_SIZE];
        if (const char* reason = hashOf(p, true, drive))
            return reason;
        if (written) {
            if (std::memcmp(drive, p.hash, sizeof(drive)) != 0)
                return "differs";
            continue;
        }
        // A copy that was already there: right when it matches its own name,
        // or, for a repacked one, what the console has.
        if (std::memcmp(drive, p.info.content_id.c, sizeof(p.info.content_id.c)) == 0)
            continue;
        if (const char* reason = hashOf(p, false, console))
            return reason;
        if (std::memcmp(drive, console, sizeof(drive)) != 0)
            return "differs";
    }
    return nullptr;
}

u8* takeBuffer() {
    for (std::size_t want : {std::size_t(512) << 10, std::size_t(256) << 10, std::size_t(128) << 10})
        if (u8* buf = static_cast<u8*>(std::malloc(want))) {
            g_chunk = want;
            return buf;
        }
    g_chunk = sizeof(g_fallbackBuf);
    return nullptr;
}

// Opens what both steps need and runs one of them, always leaving the module
// and ncm as they should be. The reason it failed, or null.
template <class Step>
void withDrive(u64 appId, const char* what, Step step) {
    dlog("start %016llX %s", static_cast<unsigned long long>(appId), what);
    g_lastRc = 0;
    Pace pace{appId};
    writeProgress(appId, 0, 0, Copying, g_activity);
    const char* reason = nullptr;
    const char* good = nullptr;
    bool checking = false, readAgain = false;
    if (Result r = ncmInitialize(); R_FAILED(r)) {
        g_lastRc = r;
        reason = "ncm";
    } else {
        {
            Storages st;
            std::vector<Installed> installed;
            if (!g_usb.open())
                reason = "nomodule";
            else if (!st.open())
                reason = "storage";
            else
                reason = listInstalled(st, appId, installed);
            if (!reason)
                reason = step(st, installed, pace, checking, readAgain, good);
        }
        if (checking) {
            waitWhileGameInFront(appId, pace.done, pace.total);
            g_usb.finishCheck(appId, readAgain);
        }
        ncmExit();
    }
    const bool cancelled = reason && std::strcmp(reason, "cancel") == 0;
    g_activity = nullptr;
    std::remove(kCancel);
    dlog("%016llX end: %s rc=0x%X", static_cast<unsigned long long>(appId), reason ? reason : good ? good : "done", g_lastRc);
    writeProgress(appId, pace.done, pace.total, cancelled ? Cancelled : reason ? Failed : Done, reason ? reason : good);
}

void copyToUsb(u64 appId) {
    g_activity = "tousb";
    withDrive(appId, "to the USB drive", [&](Storages& st, std::vector<Installed>& installed, Pace& pace, bool& checking,
                                             bool& readAgain, const char*& good) -> const char* {
        auto pieces = piecesToCopy(installed);
        if (pieces.size() > 250)
            return "toomany";
        usb_module::Drive drives[4] = {};
        const s32 count = g_usb.listDrives(drives, 4);
        const usb_module::Drive* target = nullptr;
        for (s32 i = 0; i < count; ++i)
            if ((drives[i].state == 1 || drives[i].state == 2) && (!target || drives[i].free > target->free))
                target = &drives[i];
        if (!target)
            return "nodrive";
        s64 bytes = 0;
        for (const auto& p : pieces)
            bytes += p.size;
        const auto ids = idsOf(pieces);
        // Perhaps the drive already has it (copied from there before).
        s32 found = -1;
        checking = true;
        if (Result r = g_usb.check(ids.data(), ids.size(), found); R_FAILED(r)) {
            g_lastRc = r;
            return "drive";
        }
        u8* own = takeBuffer();
        u8* buf = own ? own : g_fallbackBuf;
        const bool written = found < 0;
        pace.total = written ? bytes * 2 : bytes; // written, then read back
        dlog("%zu contents, %lld bytes, %s", pieces.size(), static_cast<long long>(bytes),
             written ? "to copy" : "already on the drive");
        const char* reason = nullptr;
        if (written) {
            reason = writeNsp(st, pieces, target->drive, buf, pace);
            if (reason) {
                g_usb.cancel();
            } else {
                waitWhileGameInFront(appId, pace.done, pace.total);
                if (Result r = g_usb.check(ids.data(), ids.size(), found); R_FAILED(r) || found < 0) {
                    g_lastRc = r;
                    reason = "differs"; // the module does not take the file
                }
            }
        }
        if (!reason) {
            g_activity = "check";
            reason = verifyDrive(st, pieces, written, buf, pace);
        }
        // A copy of ours that is not right, or not wanted any more.
        if (reason && written && R_SUCCEEDED(g_usb.discard()))
            readAgain = true;
        std::free(own);
        good = "ondrive";
        return reason;
    });
}

// The owner said yes: the console's copy goes and the drive's one is played.
void removeFromConsole(u64 appId) {
    g_activity = "moving";
    withDrive(appId, "off the console", [&](Storages& st, std::vector<Installed>& installed, Pace&, bool& checking, bool&,
                                            const char*& good) -> const char* {
        waitWhileGameInFront(appId, 0, 0);
        if (g_openGame.load() == appId)
            return "open";
        const auto ids = idsOf(piecesToCopy(installed));
        s32 found = -1;
        checking = true;
        if (Result r = g_usb.check(ids.data(), ids.size(), found); R_FAILED(r) || found < 0) {
            g_lastRc = r;
            return "gone"; // unplugged meanwhile: nothing is deleted
        }
        Service am{};
        if (Result r = nsGetApplicationManagerInterface(&am); R_FAILED(r)) {
            g_lastRc = r;
            return "ns";
        }
        const Result rec = deleteRecord(&am, appId);
        dlog("delete record rc=0x%X", rec);
        if (R_FAILED(rec)) {
            serviceClose(&am);
            g_lastRc = rec;
            return "record";
        }
        bool changed[2] = {};
        for (const auto& item : installed) {
            const int i = Storages::index(item.storage);
            const Result r = ncmContentMetaDatabaseRemove(&st.db[i], &item.key);
            changed[i] = true;
            if (R_FAILED(r))
                dlog("meta remove rc=0x%X", r);
        }
        for (int i = 0; i < 2; ++i)
            if (changed[i])
                ncmContentMetaDatabaseCommit(&st.db[i]);
        for (const auto& item : installed)
            for (const auto& p : item.pieces)
                if (Result r = ncmContentStorageDelete(&st.cs[Storages::index(item.storage)], &p.info.content_id); R_FAILED(r))
                    dlog("content delete rc=0x%X", r);
        // The module puts it back on HOME, from the drive.
        checking = false;
        g_usb.finishCheck(appId, true);
        std::vector<ContentStorageRecord> now;
        const Result r = listRecordContentMeta(&am, appId, now);
        serviceClose(&am);
        dlog("now played from the drive: rc=0x%X, %zu records", r, now.size());
        if (R_SUCCEEDED(r) && !now.empty())
            core::refreshControlData(appId);
        good = R_SUCCEEDED(r) && !now.empty() ? "moved" : "replug";
        return nullptr;
    });
}

void ejectDrives() {
    const char* said = "none";
    Result last = 0;
    if (g_usb.open()) {
        usb_module::Drive drives[4] = {};
        const s32 count = g_usb.listDrives(drives, 4);
        for (s32 i = 0; i < count; ++i) {
            const Result r = g_usb.eject(drives[i].drive);
            dlog("eject '%.47s' rc=0x%X", drives[i].name, r);
            if (R_FAILED(r))
                last = r;
        }
        if (count > 0)
            said = R_SUCCEEDED(last) ? "ok" : last == usb_module::kInUse ? "busy" : "failed";
    }
    const std::string tmp = std::string(kEject) + ".tmp";
    if (FILE* f = std::fopen(tmp.c_str(), "w")) {
        std::fprintf(f, "%s\n", said);
        std::fclose(f);
        std::remove(kEject);
        std::rename(tmp.c_str(), kEject);
    }
}

// drive.txt: "<drives> <free bytes> <capacity> <exFAT>" of the one a copy would
// go to, so the menu only offers what can be done. Written when it changes.
void noteDrive(bool force) {
    static std::string s_last = "?";
    static u64 s_next = 0;
    const u64 now = armTicksToNs(armGetSystemTick()) / 1000000ULL;
    if (!force && now < s_next)
        return;
    s_next = now + 3000;
    int count = 0;
    u64 free = 0, capacity = 0;
    int exfat = 0;
    if (g_usb.open()) {
        usb_module::Drive drives[4] = {};
        const s32 listed = g_usb.listDrives(drives, 4);
        for (s32 i = 0; i < listed; ++i) {
            if (drives[i].state != 1 && drives[i].state != 2)
                continue;
            if (drives[i].counting && !force)
                return; // in a moment, with its free space
            ++count;
            if (count == 1 || drives[i].free > free) {
                free = drives[i].free;
                capacity = drives[i].capacity;
                exfat = drives[i].exfat;
            }
        }
    }
    char line[96];
    std::snprintf(line, sizeof(line), "%d %llu %llu %d\n", count, static_cast<unsigned long long>(free),
                  static_cast<unsigned long long>(capacity), exfat);
    if (s_last == line)
        return;
    mkdir(kDir, 0777);
    if (FILE* f = std::fopen(kDrive, "w")) {
        std::fputs(line, f);
        std::fclose(f);
        s_last = line;
    }
}

// Once: the games copied from a drive before this version kept the icon with
// the USB mark. The log says which ones they are.
void fixOldUsbIcons() {
    if (exists(kIconsFixed))
        return;
    std::set<u64> copied;
    if (FILE* f = std::fopen("sdmc:/config/OmniLaunch/cart_install/log.txt", "r")) {
        char line[256];
        while (std::fgets(line, sizeof(line), f)) {
            unsigned long long id = 0;
            if (std::strstr(line, " from USB to storage ") && std::sscanf(line, "start %llx", &id) == 1 && id != 0)
                copied.insert(id);
        }
        std::fclose(f);
    }
    const auto onDrive = usb_loader::loadTitleIds();
    for (u64 id : copied)
        if (!onDrive.count(id)) {
            dlog("icon of %016llX read again", static_cast<unsigned long long>(id));
            core::refreshControlData(id);
        }
    if (FILE* f = std::fopen(kIconsFixed, "w"))
        std::fclose(f);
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
    std::remove(kDrive);
    std::remove(kEject);
    int iconsIn = 10; // seconds: ns is busy at first
    while (true) {
        svcSleepThread(1'000'000'000ULL);
        if (!g_gameInFront.load()) {
            if (iconsIn > 0 && --iconsIn == 0)
                fixOldUsbIcons();
            noteDrive(false);
        }
        FILE* f = std::fopen(kRequest, "r");
        if (!f)
            continue;
        unsigned long long id = 0;
        int storage = 0;
        int fromUsb = 0;
        const int n = std::fscanf(f, "%llx %d %d", &id, &storage, &fromUsb);
        std::fclose(f);
        std::remove(kRequest);
        std::remove(kCancel);
        if (n >= 3 && fromUsb == 4) {
            ejectDrives();
            noteDrive(true);
        } else if (n >= 3 && id != 0 && (fromUsb == 2 || fromUsb == 3)) {
            if (fromUsb == 2)
                copyToUsb(id);
            else
                removeFromConsole(id);
            noteDrive(true);
        } else if (n >= 2 && id != 0 && (storage == NcmStorageId_SdCard || storage == NcmStorageId_BuiltInUser)) {
            dlog("request %016llX storage %d", id, storage);
            if (n >= 3 && fromUsb == 1)
                installFromUsb(id, static_cast<NcmStorageId>(storage));
            else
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

void setGameInFront(bool inFront, unsigned long long openGame) {
    g_gameInFront.store(inFront);
    g_openGame.store(openGame);
}

} // namespace switchu::daemon::cart_install
