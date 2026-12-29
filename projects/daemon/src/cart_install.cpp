#include "cart_install.hpp"
#include "daemon_state.hpp"
#include "usb_module.hpp"

#include <switchu/file_log.hpp>
#include <switchu/system_settings_ini.hpp>
#include <switchu/usb_loader.hpp>
#include <switch.h>

#include <algorithm>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <dirent.h>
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
constexpr const char* kFormat = "sdmc:/config/OmniLaunch/cart_install/format.txt";
constexpr const char* kFiles = "sdmc:/config/OmniLaunch/cart_install/files.txt";
constexpr const char* kFilesDone = "sdmc:/config/OmniLaunch/cart_install/files_done.txt";
constexpr const char* kIconsFixed = "sdmc:/config/OmniLaunch/cart_install/usb_icons_fixed";
// "The module's mark was turned off once", and the module's settings.
constexpr const char* kMarkOff = "sdmc:/config/OmniLaunch/cart_install/usb_mark_off";
constexpr const char* kLoaderConfig = "sdmc:/usbloadernx/config.ini";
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
// The console is about to turn off or restart (letGoForPower).
std::atomic<bool> g_powerAsked{false}, g_powerReady{false};
// What the worker is writing to the drive now (letGoForSleep): 0 nothing,
// 1 a copy that can stop, 2 a format. g_sleepStop: the copy stopped for sleep.
std::atomic<int> g_driveJob{0};
std::atomic<bool> g_sleepStop{false};
bool g_started = false;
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
        if (state == Cancelled && g_sleepStop.load())
            reason = "sleep"; // stopped by the console going to sleep, not by the owner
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

// The module answers for every content it has once served, also with its drive
// away, and for a game it knows it never lets the game card's own copy open.
// Deleting one that is only on the drive makes it forget it; a content with a
// file of its own is not one of those.
void forgetServed(u64 appId, const std::vector<NcmContentId>& ids) {
    const auto served = usb_loader::loadContentsOf(appId);
    if (served.empty())
        return;
    NcmContentStorage sd{};
    if (R_FAILED(ncmOpenContentStorage(&sd, NcmStorageId_SdCard)))
        return;
    int forgotten = 0;
    for (const auto& id : ids) {
        usb_loader::ContentId key;
        std::memcpy(key.data(), id.c, key.size());
        if (served.count(key) && R_SUCCEEDED(ncmContentStorageDelete(&sd, &id)))
            ++forgotten;
    }
    ncmContentStorageClose(&sd);
    dlog("the module forgot %d contents of %016llX", forgotten, static_cast<unsigned long long>(appId));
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
        {
            // Also on a drive: its contents would pass for already installed.
            std::vector<NcmContentId> ids;
            for (const auto& job : jobs)
                for (const auto& info : job.contents)
                    ids.push_back(info.content_id);
            forgetServed(appId, ids);
        }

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
    static constexpr int kCard = 2; // only opened when a game card is copied
    NcmContentMetaDatabase db[3]{};
    NcmContentStorage cs[3]{};
    bool dbOk[3] = {}, csOk[3] = {};
    static constexpr NcmStorageId kIds[3] = {NcmStorageId_SdCard, NcmStorageId_BuiltInUser, NcmStorageId_GameCard};

    bool open(bool withCard) {
        for (int i = 0; i < (withCard ? 3 : 2); ++i) {
            dbOk[i] = R_SUCCEEDED(ncmOpenContentMetaDatabase(&db[i], kIds[i]));
            csOk[i] = R_SUCCEEDED(ncmOpenContentStorage(&cs[i], kIds[i]));
        }
        return withCard || (dbOk[0] && csOk[0]) || (dbOk[1] && csOk[1]);
    }
    bool hasCard() const { return dbOk[kCard] && csOk[kCard]; }
    ~Storages() {
        for (int i = 0; i < 3; ++i) {
            if (csOk[i]) ncmContentStorageClose(&cs[i]);
            if (dbOk[i]) ncmContentMetaDatabaseClose(&db[i]);
        }
    }
    static int index(NcmStorageId id) {
        return id == NcmStorageId_SdCard ? 0 : id == NcmStorageId_GameCard ? kCard : 1;
    }
};

