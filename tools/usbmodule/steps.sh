#!/bin/bash
# Runs the real steps of CardsUsbModule.cpp on a folder that stands for the SD
# card: try, keep, put back after a power cut, with package3 locked as
# Atmosphère does.
#   steps.sh HEKATE_IPL.ini BASE.package3...
set -e
cd "$(dirname "$0")/../.."
ipl=$(realpath "$1"); shift
out=$(mktemp -d); trap 'rm -rf "$out"' EXIT
python3 - "$out" <<'P'
import re, sys
s = open('projects/menu/src/cards/CardsUsbModule.cpp').read()
part = s[s.index('namespace {\nnamespace fs'):s.index('struct CardsHomeActivity::UsbModule')]
open(sys.argv[1] + '/steps.inc', 'w').write(part.replace('sdmc:/', 'sd/').replace('std::remove(', 'test_remove(').replace('std::rename(', 'test_rename('))
P
cat > "$out/main.cpp" <<'C'
#include <switchu/hekate_entries.hpp>
#include <switchu/hekate_rtc_reason.hpp>
#include <switchu/package3.hpp>
#include <openssl/sha.h>
#include <cassert>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#define SWITCHU_MENU
using u64 = unsigned long long; using Result = int; enum SplConfigItem { A };
#define R_FAILED(x) ((x) != 0)
static u64 g_emummc = 0; static int g_fw = 22;
static int splGetConfig(SplConfigItem, u64* v) { *v = g_emummc; return 0; }
static bool hosversionBefore(int a, int, int) { return g_fw < a; }
static bool hosversionAtLeast(int a, int, int) { return g_fw >= a; }
using Sha256Context = SHA256_CTX;
static void sha256ContextCreate(Sha256Context* c) { SHA256_Init(c); }
static void sha256ContextUpdate(Sha256Context* c, const void* d, size_t n) { SHA256_Update(c, d, n); }
static void sha256ContextGetHash(Sha256Context* c, void* o) { SHA256_Final((unsigned char*)o, c); }
static void sha256CalculateHash(void* o, const void* d, size_t n) { SHA256((const unsigned char*)d, n, (unsigned char*)o); }
namespace switchu { static bool commitSdCard(const char*) { return true; } }
struct DebugLog { template <class... T> static void log(const char* f, T... a) { std::printf(f, a...); std::puts(""); } };
static std::string g_locked; // a file somebody keeps open
static int test_remove(const char* p) { return g_locked == p ? -1 : std::remove(p); }
static int test_rename(const char* a, const char* b) { return g_locked == a || g_locked == b ? -1 : std::rename(a, b); }
#include "steps.inc"
int main(int, char** argv) {
    const std::string base = hashOfFile(kPackage);
    assert(whyNot(base).empty());
    g_fw = 23; assert(whyNot(base) == "firmware"); g_fw = 22;
    g_emummc = 1; assert(whyNot(base) == "emummc"); g_emummc = 0;
    int entry = 0;
    const std::string e = prepareTrial(entry);
    std::printf("try: '%s' entry %d (want %s)\n", e.c_str(), entry, argv[1]);
    assert(e.empty() && entry == std::atoi(argv[1]));
    assert(hashOfFile(kPackage) == base && hashOfFile(kBackup) == base && hashOfFile(kTrial) == kWanted && readStage() == Stage::Trial);
    assert(prepareTrial(entry).empty()); // twice
    std::string ipl0, ipl1; assert(readFile(kIpl, ipl0));
    const std::string meso = hashOfFile("sd/atmosphere/mesosphere.bin"), kept = "sd/" + keptPath();
    g_locked = kPackage; // as on the console: nobody writes, renames or deletes it
    fs::copy_file(kTrial, "sd/t"); { std::fstream f(kTrial, std::ios::in | std::ios::out | std::ios::binary); f.seekp(5000000); f.put(1); }
    assert(keepModule() == "read" && readFile(kIpl, ipl1) && ipl1 == ipl0 && !isKept()); // damaged since: refused
    fs::remove(kTrial); fs::rename("sd/t", kTrial);
    g_locked = kIpl; assert(keepModule() == "write" && readFile(kIpl, ipl1) && ipl1 == ipl0 && !isKept()); g_locked = kPackage;
    { std::string e2 = keepModule(); std::printf("keep: '%s'\n", e2.c_str()); assert(e2.empty()); }
    assert(isKept() && hashOfFile(kPackage) == base && hashOfFile(kBackup) == base && hashOfFile(kept) == kWanted);
    assert(hashOfFile("sd/atmosphere/mesosphere.bin") == meso && readStage() == Stage::Passed && whyNot(base).empty());
    assert(readFile(kIpl, ipl1) && ipl1.size() == ipl0.size() + keptPath().size() - 19);
    { std::string undo = ipl1; undo.replace(undo.find(keptPath()), keptPath().size(), "atmosphere/package3"); assert(undo == ipl0); }
    assert(keepModule().empty());
    fs::remove(kIpl); healIpl(); assert(readFile(kIpl, ipl1) && ipl1 == ipl0 && !isKept());
    assert(keepModule().empty() && isKept());
    std::ofstream(kPackage, std::ios::binary) << "x"; assert(prepareTrial(entry) == "base");
    for (auto& x : fs::recursive_directory_iterator("sd")) assert(x.path().extension() != ".nuevo");
    std::puts("steps OK");
}
C
g++ -std=gnu++20 -g -w -fsanitize=address,undefined -DNDEBUG_OFF -Iprojects/common/include -I"$out" "$out/main.cpp" -o "$out/t" -lcrypto
n=0
for base in "$@"; do
  base=$(realpath "$base"); n=$((n + 1))
  ( cd "$out"; rm -rf sd; mkdir -p sd/atmosphere sd/bootloader/ini sd/switch/OmniLaunch/usbmodule
    cp "$ipl" sd/bootloader/hekate_ipl.ini; cp "$base" sd/atmosphere/package3; echo old > sd/atmosphere/mesosphere.bin
    printf '[LineageOS]\nl4t=1\nid=SWANDR\n; x\n' > sd/bootloader/ini/android.ini
    want=2; [ $n -gt 1 ] && { printf '[PRISMA SIN USB (RESPALDO)]\r\npkg3=a\r\n' > sd/bootloader/ini/prisma-pruebas.ini; want=3; }
    cp "$OLDPWD"/romfs/usbmodule/* sd/switch/OmniLaunch/usbmodule/; ./t $want )
done
