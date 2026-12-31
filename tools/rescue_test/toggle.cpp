// projects/rescue/toggle.c itself, with Hekate's FatFs, on a card image.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
extern "C" {
#include <libs/fatfs/ff.h>
#include <libs/fatfs/diskio.h>
#include "toggle.h"
FILE* g_img; int g_writesLeft = -1; // -1: all; 0: the power is gone
void gfx_printf(const char*, ...) {}
DSTATUS disk_status(BYTE) { return 0; }
DSTATUS disk_initialize(BYTE) { return 0; }
DRESULT disk_read(BYTE, BYTE* b, DWORD s, UINT n) { fseek(g_img, (long)s * 512, SEEK_SET); return fread(b, 512, n, g_img) == n ? RES_OK : RES_ERROR; }
DRESULT disk_write(BYTE, const BYTE* b, DWORD s, UINT n) {
    if (g_writesLeft == 0) return RES_ERROR;
    if (g_writesLeft > 0) --g_writesLeft;
    fseek(g_img, (long)s * 512, SEEK_SET); fwrite(b, 512, n, g_img); return RES_OK;
}
DRESULT disk_ioctl(BYTE, BYTE, void*) { return RES_OK; }
}
static int bad = 0;
#define OK(x) do { if (!(x)) { printf("!! line %d: %s\n", __LINE__, #x); bad = 1; } } while (0)
static const std::string H = "atmosphere/contents/0100000000001000/", O = "atmosphere/contents/010000000000100C/";
static void put(const std::string& p, const char* t) {
    for (size_t i = p.find('/'); i != std::string::npos; i = p.find('/', i + 1)) f_mkdir(p.substr(0, i).c_str());
    FIL f; UINT n; OK(f_open(&f, p.c_str(), FA_WRITE | FA_CREATE_ALWAYS) == FR_OK); f_write(&f, t, strlen(t), &n); f_close(&f);
}
static std::string get(const std::string& p) {
    FIL f; UINT n = 0; char b[64] = {}; if (f_open(&f, p.c_str(), FA_READ) != FR_OK) return "-"; f_read(&f, b, 63, &n); f_close(&f); return b;
}
static FATFS fs;
static void mount() { f_mount(nullptr, "", 0); OK(f_mount(&fs, "", 1) == FR_OK); }
int main(int, char** a) {
    g_img = fopen(a[1], "r+b");
    mount();
    OK(prisma_on() == PRISMA_NOT_THERE); OK(prisma_off() == PRISMA_ALREADY);
    put("config/OmniLaunch/config.json", "mine"); put(H + "exefs.nsp", "home"); put(H + "romfs/x", "theme");
    put(O + "prisma.txt", "m"); put(O + "exefs/main", "ovl"); put(O + "exefs/main.npdm", "npdm");
    for (int i = 0; i < 3; ++i) {
        OK(prisma_off() == PRISMA_DONE); mount();
        OK(get(H + "exefs.nsp") == "-"); OK(get(H + "exefs.nsp.disabled") == "home"); OK(get(O + "exefs/main") == "-"); OK(get(O + "exefs.prisma-off/main") == "ovl");
        OK(get(H + "romfs/x") == "theme"); OK(prisma_off() == PRISMA_ALREADY);
        OK(prisma_on() == PRISMA_DONE); mount();
        OK(get(H + "exefs.nsp") == "home"); OK(get(H + "exefs.nsp.disabled") == "-"); OK(get(O + "exefs/main.npdm") == "npdm"); OK(prisma_on() == PRISMA_ALREADY);
    }
    // Off, and then the ZIP of another version by hand: the new one stays, on and off.
    OK(prisma_off() == PRISMA_DONE); put(H + "exefs.nsp", "new"); put(O + "exefs/main", "newovl"); put(O + "exefs/main.npdm", "n");
    OK(prisma_on() == PRISMA_ALREADY); OK(get(H + "exefs.nsp") == "new"); OK(get(O + "exefs/main") == "newovl");
    OK(prisma_off() == PRISMA_DONE); OK(get(H + "exefs.nsp.disabled") == "new"); OK(get(O + "exefs.prisma-off/main") == "newovl");
    OK(prisma_on() == PRISMA_DONE);
    // Somebody else's overlay is not touched.
    f_unlink((O + "prisma.txt").c_str()); OK(prisma_off() == PRISMA_DONE); OK(get(O + "exefs/main") == "newovl"); OK(prisma_on() == PRISMA_DONE); put(O + "prisma.txt", "m");
    // The power goes at every write: it is still there under one of the names, and doing it again ends it.
    int cuts = 0;
    for (int off = 1; off >= 0; --off)
        for (int n = 0; n < 60; ++n) {
            g_writesLeft = -1; mount(); off ? prisma_on() : prisma_off(); mount();
            g_writesLeft = n; const prisma_result r = off ? prisma_off() : prisma_on(); g_writesLeft = -1;
            if (r == PRISMA_CARD) ++cuts;
            mount();
            const bool there = get(H + "exefs.nsp") == "new" || get(H + "exefs.nsp.disabled") == "new";
            OK(there);
            const prisma_result again = off ? prisma_off() : prisma_on(); OK(again == PRISMA_DONE || again == PRISMA_ALREADY);
            OK(get(H + (off ? "exefs.nsp.disabled" : "exefs.nsp")) == "new"); OK(get(O + (off ? "exefs.prisma-off/main" : "exefs/main")) == "newovl");
        }
    for (int i = 0; i < 300; ++i) prisma_log("off", PRISMA_DONE);
    OK(get("config/OmniLaunch/config.json") == "mine"); OK(get("config/OmniLaunch/hekate_log.txt").substr(0, 9) == "off: done");
    f_mount(nullptr, "", 0); fclose(g_img);
    printf("%s: %s (%d cuts)\n", a[2], bad ? "FAILED" : "ok", cuts);
    return bad;
}