// Part of a content, as it goes to the drive: one of a game card with its
// header changed to "download" (see gameCardHeader).
Result readPiece(Storages& st, const Piece& p, s64 off, u8* buf, std::size_t n) {
    const int i = Storages::index(p.storage);
    Result r = ncmContentStorageReadContentIdFile(&st.cs[i], buf, n, &p.info.content_id, off);
    if (i != Storages::kCard)
        return r;
    // After the console sleeps the card comes back with a new handle: opened
    // again, for up to half a minute, as copyContent does.
    for (int retry = 0; R_FAILED(r) && retry < 30 && !exists(kCancel); ++retry) {
        if (retry == 0)
            dlog("read rc=0x%X at %lld: waiting for the game card", r, static_cast<long long>(off));
        svcSleepThread(1'000'000'000ULL);
        if (st.csOk[i])
            ncmContentStorageClose(&st.cs[i]);
        const Result opened = ncmOpenContentStorage(&st.cs[i], NcmStorageId_GameCard);
        st.csOk[i] = R_SUCCEEDED(opened);
        if (st.csOk[i])
            r = ncmContentStorageReadContentIdFile(&st.cs[i], buf, n, &p.info.content_id, off);
    }
    if (R_SUCCEEDED(r) && off == 0 && n >= 0xC00)
        gameCardHeader(buf, true);
    return r;
}

// Everything the console itself has of a game (and then the game card, when
// it is open), 0 ok, else the reason.
const char* listInstalled(Storages& st, u64 appId, std::vector<Installed>& out) {
    const auto served = usb_loader::loadContentsOf(appId);
    for (int i = 0; i < 3; ++i) {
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
                    onDrive = onDrive || (i != Storages::kCard && served.count(id) != 0);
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

// Reads the console while the piece before goes out to the drive: two buffers
// and a thread of its own for writing. With little memory, one after the other.
constexpr std::size_t kPiece = std::size_t(256) << 10; // the most a drive takes in one command
alignas(0x1000) u8 g_writerStack[0x4000];

u64 nowNs() { return armTicksToNs(armGetSystemTick()); }

class DriveWriter {
public:
    DriveWriter() {
        mutexInit(&m_lock);
        condvarInit(&m_changed);
        for (auto& slot : m_slots)
            slot.data = static_cast<u8*>(std::malloc(kPiece));
        if (m_slots[0].data && m_slots[1].data &&
            R_SUCCEEDED(threadCreate(&m_thread, run, this, g_writerStack, sizeof(g_writerStack), 0x3E, -2))) {
            if (R_SUCCEEDED(threadStart(&m_thread)))
                m_threaded = true;
            else
                threadClose(&m_thread);
        }
        g_chunk = m_slots[0].data ? kPiece : sizeof(g_fallbackBuf);
    }
    ~DriveWriter() {
        if (m_threaded) {
            mutexLock(&m_lock);
            m_stop = true;
            condvarWakeAll(&m_changed);
            mutexUnlock(&m_lock);
            threadWaitForExit(&m_thread);
            threadClose(&m_thread);
        }
        for (auto& slot : m_slots)
            std::free(slot.data);
    }
    DriveWriter(const DriveWriter&) = delete;
    DriveWriter& operator=(const DriveWriter&) = delete;

    /// Where the next piece is read to, g_chunk bytes; waits for one to be free.
    u8* next() {
        if (!m_threaded)
            return any();
        mutexLock(&m_lock);
        while (m_slots[m_in].full)
            condvarWait(&m_changed, &m_lock);
        u8* data = m_slots[m_in].data;
        mutexUnlock(&m_lock);
        return data;
    }
    /// Sends what next() gave. An error may be of an earlier piece.
    Result push(s64 offset, std::size_t size) {
        if (!m_threaded)
            return m_rc = timedWrite(offset, any(), size);
        mutexLock(&m_lock);
        auto& slot = m_slots[m_in];
        slot.offset = offset;
        slot.size = size;
        slot.full = true;
        m_in ^= 1;
        condvarWakeAll(&m_changed);
        const Result rc = m_rc;
        mutexUnlock(&m_lock);
        return rc;
    }
    /// All of it written (or not): the module can be asked other things.
    Result drain() {
        if (!m_threaded)
            return std::exchange(m_rc, 0);
        mutexLock(&m_lock);
        while (m_slots[0].full || m_slots[1].full)
            condvarWait(&m_changed, &m_lock);
        const Result rc = std::exchange(m_rc, 0);
        mutexUnlock(&m_lock);
        return rc;
    }
    /// A buffer of g_chunk bytes, for anything else, after drain().
    u8* any() { return m_slots[0].data ? m_slots[0].data : g_fallbackBuf; }
    u64 writingNs() const { return m_ns; }
    bool threaded() const { return m_threaded; }

private:
    struct Slot {
        u8* data = nullptr;
        s64 offset = 0;
        std::size_t size = 0;
        bool full = false;
    };
    Result timedWrite(s64 offset, const u8* data, std::size_t size) {
        const u64 start = nowNs();
        const Result rc = g_usb.write(offset, data, size);
        m_ns += nowNs() - start;
        return rc;
    }
    static void run(void* arg) {
        auto& self = *static_cast<DriveWriter*>(arg);
        int out = 0;
        mutexLock(&self.m_lock);
        while (true) {
            auto& slot = self.m_slots[out];
            if (!slot.full) {
                if (self.m_stop)
                    break;
                condvarWait(&self.m_changed, &self.m_lock);
                continue;
            }
            // After an error the rest is let go of, not written.
            Result rc = self.m_rc;
            if (R_SUCCEEDED(rc)) {
                mutexUnlock(&self.m_lock);
                rc = self.timedWrite(slot.offset, slot.data, slot.size);
                mutexLock(&self.m_lock);
            }
            self.m_rc = rc;
            slot.full = false;
            out ^= 1;
            condvarWakeAll(&self.m_changed);
        }
        mutexUnlock(&self.m_lock);
    }

    Mutex m_lock;
    CondVar m_changed;
    Thread m_thread{};
    Slot m_slots[2];
    int m_in = 0;
    Result m_rc = 0;
    u64 m_ns = 0;
    bool m_threaded = false, m_stop = false;
};

double megabytesPerSecond(s64 bytes, u64 ns) {
    return ns > 0 ? static_cast<double>(bytes) / 1048576.0 / (static_cast<double>(ns) / 1e9) : 0.0;
}

// A date as FAT keeps it, in the console's time zone; 0 when it is not known.
// Within a timebudget::FullScope: the daemon does not keep the clocks open.
u32 fatTime(u64 posix) {
    TimeCalendarTime c{};
    TimeCalendarAdditionalInfo info{};
    if (posix == 0 || R_FAILED(timeToCalendarTimeWithMyRule(posix, &c, &info)) || c.year < 1980 || c.year > 2107)
        return 0;
    return static_cast<u32>(c.year - 1980) << 25 | static_cast<u32>(c.month) << 21 | static_cast<u32>(c.day) << 16 |
           static_cast<u32>(c.hour) << 11 | static_cast<u32>(c.minute) << 5 | static_cast<u32>(c.second) / 2;
}
u32 fatTimeNow() {
    timebudget::FullScope clocks;
    return fatTime(static_cast<u64>(std::max<std::time_t>(std::time(nullptr), 0)));
}

const char* writeReason(Result r) {
    g_lastRc = r;
    return r == usb_module::kNoSpace ? "usbspace" : r == usb_module::kTooLarge ? "fat32" : "usbwrite";
}

// Writes the NSP and leaves the hash of each content, as it left the console.
const char* writeNsp(Storages& st, std::vector<Piece>& pieces, s32 drive, DriveWriter& out, Pace& pace) {
    const auto header = nspHeader(pieces);
    s64 size = static_cast<s64>(header.size()), at = 0;
    for (const auto& p : pieces)
        size += p.size;
    if (Result r = g_usb.begin(drive, size, fatTimeNow()); R_FAILED(r))
        return writeReason(r);
    if (Result r = g_usb.write(0, header.data(), header.size()); R_FAILED(r))
        return writeReason(r);
    at = static_cast<s64>(header.size());
    u64 started = nowNs(), reading = 0;
    for (auto& p : pieces) {
        Sha256Context sha;
        sha256ContextCreate(&sha);
        for (s64 off = 0; off < p.size;) {
            const u64 before = nowNs();
            waitWhileGameInFront(pace.appId, pace.done, pace.total);
            started += nowNs() - before; // the wait is not the drive's
            if (exists(kCancel))
                return "cancel";
            u8* buf = out.next();
            const std::size_t n = static_cast<std::size_t>(std::min<s64>(static_cast<s64>(g_chunk), p.size - off));
            const u64 start = nowNs();
            if (Result r = readPiece(st, p, off, buf, n); R_FAILED(r)) {
                g_lastRc = r;
                return exists(kCancel) ? "cancel" : p.storage == NcmStorageId_GameCard ? "card" : "read";
            }
            sha256ContextUpdate(&sha, buf, n);
            reading += nowNs() - start;
            if (Result r = out.push(at, n); R_FAILED(r))
                return writeReason(r);
            off += static_cast<s64>(n);
            at += static_cast<s64>(n);
            pace.add(static_cast<s64>(n));
        }
        sha256ContextGetHash(&sha, p.hash);
    }
    if (Result r = out.drain(); R_FAILED(r))
        return writeReason(r);
    dlog("speed: %.1f MB/s to the drive (console %.1f, drive %.1f, %s)", megabytesPerSecond(size, nowNs() - started),
         megabytesPerSecond(size, reading), megabytesPerSecond(size, out.writingNs()),
         out.threaded() ? "both at once" : "one after the other");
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
                : readPiece(st, p, off, buf, n);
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

// The drive a copy goes to: the one with the most room.
const usb_module::Drive* roomiest(const usb_module::Drive* drives, s32 count) {
    const usb_module::Drive* target = nullptr;
    for (s32 i = 0; i < count; ++i)
        if ((drives[i].state == 1 || drives[i].state == 2) && (!target || drives[i].free > target->free))
            target = &drives[i];
    return target;
}

// Opens what both steps need and runs one of them, always leaving the module
// and ncm as they should be. The reason it failed, or null.
template <class Step>
void withDrive(u64 appId, const char* what, bool withCard, Step step) {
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
            else if (!st.open(withCard))
                reason = "storage";
            else if (withCard && !st.hasCard())
                reason = "card";
            else if (withCard && !loadHeaderKey())
                reason = "keys";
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

// The game of the card is on the drive, checked: its tickets go to the console
// and its record stops pointing at the card, so it opens without it.
const char* playCardFromDrive(u64 appId, bool written, bool& checking, const char*& good) {
    dlog("tickets imported: %d", importCardTickets()); // before the module looks for them
    Service am{};
    if (Result r = nsGetApplicationManagerInterface(&am); R_FAILED(r)) {
        g_lastRc = r;
        return "ns";
    }
    std::vector<ContentStorageRecord> old, now;
    // One that was already on the drive has its record: left as it is.
    const bool replace = written && R_SUCCEEDED(listRecordContentMeta(&am, appId, old));
    if (replace)
        dlog("delete record rc=0x%X (had %zu)", deleteRecord(&am, appId), old.size());
    checking = false;
    g_usb.finishCheck(appId, true); // the module puts it on HOME, from the drive
    const Result r = listRecordContentMeta(&am, appId, now);
    const bool ready = R_SUCCEEDED(r) && !now.empty();
    dlog("now played from the drive: rc=0x%X, %zu records", r, now.size());
    if (!ready && replace && !old.empty())
        dlog("the card's record back: rc=0x%X", pushRecord(&am, appId, old));
    serviceClose(&am);
    if (ready)
        core::refreshControlData(appId);
    good = ready ? "installed" : "replug";
    return nullptr;
}

// From the console or, `fromCard`, straight from the game card: the same file
// on the drive, checked the same way. What the console already has of that
// game (a newer update, DLC) goes along.
void copyToUsb(u64 appId, bool fromCard) {
    g_activity = fromCard ? "cardusb" : "tousb";
    withDrive(appId, fromCard ? "from the game card to the USB drive" : "to the USB drive", fromCard, [&](Storages& st, std::vector<Installed>& installed, Pace& pace, bool& checking,
                                             bool& readAgain, const char*& good) -> const char* {
        auto pieces = piecesToCopy(installed);
        if (pieces.size() > 250)
            return "toomany";
        usb_module::Drive drives[4] = {};
        const s32 count = g_usb.listDrives(drives, 4);
        const usb_module::Drive* target = roomiest(drives, count);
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
        DriveWriter out;
        const bool written = found < 0;
        pace.total = written ? bytes * 2 : bytes; // written, then read back
        dlog("%zu contents, %lld bytes, %s", pieces.size(), static_cast<long long>(bytes),
             written ? "to copy" : "already on the drive");
        const char* reason = nullptr;
        if (written) {
            reason = writeNsp(st, pieces, target->drive, out, pace);
            if (reason) {
                out.drain();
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
            g_activity = fromCard ? "cardcheck" : "check";
            const u64 started = nowNs();
            reason = verifyDrive(st, pieces, written, out.any(), pace);
            dlog("speed: %.1f MB/s reading it back", megabytesPerSecond(bytes, nowNs() - started));
        }
        // With the game on the console too, that copy is the one played: the
        // owner is asked about it, as after any other copy.
        const bool onConsole = std::any_of(installed.begin(), installed.end(), [appId](const Installed& i) {
            return i.key.type == NcmContentMetaType_Application && i.key.id == appId && i.storage != NcmStorageId_GameCard;
        });
        if (!reason && fromCard && !onConsole) {
            waitWhileGameInFront(appId, pace.done, pace.total);
            reason = exists(kCancel) ? "cancel" : g_openGame.load() == appId ? "open" : nullptr;
            if (!reason && !(reason = playCardFromDrive(appId, written, checking, good)))
                return nullptr;
        }
        // A copy of ours that is not right, or not wanted any more.
        if (reason && written && R_SUCCEEDED(g_usb.discard()))
            readAgain = true;
        if (reason && written && fromCard && !onConsole) {
            checking = false;
            g_usb.finishCheck(appId, true);
            forgetServed(appId, ids); // or the card itself would not open any more
        }
        good = "ondrive";
        return reason;
    });
}

// The owner said yes: the console's copy goes and the drive's one is played.
void removeFromConsole(u64 appId) {
    g_activity = "moving";
    withDrive(appId, "off the console", false, [&](Storages& st, std::vector<Installed>& installed, Pace&, bool& checking, bool&,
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

// ── Between the micro SD card and the system memory ─────────────────────────
// Everything the console has of the game goes to `to`. The copy is read back
// before anything changes, and the old one is only deleted once the console
// plays the new one: stopped at any point, the game stays where it was.
void moveInside(u64 appId, NcmStorageId to) {
    g_activity = "swap";
    g_lastRc = 0;
    dlog("move %016llX to storage %d", static_cast<unsigned long long>(appId), to);
    s64 done = 0, total = 0;
    writeProgress(appId, 0, 0, Copying, g_activity);
    auto finish = [&](int state, const char* reason) {
        writeProgress(appId, state == Done ? total : done, total, state, reason);
        std::remove(kCancel);
        g_activity = nullptr;
        dlog("%016llX end state=%d reason=%s", static_cast<unsigned long long>(appId), state, reason ? reason : "-");
    };
    if (g_openGame.load() == appId) {
        finish(Failed, "open");
        return;
    }
    if (Result r = ncmInitialize(); R_FAILED(r)) {
        g_lastRc = r;
        finish(Failed, "ncm");
        return;
    }
    struct Moving {
        Installed item;
        std::vector<u8> meta;
        bool there = false; // the other storage has this very one: only deleted here
    };
    const char* reason = nullptr;
    u8* buf = nullptr;
    {
        Storages st;
        st.open(false);
        const int d = Storages::index(to), s = 1 - d;
        std::vector<Moving> moving;
        std::vector<Piece> pieces;
        std::vector<Staged> staged;
        std::vector<NcmContentId> registered;
        std::vector<NcmContentMetaKey> metasSet;
        const auto has = [](const std::vector<Piece>& list, const NcmContentId& id) {
            return std::any_of(list.begin(), list.end(), [&](const Piece& p) {
                return std::memcmp(&p.info.content_id, &id, sizeof(id)) == 0;
            });
        };
        const auto note = [&] {
            static u64 last = 0;
            const u64 now = armTicksToNs(armGetSystemTick()) / 1000000ULL;
            if (now - last >= 700) {
                last = now;
                writeProgress(appId, done, total, Copying, g_activity);
            }
        };
        const auto stop = [&]() -> const char* {
            waitWhileGameInFront(appId, done, total);
            return exists(kCancel) ? "cancel" : nullptr;
        };
        const auto fail = [&](Result r, const char* why) {
            g_lastRc = r;
            dlog("%s rc=0x%X", why, r);
            return why;
        };
        // All of it, or why not. Nothing the console plays changes until the end.
        const auto run = [&]() -> const char* {
            if (!st.dbOk[0] || !st.csOk[0] || !st.dbOk[1] || !st.csOk[1])
                return "storage";
            std::vector<Installed> installed;
            if (const char* why = listInstalled(st, appId, installed))
                return why;
            for (const auto& item : installed) {
                if (item.storage == to)
                    continue;
                Moving m;
                m.item = item;
                m.there = std::any_of(installed.begin(), installed.end(), [&](const Installed& o) {
                    return o.storage == to && sameKey(o.key, item.key);
                });
                u64 size = 0, got = 0;
                Result r = ncmContentMetaDatabaseGetSize(&st.db[s], &size, &item.key);
                if (R_SUCCEEDED(r)) {
                    m.meta.resize(size);
                    r = ncmContentMetaDatabaseGet(&st.db[s], &item.key, &got, m.meta.data(), size);
                    m.meta.resize(R_SUCCEEDED(r) ? got : 0);
                }
                if (R_FAILED(r) || m.meta.empty())
                    return fail(r, "list");
                // What an update keeps to go from an older one, when it is here.
                NcmContentInfo infos[32] = {};
                s32 ni = 0;
                for (s32 start = 0;; start += ni) {
                    if (R_FAILED(ncmContentMetaDatabaseListContentInfo(&st.db[s], &ni, infos, 32, &item.key, start)))
                        break;
                    for (s32 c = 0; c < ni; ++c) {
                        bool here = false;
                        Piece p{infos[c], item.storage};
                        if (infos[c].content_type == NcmContentType_DeltaFragment &&
                            R_SUCCEEDED(ncmContentStorageHas(&st.cs[s], &here, &infos[c].content_id)) && here &&
                            R_SUCCEEDED(ncmContentStorageGetSizeFromContentId(&st.cs[s], &p.size, &infos[c].content_id)))
                            m.item.pieces.push_back(p);
                    }
                    if (ni < 32)
                        break;
                }
                if (!m.there)
                    for (const auto& p : m.item.pieces)
                        if (!has(pieces, p.info.content_id))
                            pieces.push_back(p);
                moving.push_back(std::move(m));
            }
            if (moving.empty())
                return nullptr;
            s64 bytes = 0, room = 0;
            for (const auto& p : pieces)
                bytes += p.size;
            total = bytes * 2; // written, then read back
            if (Result r = nsGetFreeSpaceSize(to, &room); R_FAILED(r))
                return fail(r, "storage");
            if (room < bytes + 64LL * 1024 * 1024)
                return "space";
            for (std::size_t want : {std::size_t(512) << 10, std::size_t(256) << 10, std::size_t(128) << 10})
                if ((buf = static_cast<u8*>(std::malloc(want)))) {
                    g_chunk = want;
                    break;
                }
            u8* const data = buf ? buf : g_fallbackBuf;
            if (!buf)
                g_chunk = sizeof(g_fallbackBuf);
            for (auto& p : pieces) {
                Staged item{p.info.content_id, {}};
                Result r = ncmContentStorageGeneratePlaceHolderId(&st.cs[d], &item.placeholder);
                if (R_SUCCEEDED(r))
                    r = ncmContentStorageCreatePlaceHolder(&st.cs[d], &item.content, &item.placeholder, p.size);
                if (R_FAILED(r))
                    return fail(r, "create");
                staged.push_back(item);
                Sha256Context sha;
                sha256ContextCreate(&sha);
                for (s64 off = 0; off < p.size;) {
                    if (const char* why = stop())
                        return why;
                    const std::size_t n = static_cast<std::size_t>(std::min<s64>(static_cast<s64>(g_chunk), p.size - off));
                    if (r = ncmContentStorageReadContentIdFile(&st.cs[s], data, n, &item.content, off); R_FAILED(r))
                        return fail(r, "read");
                    sha256ContextUpdate(&sha, data, n);
                    if (r = ncmContentStorageWritePlaceHolder(&st.cs[d], &item.placeholder, static_cast<u64>(off), data, n); R_FAILED(r))
                        return fail(r, "write");
                    off += static_cast<s64>(n);
                    done += static_cast<s64>(n);
                    note();
                }
                sha256ContextGetHash(&sha, p.hash);
            }
            while (!staged.empty()) {
                const Staged item = staged.back();
                ncmContentStorageDelete(&st.cs[d], &item.content); // a leftover without a game
                if (Result r = ncmContentStorageRegister(&st.cs[d], &item.content, &item.placeholder); R_FAILED(r))
                    return fail(r, "register");
                staged.pop_back();
                registered.push_back(item.content);
            }
            g_activity = "check";
            for (const auto& p : pieces) {
                Sha256Context sha;
                sha256ContextCreate(&sha);
                for (s64 off = 0; off < p.size;) {
                    if (const char* why = stop())
                        return why;
                    const std::size_t n = static_cast<std::size_t>(std::min<s64>(static_cast<s64>(g_chunk), p.size - off));
                    if (Result r = ncmContentStorageReadContentIdFile(&st.cs[d], data, n, &p.info.content_id, off); R_FAILED(r))
                        return fail(r, "read");
                    sha256ContextUpdate(&sha, data, n);
                    off += static_cast<s64>(n);
                    done += static_cast<s64>(n);
                    note();
                }
                u8 hash[SHA256_HASH_SIZE];
                sha256ContextGetHash(&sha, hash);
                if (std::memcmp(hash, p.hash, sizeof(hash)) != 0)
                    return "differs";
            }
            if (const char* why = stop())
                return why;
            if (g_openGame.load() == appId)
                return "open"; // opened meanwhile, now behind HOME
            for (const auto& m : moving) {
                if (m.there)
                    continue;
                if (Result r = ncmContentMetaDatabaseSet(&st.db[d], &m.item.key, m.meta.data(), m.meta.size()); R_FAILED(r))
                    return fail(r, "metaset");
                metasSet.push_back(m.item.key);
            }
            if (Result r = ncmContentMetaDatabaseCommit(&st.db[d]); R_FAILED(r))
                return fail(r, "commit");
            Service am{};
            if (Result r = nsGetApplicationManagerInterface(&am); R_FAILED(r))
                return fail(r, "ns");
            std::vector<ContentStorageRecord> old, records;
            Result r = listRecordContentMeta(&am, appId, old);
            if (R_FAILED(r) || old.empty()) {
                serviceClose(&am);
                return fail(r, "record");
            }
            const auto add = [&](const ContentStorageRecord& rec) {
                if (std::none_of(records.begin(), records.end(), [&](const ContentStorageRecord& o) {
                        return o.storageId == rec.storageId && sameKey(o.key, rec.key); }))
                    records.push_back(rec);
            };
            for (auto rec : old) {
                if (rec.storageId != NcmStorageId_GameCard &&
                    std::any_of(moving.begin(), moving.end(), [&](const Moving& m) { return sameKey(m.item.key, rec.key); }))
                    rec.storageId = static_cast<u8>(to);
                add(rec);
            }
            deleteRecord(&am, appId);
            r = pushRecord(&am, appId, records);
            if (R_FAILED(r))
                dlog("the old record back: rc=0x%X", pushRecord(&am, appId, old));
            serviceClose(&am);
            return R_FAILED(r) ? fail(r, "record") : nullptr;
        };
        reason = run();
        if (reason) {
            // As it was: what was written there goes.
            for (const auto& item : staged)
                ncmContentStorageDeletePlaceHolder(&st.cs[d], &item.placeholder);
            for (const auto& key : metasSet)
                ncmContentMetaDatabaseRemove(&st.db[d], &key);
            if (!metasSet.empty())
                ncmContentMetaDatabaseCommit(&st.db[d]);
            for (const auto& id : registered)
                ncmContentStorageDelete(&st.cs[d], &id);
        } else {
            for (const auto& m : moving)
                if (Result r = ncmContentMetaDatabaseRemove(&st.db[s], &m.item.key); R_FAILED(r))
                    dlog("meta remove rc=0x%X", r);
            ncmContentMetaDatabaseCommit(&st.db[s]);
            for (const auto& m : moving)
                for (const auto& p : m.item.pieces)
                    if (Result r = ncmContentStorageDelete(&st.cs[s], &p.info.content_id); R_FAILED(r))
                        dlog("content delete rc=0x%X", r);
        }
    }
    std::free(buf);
    ncmExit();
    if (!reason)
        finish(Done, "swapped");
    else
        finish(std::strcmp(reason, "cancel") == 0 ? Cancelled : Failed, reason);
}

// ── Captures and videos to the drive, and formatting it ─────────────────────
// The drive's "Prisma HOME" has a folder for each kind of file, and one under
// ROMs for each system the owner has on the micro SD card.
void makeFolders(s32 drive) {
    for (const char* name : {"Capturas", "Videos", "Musica", "ROMs"})
        if (Result r = g_usb.makeFolder(drive, name); R_FAILED(r)) {
            dlog("folder %s rc=0x%X", name, r);
            return;
        }
    DIR* dir = opendir("sdmc:/roms");
    if (!dir)
        return;
    int made = 0;
    while (const dirent* e = readdir(dir)) {
        if (e->d_name[0] == '.' || made >= 100)
            continue;
        if (e->d_type == DT_DIR && R_SUCCEEDED(g_usb.makeFolder(drive, std::string("ROMs/") + e->d_name)))
            ++made;
    }
    closedir(dir);
}

// The console names its captures with their date: 2025121620574400-<...>.jpg
u32 captureFatTime(const std::string& name, const struct stat& st) {
    int y = 0, mo = 0, d = 0, h = 0, mi = 0, sec = 0;
    if (name.size() > 16 && std::all_of(name.begin(), name.begin() + 14, [](char c) { return c >= '0' && c <= '9'; }) &&
        std::sscanf(name.c_str(), "%4d%2d%2d%2d%2d%2d", &y, &mo, &d, &h, &mi, &sec) == 6 && y >= 2017 && y <= 2107 &&
        mo >= 1 && mo <= 12 && d >= 1 && d <= 31 && h < 24 && mi < 60 && sec < 60)
        return static_cast<u32>(y - 1980) << 25 | static_cast<u32>(mo) << 21 | static_cast<u32>(d) << 16 |
               static_cast<u32>(h) << 11 | static_cast<u32>(mi) << 5 | static_cast<u32>(sec) / 2;
    if (st.st_mtime <= 0)
        return 0;
    timebudget::FullScope clocks;
    return fatTime(static_cast<u64>(st.st_mtime));
}

// "Capturas/x.jpg", "Capturas/x (2).jpg"...
std::string driveName(const std::string& path, int copy) {
    const std::string file = path.substr(path.find_last_of('/') + 1);
    const auto dot = file.find_last_of('.');
    std::string stem = file.substr(0, dot), ext = dot == std::string::npos ? std::string() : file.substr(dot);
    if (stem.size() > 180) {
        std::size_t cut = 180;
        while (cut > 0 && (static_cast<unsigned char>(stem[cut]) & 0xC0) == 0x80)
            --cut;
        stem.resize(cut);
    }
    if (copy > 1)
        stem += " (" + std::to_string(copy) + ")";
    const bool video = ext == ".mp4" || ext == ".MP4";
    return (video ? "Videos/" : "Capturas/") + stem + ext;
}

// One file, checked against the original. Null once the drive has it.
const char* copyFile(const std::string& path, s64 size, u32 date, s32 drive, DriveWriter& out, Pace& pace) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f)
        return "read";
    std::setvbuf(f, nullptr, _IONBF, 0);
    const char* reason = nullptr;
    u8 original[SHA256_HASH_SIZE] = {};
    bool hashed = false;
    auto stopped = [&]() {
        waitWhileGameInFront(pace.appId, pace.done, pace.total);
        return exists(kCancel);
    };
    auto hashDrive = [&](u8* hash) -> const char* {
        Sha256Context sha;
        sha256ContextCreate(&sha);
        for (s64 off = 0; off < size;) {
            if (stopped())
                return "cancel";
            const std::size_t n = static_cast<std::size_t>(std::min<s64>(static_cast<s64>(g_chunk), size - off));
            if (Result r = g_usb.readFile(off, out.any(), n); R_FAILED(r)) {
                g_lastRc = r;
                return "drive";
            }
            sha256ContextUpdate(&sha, out.any(), n);
            off += static_cast<s64>(n);
            pace.add(static_cast<s64>(n));
        }
        sha256ContextGetHash(&sha, hash);
        return nullptr;
    };
    const s64 doneBefore = pace.done;
    int copy = 1;
    // Perhaps it is there already; another file with its name stays.
    for (; !reason && copy <= 20; ++copy) {
        s64 there = 0;
        const Result r = g_usb.openFile(drive, driveName(path, copy), there);
        if (r == usb_module::kNotFound)
            break;
        if (R_FAILED(r)) {
            g_lastRc = r;
            reason = "drive";
            break;
        }
        if (there != size)
            continue;
        if (!hashed) {
            Sha256Context sha;
            sha256ContextCreate(&sha);
            for (s64 off = 0; off < size && !reason;) {
                const std::size_t n = static_cast<std::size_t>(std::min<s64>(static_cast<s64>(g_chunk), size - off));
                if (stopped())
                    reason = "cancel";
                else if (std::fread(out.any(), 1, n, f) != n)
                    reason = "read";
                sha256ContextUpdate(&sha, out.any(), n);
                off += static_cast<s64>(n);
            }
            sha256ContextGetHash(&sha, original);
            hashed = true;
        }
        u8 hash[SHA256_HASH_SIZE];
        if (!reason)
            reason = hashDrive(hash);
        g_usb.closeFile();
        pace.done = doneBefore;
        if (!reason && std::memcmp(hash, original, sizeof(hash)) == 0) {
            std::fclose(f);
            pace.add(size * 2);
            return nullptr;
        }
    }
    if (!reason && copy > 20)
        reason = "usbwrite";
    if (!reason) {
        std::rewind(f);
        if (Result r = g_usb.beginFile(drive, size, date); R_FAILED(r)) {
            reason = writeReason(r);
        } else {
            Sha256Context sha;
            sha256ContextCreate(&sha);
            for (s64 off = 0; off < size && !reason;) {
                if (stopped()) {
                    reason = "cancel";
                    break;
                }
                u8* buf = out.next();
                const std::size_t n = static_cast<std::size_t>(std::min<s64>(static_cast<s64>(g_chunk), size - off));
                if (std::fread(buf, 1, n, f) != n) {
                    reason = "read";
                    break;
                }
                sha256ContextUpdate(&sha, buf, n);
                if (Result w = out.push(off, n); R_FAILED(w))
                    reason = writeReason(w);
                off += static_cast<s64>(n);
                pace.add(static_cast<s64>(n));
            }
            sha256ContextGetHash(&sha, original);
            if (Result w = out.drain(); R_FAILED(w) && !reason)
                reason = writeReason(w);
            while (!reason) {
                const Result w = g_usb.finishFile(driveName(path, copy));
                if (R_SUCCEEDED(w))
                    break;
                if (w != usb_module::kExists || ++copy > 20)
                    reason = writeReason(w);
            }
            if (reason) {
                g_usb.cancel();
            } else {
                u8 hash[SHA256_HASH_SIZE];
                s64 there = 0;
                if (Result w = g_usb.openFile(drive, driveName(path, copy), there); R_FAILED(w)) {
                    g_lastRc = w;
                    reason = "drive";
                } else {
                    reason = there == size ? hashDrive(hash) : "differs";
                    g_usb.closeFile();
                    if (!reason && std::memcmp(hash, original, sizeof(hash)) != 0)
                        reason = "differs";
                }
                if (reason)
                    g_usb.discard();
            }
        }
    }
    std::fclose(f);
    return reason;
}

// files.txt has the paths, one on each line. files_done.txt, the ones that the
// drive now has, for the menu to ask whether they go from the console.
void copyFilesToUsb(u64 id) {
    g_activity = "tousb";
    g_lastRc = 0;
    std::remove(kFilesDone);
    Pace pace{id};
    writeProgress(id, 0, 0, Copying, g_activity);
    struct Item { std::string path; s64 size; u32 date; };
    std::vector<Item> items;
    std::vector<std::string> done;
    const char* reason = nullptr;
    if (FILE* f = std::fopen(kFiles, "r")) {
        char line[1024];
        while (std::fgets(line, sizeof(line), f)) {
            std::string path(line);
            while (!path.empty() && (path.back() == '\n' || path.back() == '\r'))
                path.pop_back();
            struct stat st{};
            if (path.rfind("sdmc:/", 0) != 0 || stat(path.c_str(), &st) != 0 || !S_ISREG(st.st_mode) || st.st_size <= 0)
                continue;
            items.push_back({path, static_cast<s64>(st.st_size), captureFatTime(path.substr(path.find_last_of('/') + 1), st)});
            pace.total += static_cast<s64>(st.st_size) * 2; // written, then read back
        }
        std::fclose(f);
    }
    std::remove(kFiles);
    dlog("start %zu files to the USB drive, %lld bytes", items.size(), static_cast<long long>(pace.total / 2));
    if (items.empty()) {
        reason = "read";
    } else if (!g_usb.open() || !g_usb.takesFiles()) {
        reason = "nomodule";
    } else {
        usb_module::Drive drives[4] = {};
        const s32 count = g_usb.listDrives(drives, 4);
        const usb_module::Drive* target = roomiest(drives, count);
        if (!target) {
            reason = "nodrive";
        } else {
            makeFolders(target->drive);
            DriveWriter out;
            const u64 started = nowNs();
            for (const auto& item : items) {
                reason = copyFile(item.path, item.size, item.date, target->drive, out, pace);
                if (reason) {
                    dlog("  %s: %s rc=0x%X", item.path.c_str(), reason, g_lastRc);
                    break;
                }
                done.push_back(item.path);
            }
            dlog("speed: %.1f MB/s, copied and checked", megabytesPerSecond(pace.done / 2, nowNs() - started));
        }
    }
    if (!done.empty())
        if (FILE* f = std::fopen(kFilesDone, "w")) {
            for (const auto& path : done)
                std::fprintf(f, "%s\n", path.c_str());
            std::fclose(f);
        }
    g_activity = nullptr;
    std::remove(kCancel);
    const bool cancelled = reason && std::strcmp(reason, "cancel") == 0;
    dlog("files end: %zu of %zu, %s rc=0x%X", done.size(), items.size(), reason ? reason : "done", g_lastRc);
    writeProgress(id, pace.done, pace.total, cancelled ? Cancelled : reason ? Failed : Done, reason ? reason : "files");
}

// The owner was asked twice. The module only touches the drive that still has
// that capacity and serial, and never one a game is open from.
void formatDrive(u64 capacity, s32 drive, u32 serial) {
    const char* said = "none";
    Result r = 0;
    if (g_usb.open() && g_usb.takesFiles()) {
        dlog("format drive %d, %llu bytes, serial %08X", drive, static_cast<unsigned long long>(capacity), serial);
        const u64 started = nowNs();
        r = g_usb.format(drive, capacity, serial, fatTimeNow());
        dlog("format rc=0x%X in %.1f s", r, static_cast<double>(nowNs() - started) / 1e9);
        said = R_SUCCEEDED(r) ? "ok" : r == usb_module::kInUse ? "busy"
             : r == MAKERESULT(505, 18) ? "none" : "failed"; // 18: not connected, or another drive
        if (R_SUCCEEDED(r))
            makeFolders(drive);
    }
    const std::string tmp = std::string(kFormat) + ".tmp";
    if (FILE* f = std::fopen(tmp.c_str(), "w")) {
        std::fprintf(f, "%s %X\n", said, r);
        std::fclose(f);
        std::remove(kFormat);
        std::rename(tmp.c_str(), kFormat);
    }
}

const char* ejectAll(usb_module::Client& usb) {
    if (!usb.open())
        return "none";
    usb_module::Drive drives[4] = {};
    const s32 count = usb.listDrives(drives, 4);
    Result last = 0;
    for (s32 i = 0; i < count; ++i) {
        const Result r = usb.eject(drives[i].drive);
        dlog("eject '%.47s' rc=0x%X", drives[i].name, r);
        if (R_FAILED(r))
            last = r;
    }
    if (count <= 0)
        return "none";
    return R_SUCCEEDED(last) ? "ok" : last == usb_module::kInUse ? "busy" : "failed";
}

// Before the power goes: a game closed a moment ago may still count as open.
const char* ejectForPower(usb_module::Client& usb) {
    const char* said = ejectAll(usb);
    for (int i = 0; i < 10 && std::strcmp(said, "busy") == 0; ++i) {
        svcSleepThread(500'000'000ULL);
        said = ejectAll(usb);
        if (std::strcmp(said, "none") == 0)
            said = "ok"; // the last one went on this turn
    }
    return said;
}

void sayEject(const char* said) {
    const std::string tmp = std::string(kEject) + ".tmp";
    if (FILE* f = std::fopen(tmp.c_str(), "w")) {
        std::fprintf(f, "%s\n", said);
        std::fclose(f);
        std::remove(kEject);
        std::rename(tmp.c_str(), kEject);
    }
}

// drive.txt: "<drives> <free bytes> <capacity> <exFAT> <module>" of the one a
// copy would go to, so the menu only offers what can be done; and, for a drive
// that should be formatted, "format <drive> <capacity> <serial> <fat32 or
// unreadable> <games> <name>". Written when it changes.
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
    u32 module = 0;
    char format[160] = {};
    if (g_usb.open()) {
        module = g_usb.version();
        usb_module::Drive drives[4] = {};
        const s32 listed = g_usb.listDrives(drives, 4);
        for (s32 i = 0; i < listed; ++i) {
            if (module >= 2 && !format[0] && (drives[i].state == 0 || (drives[i].state != 3 && !drives[i].exfat)))
                std::snprintf(format, sizeof(format), "format %d %llX %X %s %u %.47s\n", drives[i].drive,
                              static_cast<unsigned long long>(drives[i].capacity), drives[i].serial,
                              drives[i].state == 0 ? "unreadable" : "fat32", drives[i].games, drives[i].name);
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
    char line[288];
    std::snprintf(line, sizeof(line), "%d %llu %llu %d %u\n%s", count, static_cast<unsigned long long>(free),
                  static_cast<unsigned long long>(capacity), exfat, module, format);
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

// The module draws its own mark inside the icon of each game it serves: the
// USB symbol and, next to it, a box or a card. Prisma has its own mark for the
// tile, so the module's is turned off (once: the owner can turn it on again in
// its Manager) and the icons that were kept with it are read again, each when
// its drive is in. kPlainIcons tells the menu which ones are done.
void plainUsbIcons() {
    static int s_moduleMark = -1; // not asked yet
    static u64 s_next = 0, s_readyAt = 0;
    static std::set<u64> s_tried; // with this drive
    const u64 now = armTicksToNs(armGetSystemTick()) / 1000000ULL;
    if (now < s_next)
        return;
    s_next = now + 3000;
    if (!g_usb.open())
        return;
    if (s_moduleMark < 0) {
        bool on = false;
        if (R_FAILED(g_usb.iconMark(on)))
            return;
        if (on && !exists(kMarkOff)) {
            std::string text;
            if (FILE* f = std::fopen(kLoaderConfig, "rb")) {
                char part[512];
                for (std::size_t n; (n = std::fread(part, 1, sizeof(part), f)) > 0 && text.size() < 8192;)
                    text.append(part, n);
                std::fclose(f);
            }
            if (text.empty() || text.size() >= 8192)
                return;
            const std::string changed = atmosphere_ini::withValue(text, "usbloadernx", "badge", "0");
            const std::string fresh = std::string(kLoaderConfig) + ".nuevo", before = std::string(kLoaderConfig) + ".anterior";
            FILE* f = std::fopen(fresh.c_str(), "wb");
            bool ok = f && std::fwrite(changed.data(), 1, changed.size(), f) == changed.size();
            if (f)
                ok = std::fclose(f) == 0 && ok;
            if (ok) {
                std::remove(before.c_str());
                ok = std::rename(kLoaderConfig, before.c_str()) == 0;
                if (ok && std::rename(fresh.c_str(), kLoaderConfig) != 0) {
                    std::rename(before.c_str(), kLoaderConfig);
                    ok = false;
                }
            }
            if (ok) {
                std::remove(before.c_str());
                g_usb.reloadConfig();
                ok = R_SUCCEEDED(g_usb.iconMark(on)) && !on;
            }
            dlog("the module's mark on the icons: %s", ok ? "off" : "could not be turned off");
            if (!ok)
                on = true;
            if (FILE* done = std::fopen(kMarkOff, "w"))
                std::fclose(done);
        }
        s_moduleMark = on ? 1 : 0;
        if (on)
            std::remove(usb_loader::kPlainIconsPath);
    }
    if (s_moduleMark != 0)
        return;
    usb_module::Drive drives[4] = {};
    const s32 count = g_usb.listDrives(drives, 4);
    if (!std::any_of(drives, drives + count, [](const usb_module::Drive& d) { return d.state == 2; })) {
        s_tried.clear();
        s_readyAt = 0;
        return;
    }
    if (s_readyAt == 0)
        s_readyAt = now;
    if (now < s_readyAt + 8000)
        return; // its games are coming into HOME
    const auto plain = usb_loader::loadPlainIcons();
    for (u64 id : usb_loader::loadTitleIds()) {
        if (plain.count(id) || g_gameInFront.load() || exists(kRequest) || !s_tried.insert(id).second)
            continue;
        if (!core::refreshControlData(id, true))
            continue; // of another drive: when that one is in
        if (FILE* f = std::fopen(usb_loader::kPlainIconsPath, "a")) {
            std::fprintf(f, "%016llX\n", static_cast<unsigned long long>(id));
            std::fclose(f);
        }
    }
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
    std::remove(kFormat);
    int iconsIn = 10; // seconds: ns is busy at first
    while (true) {
        for (int i = 0; i < 10 && !g_powerAsked.load(); ++i)
            svcSleepThread(100'000'000ULL);
        if (g_powerAsked.load()) {
            std::remove(kCancel);
            std::remove(kRequest);
            dlog("power: drives %s", ejectForPower(g_usb));
            g_powerReady.store(true);
            // Nothing else is written: the power is about to go.
            while (g_powerAsked.load())
                svcSleepThread(100'000'000ULL);
            continue;
        }
        if (!g_gameInFront.load()) {
            if (iconsIn > 0 && --iconsIn == 0)
                fixOldUsbIcons();
            plainUsbIcons();
        }
        noteDrive(false); // over a game too (4.6): the panel offers to eject it, and says when one comes
        FILE* f = std::fopen(kRequest, "r");
        if (!f)
            continue;
        unsigned long long id = 0;
        int storage = 0;
        int fromUsb = 0;
        unsigned serial = 0;
        const int n = std::fscanf(f, "%llx %d %d %x", &id, &storage, &fromUsb, &serial);
        std::fclose(f);
        std::remove(kRequest);
        std::remove(kCancel);
        g_sleepStop.store(false);
        // Only these write to the drive; the rest read it or the card.
        g_driveJob.store(n >= 3 && (fromUsb == 5 || ((fromUsb == 2 || fromUsb == 7) && id != 0)) ? 1
                         : fromUsb == 6 ? 2 : 0);
        if (n >= 3 && fromUsb == 4) {
            sayEject(ejectAll(g_usb));
            noteDrive(true);
        } else if (n >= 3 && fromUsb == 8) {
            // The menu turns the console off or restarts it once this answers:
            // the answer goes last, with everything else already on the card.
            const char* said = ejectForPower(g_usb);
            dlog("before power: drives %s", said);
            noteDrive(true);
            fsdevCommitDevice("sdmc");
            sayEject(said);
            fsdevCommitDevice("sdmc");
        } else if (n >= 3 && fromUsb == 5) {
            copyFilesToUsb(id);
            noteDrive(true);
        } else if (fromUsb == 6) {
            if (n >= 4 && id != 0)
                formatDrive(id, storage, serial);
            noteDrive(true);
        } else if (n >= 3 && id != 0 && (fromUsb == 2 || fromUsb == 3 || fromUsb == 7)) {
            if (fromUsb != 3)
                copyToUsb(id, fromUsb == 7);
            else
                removeFromConsole(id);
            noteDrive(true);
        } else if (n >= 3 && fromUsb == 9) {
            if (id != 0 && (storage == NcmStorageId_SdCard || storage == NcmStorageId_BuiltInUser))
                moveInside(id, static_cast<NcmStorageId>(storage));
        } else if (n >= 2 && id != 0 && (storage == NcmStorageId_SdCard || storage == NcmStorageId_BuiltInUser)) {
            dlog("request %016llX storage %d", id, storage);
            if (n >= 3 && fromUsb == 1)
                installFromUsb(id, static_cast<NcmStorageId>(storage));
            else
                install(id, static_cast<NcmStorageId>(storage));
        }
        g_driveJob.store(0);
    }
}

} // namespace

void start() {
    if (R_FAILED(threadCreate(&g_thread, worker, nullptr, g_stack, sizeof(g_stack), 0x3E, -2))) {
        dlog("threadCreate failed");
        return;
    }
    g_started = R_SUCCEEDED(threadStart(&g_thread));
}

void letGoForPower() {
    if (!g_started) { // at start-up, before the worker
        usb_module::Client usb;
        dlog("power at start-up: drives %s", ejectForPower(usb));
        return;
    }
    g_powerReady.store(false);
    if (FILE* f = std::fopen(kCancel, "w")) // a copy stops and cleans up
        std::fclose(f);
    g_powerAsked.store(true);
    // A hard drive takes a while to stop; one that never answers must not
    // leave the console on.
    for (int i = 0; i < 250 && !g_powerReady.load(); ++i)
        svcSleepThread(100'000'000ULL);
    if (!g_powerReady.load())
        dlog("power: the drives did not answer");
}

void powerCanceled() { g_powerAsked.store(false); }

void letGoForSleep() {
    const int job = g_driveJob.load();
    if (job == 0)
        return;
    if (job == 1) {
        g_sleepStop.store(true);
        if (FILE* f = std::fopen(kCancel, "w")) // stops and cleans up, as Cancel does
            std::fclose(f);
    }
    // 100 ms steps: a copy answers within one piece; a format runs to its end.
    const int steps = job == 1 ? 120 : 600;
    int i = 0;
    while (i < steps && g_driveJob.load() != 0) {
        svcSleepThread(100'000'000ULL);
        ++i;
    }
    dlog("before sleep: %s %s after %d ms", job == 1 ? "copy" : "format",
         g_driveJob.load() == 0 ? "ended" : "still running", i * 100);
    fsdevCommitDevice("sdmc");
}

void setGameInFront(bool inFront, unsigned long long openGame) {
    g_gameInFront.store(inFront);
    g_openGame.store(openGame);
}

} // namespace switchu::daemon::cart_install
