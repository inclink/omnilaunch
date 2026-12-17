// test IMAGE SECTOR_SIZE MODE   MODE: format, use (an image made elsewhere), format-fail
#include <stratosphere.hpp>
#include <cstdlib>
#include <random>
#include <string>
#include <vector>
#include "usbl_disk_io.hpp"
#include "usbl_results.hpp"
#include "storage/usbl_volume.hpp"
#include "storage/usbl_game_writer.hpp"
extern "C" {
#include "fatfs/ff.h"
}
using namespace ams;
using namespace ams::mitm::usbl;
static int g_checks = 0;
#define CHECK(c) do { ++g_checks; if (!(c)) { printf("FAILED %s:%d %s\n", __FILE__, __LINE__, #c); exit(1); } } while (0)
static usb::MassStorageDevice dev;
static FATFS fatfs;

static bool mount() {
    BindDiskDevice(0, &dev);
    if (f_mount(&fatfs, "0:", 1) != FR_OK) return false;
    NotifyVolumeMounted(0);
    return true;
}
static void unmount() { NotifyVolumeUnmounted(0); f_mount(nullptr, "0:", 0); }
static FRESULT format() {
    std::vector<u8> work(256 << 10);
    BindDiskDevice(0, &dev);
    const MKFS_PARM o = {FM_EXFAT, 1, static_cast<UINT>((1 << 20) / dev.ss), 0, 0};
    return f_mkfs("0:", &o, work.data(), work.size());
}
static std::vector<u8> bytes(size_t n, unsigned seed) {
    std::mt19937 r(seed); std::vector<u8> v(n);
    for (auto &b : v) b = r();
    return v;
}
// Writes in pieces of `step` (the first one `head` long, as an NSP's header).
static Result put(const std::vector<u8> &v, size_t head, size_t step) {
    for (size_t at = 0; at < v.size();) {
        const size_t n = std::min(at == 0 && head ? head : step, v.size() - at);
        R_TRY(WriteGameFile(at, v.data() + at, n));
        at += n;
    }
    R_SUCCEED();
}
static bool same(const char *name, const std::vector<u8> &v) {
    s64 size = 0;
    if (R_FAILED(OpenPrismaFile(&size, 0, name, strlen(name))) || size != (s64)v.size()) return false;
    std::vector<u8> got(v.size());
    for (size_t at = 0; at < got.size(); at += 256 << 10)
        if (R_FAILED(ReadPrismaFile(at, got.data() + at, std::min<size_t>(256 << 10, got.size() - at)))) return false;
    ClosePrismaFile();
    return got == v;
}
static bool sameRaw(const char *path, const std::vector<u8> &v) {
    FIL f; UINT n = 0;
    if (f_open(&f, path, FA_READ) != FR_OK || f_size(&f) != v.size()) return false;
    std::vector<u8> got(v.size());
    const bool ok = f_read(&f, got.data(), got.size(), &n) == FR_OK && n == got.size() && got == v;
    f_close(&f);
    return ok;
}
#define NAME(s) s, strlen(s)

int main(int, char **argv) {
    dev.ss = atoi(argv[2]);
    dev.f = fopen(argv[1], "r+b");
    fseeko(dev.f, 0, SEEK_END);
    dev.blocks = ftello(dev.f) / dev.ss;
    const std::string mode = argv[3];
    if (mode == "format-fail") {
        dev.fail_after = 3;
        CHECK(format() != FR_OK);
        dev.fail_after = -1;
        puts("ok: a drive that fails is reported");
        return 0;
    }
    if (mode == "format") {
        SetFatTime((2026u - 1980) << 25 | 12u << 21 | 16u << 16 | 22u << 11);
        const int before = dev.writes;
        CHECK(format() == FR_OK);
        printf("format: %d writes\n", dev.writes - before);
        CHECK(mount());
        CHECK(fatfs.fs_type == FS_EXFAT);
        CHECK(f_setlabel("0:PRISMA") == FR_OK);
        CHECK(R_SUCCEEDED(MakeGamesFolder(0)));
        printf("cluster %u KB, data at sector %llu\n", fatfs.csize * fatfs.ssize / 1024, (unsigned long long)fatfs.database);
        CHECK(fatfs.database * dev.ss % (1 << 20) == 0);
        if (argv[4]) return 0; // only the format: large sparse images
    } else {
        CHECK(mount());
    }

    const u32 date = (2025u - 1980) << 25 | 3u << 21 | 9u << 16 | 14u << 11 | 30u << 5 | 10u;
    // A game: header, then whole pieces; contiguous, so in large commands.
    const auto game = bytes((9 << 20) + 0x600, 1);
    int before = dev.writes;
    CHECK(R_SUCCEEDED(BeginGameFile(0, game.size(), 0)));
    CHECK(IsWritingGameFile(0));
    before = dev.writes;
    CHECK(R_SUCCEEDED(put(game, 0x600, 256 << 10)));
    printf("game: %d writes for 9 MB\n", dev.writes - before);
    if (dev.ss == 512) CHECK(dev.writes - before <= 40);
    CHECK(R_FAILED(FinishPrismaFile(NAME("Capturas/no.jpg")))); // not that kind of file
    CHECK(R_FAILED(FinishGameFile(NAME("../x.nsp"))));
    CHECK(R_SUCCEEDED(FinishGameFile(NAME("Juego [0100].nsp"))));
    CHECK(sameRaw("0:/usbloadernx/games/Juego [0100].nsp", game));

    // Captures of every awkward size, with their date.
    CHECK(R_SUCCEEDED(MakePrismaFolder(0, NAME("ROMs/Super Nintendo"))));
    CHECK(R_SUCCEEDED(MakePrismaFolder(0, NAME("ROMs/Super Nintendo"))));
    int seed = 10;
    for (size_t n : {1ul, 511ul, 512ul, 513ul, 4095ul, 4096ul, 4097ul, 131072ul, 262144ul, 262145ul, 1234567ul}) {
        const auto v = bytes(n, ++seed);
        const std::string name = "Capturas/foto " + std::to_string(n) + " ñ.jpg";
        CHECK(R_SUCCEEDED(BeginPrismaFile(0, n, date)));
        CHECK(R_SUCCEEDED(put(v, 0, 256 << 10)));
        CHECK(R_SUCCEEDED(FinishPrismaFile(NAME(name.c_str()))));
        CHECK(same(name.c_str(), v));
        FILINFO i;
        CHECK(f_stat(("0:/Prisma HOME/" + name).c_str(), &i) == FR_OK);
        CHECK((u32(i.fdate) << 16 | i.ftime) == date);
        // An odd step: the pieces of a sector are put together.
        CHECK(R_SUCCEEDED(BeginPrismaFile(0, n, date)));
        CHECK(R_SUCCEEDED(put(v, 512, 777)));
        CHECK(ResultFileExists::Includes(FinishPrismaFile(NAME(name.c_str())))); // never replaced
        CHECK(R_SUCCEEDED(FinishPrismaFile(NAME((name + "2").c_str()))));
        CHECK(same((name + "2").c_str(), v));
        CHECK(R_SUCCEEDED(DiscardGameFile()));
        s64 size;
        CHECK(ResultContentNotFound::Includes(OpenPrismaFile(&size, 0, NAME((name + "2").c_str()))));
        CHECK(same(name.c_str(), v));
    }
    // Names that would leave the folder.
    for (const char *bad : {"", "/x", "a/../../x", "..", "a\\b", "1:/x", "a//b", "a/", "a\nb"}) {
        CHECK(R_FAILED(MakePrismaFolder(0, NAME(bad))));
    }
    // A fragmented drive: every second piece of it taken.
    u32 full = 0;
    {
        DWORD freeClusters; FATFS *fs;
        CHECK(f_getfree("0:", &freeClusters, &fs) == FR_OK);
        const u64 free_bytes = u64(freeClusters) * fs->csize * fs->ssize;
        const auto chunk = bytes(1 << 20, 99);
        std::vector<std::string> names;
        for (u64 used = 0; used + (2 << 20) < free_bytes; used += 1 << 20) {
            FIL f; UINT n;
            names.push_back("0:/r" + std::to_string(full++));
            CHECK(f_open(&f, names.back().c_str(), FA_CREATE_NEW | FA_WRITE) == FR_OK);
            CHECK(f_write(&f, chunk.data(), chunk.size(), &n) == FR_OK && n == chunk.size());
            CHECK(f_close(&f) == FR_OK);
        }
        CHECK(ResultNotEnoughSpace::Includes(BeginPrismaFile(0, 8 << 20, 0)));
        for (size_t i = 0; i < names.size(); i += 2) CHECK(f_unlink(names[i].c_str()) == FR_OK);
        const auto v = bytes(7654321, 5);
        CHECK(R_SUCCEEDED(BeginPrismaFile(0, v.size(), date)));
        CHECK(R_SUCCEEDED(put(v, 0, 256 << 10)));
        CHECK(R_SUCCEEDED(FinishPrismaFile(NAME("Videos/partido.mp4"))));
        CHECK(same("Videos/partido.mp4", v));
        for (size_t i = 1; i < names.size(); i += 2) CHECK(f_unlink(names[i].c_str()) == FR_OK);
        CHECK(same("Videos/partido.mp4", v));
    }
    // Cancelled, failed, and unplugged half way: the rest is untouched.
    CHECK(R_SUCCEEDED(BeginPrismaFile(0, 5 << 20, 0)));
    CHECK(R_SUCCEEDED(WriteGameFile(0, game.data(), 1 << 20)));
    CancelGameFile();
    CHECK(R_FAILED(WriteGameFile(1 << 20, game.data(), 512)));
    FILINFO i;
    CHECK(f_stat("0:/Prisma HOME/prisma-copia.part", &i) == FR_NO_FILE);
    CHECK(R_SUCCEEDED(BeginPrismaFile(0, 5 << 20, 0)));
    dev.fail_after = 0;
    CHECK(R_FAILED(WriteGameFile(0, game.data(), 1 << 20)));
    dev.fail_after = -1;
    CancelGameFile();
    CHECK(R_SUCCEEDED(BeginPrismaFile(0, 5 << 20, 0)));
    unmount();
    CHECK(R_FAILED(WriteGameFile(0, game.data(), 512)));
    CHECK(mount());
    CHECK(R_SUCCEEDED(BeginPrismaFile(0, 1000, 0))); // what the cut-off copy left goes
    CancelGameFile();
    CHECK(sameRaw("0:/usbloadernx/games/Juego [0100].nsp", game));
    CHECK(same("Videos/partido.mp4", bytes(7654321, 5)));
    unmount();
    fclose(dev.f);
    printf("ok: %d checks\n", g_checks);
}
