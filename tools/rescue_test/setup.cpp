// core/HekateSetup on a new folder that plays the card.   setup <new folder> <projects/rescue/out>
#include "core/HekateSetup.hpp"
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
namespace fs = std::filesystem;
static int bad = 0;
#define OK(x) do { if (!(x)) { printf("!! line %d: %s\n", __LINE__, #x); bad = 1; } } while (0)
static std::string R;
static void put(const std::string& p, const std::string& t) { fs::create_directories(fs::path(R + p).parent_path()); std::ofstream(R + p, std::ios::binary) << t; }
static std::string get(const std::string& p) { std::ifstream f(R + p, std::ios::binary); return {std::istreambuf_iterator<char>(f), {}}; }
using S = hekset::Direct::State;
int main(int, char** a) {
    R = std::string(a[1]) + "/";
    const std::string kIpl = "bootloader/hekate_ipl.ini";
    std::string hekate(0x1000, 'x'); hekate.replace(0x118, 4, "ICTC");
    for (const char* n : {"prisma-off.bin", "prisma-on.bin"}) { std::ifstream f(std::string(a[2]) + "/" + n, std::ios::binary); put(std::string("switch/OmniLaunch/bin/") + n, {std::istreambuf_iterator<char>(f), {}}); }
    OK(hekset::placeEntries(R, true) == "hekate"); OK(!fs::exists(R + "bootloader"));
    const std::string three = "[config]\r\nautoboot=0\r\nautoboot_list=0\r\nbootwait=3\r\n\r\n{--- CFW ---}\r\n[CFW (EMUMMC)]\r\npkg3=atmosphere/package3\r\nkip1=atmosphere/kips/*\r\nemummcforce=1\r\n\r\n[CFW (SYSNAND)]\r\nfss0=atmosphere/package3\r\nemummc_force_disable=1\r\n\r\n[Stock]\r\npkg3=atmosphere/package3\r\nstock=1\r\nemummc_force_disable=1\r\n";
    put(kIpl, three); put("bootloader/update.bin", hekate);
    OK(hekset::placeEntries(R, true).empty());
    OK(get("bootloader/prisma/prisma-off.bin") == get("switch/OmniLaunch/bin/prisma-off.bin"));
    OK(get(hekset::kIni) == "[CFW sin Prisma HOME]\r\npayload=bootloader/prisma/prisma-off.bin\r\n\r\n[Volver a Prisma HOME]\r\npayload=bootloader/prisma/prisma-on.bin\r\n");
    OK(get(kIpl) == three);
    // A broken update never replaces the good program.
    const std::string good = get("switch/OmniLaunch/bin/prisma-on.bin");
    put("switch/OmniLaunch/bin/prisma-on.bin", good.substr(0, good.size() / 2)); OK(hekset::placeEntries(R, true) == "files"); OK(get("bootloader/prisma/prisma-on.bin") == good);
    put("switch/OmniLaunch/bin/prisma-on.bin", good);
    put("bootloader/ini/zzzz.ini", "[x]\n"); OK(hekset::placeEntries(R, true) == "order"); fs::remove(R + "bootloader/ini/zzzz.ini");
    // Straight in, SysNAND: only one byte changes.
    auto d = hekset::look(R, false); OK(d.state == S::Waiting && d.entry == "CFW (SYSNAND)" && !d.back);
    OK(hekset::setDirect(R, false, true).empty());
    std::string want = three; want[want.find("autoboot=0") + 9] = '2'; OK(get(kIpl) == want); OK(get(kIpl + ".prisma-directo-respaldo") == three);
    OK(hekset::look(R, false).state == S::On); OK(hekset::setDirect(R, false, true).empty()); OK(get(kIpl) == want);
    OK(hekset::setDirect(R, false, false).empty()); OK(get(kIpl) == three); OK(hekset::look(R, false).back);
    put(kIpl, three); OK(hekset::look(R, true).entry == "CFW (EMUMMC)");
    // As it was, although it cannot be told which: two alike, and one of bootloader/ini.
    const std::string twins = "[config]\nautoboot=2\nautoboot_list=1\n[A]\npkg3=a\n[B]\npkg3=b\n";
    put("bootloader/ini/aaa.ini", "[C]\npkg3=c\n[D]\npkg3=d\n"); // 2 is D, not one of ours
    put(kIpl, twins); OK(hekset::setDirect(R, false, false).empty()); OK(get(kIpl) == "[config]\nautoboot=0\nautoboot_list=0\n[A]\npkg3=a\n[B]\npkg3=b\n");
    d = hekset::look(R, false); OK(d.state == S::Waiting && d.entry.empty() && d.back); OK(hekset::setDirect(R, false, true).empty()); OK(get(kIpl) == twins);
    fs::remove(R + "bootloader/ini/aaa.ini");
    // Not certain: nothing changes.
    fs::remove(R + "config/OmniLaunch/hekate_direct.ini");
    for (const std::string& t : {std::string("[config]\nautoboot=0\n[A]\npkg3=a\n[B]\npkg3=b\n"), std::string("[config]\nautoboot=0\n[Stock]\npkg3=a\nstock=1\n[Android]\nl4t=1\n"), std::string("[A]\npkg3=a\n"),
                                 std::string("[config]\nautoboot=0\nautoboot=0\n[A]\npkg3=a\n"), std::string("[config]\nautoboot=0\n"), std::string()}) {
        put(kIpl, t); OK(hekset::setDirect(R, false, true) == "hekate"); OK(get(kIpl) == t); OK(hekset::look(R, false).entry.empty());
    }
    // No key at all; Fusee's payload; an entry with no emuMMC word when emuMMC is on or off.
    put(kIpl, "[config]\nbootwait=1\n[Fusee]\npayload=bootloader/payloads/fusee.bin\n"); OK(hekset::look(R, false).entry == "Fusee");
    put("emuMMC/emummc.ini", "[emummc]\nenabled=1\nsector=0x2\n"); OK(hekset::look(R, false).entry.empty()); OK(hekset::look(R, true).entry == "Fusee");
    OK(hekset::setDirect(R, true, true).empty()); OK(get(kIpl) == "[config]\nautoboot=1\nbootwait=1\n[Fusee]\npayload=bootloader/payloads/fusee.bin\n");
    OK(hekset::withAutoboot("[config]", 1, 0) == "[config]\nautoboot=1\n");
    // The power went while it was being replaced.
    fs::rename(R + kIpl, R + kIpl + ".nuevo"); hekset::look(R, true); OK(get(kIpl) == get(kIpl + ".prisma-directo-respaldo") && !get(kIpl).empty());
    // 5.5.2: the owner's second console. No entry of its own, Atmosphere from Payloads, and
    // Auto Boot on "Volver a Prisma HOME": Hekate opened it for ever.
    fs::remove_all(R + "bootloader/ini"); fs::remove(R + "config/OmniLaunch/hekate_direct.ini"); fs::remove(R + "emuMMC/emummc.ini");
    const std::string bare = "[config]\nautoboot=0\nautoboot_list=0\nbootwait=3\n";
    const auto booted = [&](int n, int l) { std::string s = bare; s[s.find("autoboot=") + 9] = char('0' + n); s[s.find("autoboot_list=") + 14] = char('0' + l); return s; };
    put(kIpl, bare); put("bootloader/payloads/Lockpick_RCM.bin", "x");
    OK(hekset::placeEntries(R, true).empty()); OK(get(hekset::kIni).find("[Prisma HOME]") == std::string::npos); OK(hekset::look(R, false).entry.empty());
    put("bootloader/ini/android.ini", "[config]\nx=1\n[Android]\nl4t=1\n"); put("bootloader/ini/._android.ini", "[no]\n");
    put(kIpl, booted(3, 1)); // 1 Android, 2 without, 3 back
    OK(hekset::look(R, false).state == S::Waiting); OK(hekset::stopLoop(R)); OK(get(kIpl) == bare); OK(!hekset::stopLoop(R));
    put(kIpl, booted(2, 1)); OK(hekset::stopLoop(R)); OK(get(kIpl) == bare);
    put(kIpl, booted(1, 1)); OK(!hekset::stopLoop(R)); OK(get(kIpl) == booted(1, 1)); OK(hekset::look(R, false).state == S::On); // somebody's own choice
    put(kIpl, booted(3, 1)); put("bootloader/payloads/fusee.bin", "f"); OK(hekset::stopLoop(R)); OK(hekset::placeEntries(R, true).empty());
    OK(get(hekset::kIni).ends_with("prisma-on.bin\r\n\r\n[Prisma HOME]\r\npayload=bootloader/payloads/fusee.bin\r\n"));
    d = hekset::look(R, false); OK(d.state == S::Waiting && d.entry == "fusee.bin"); OK(hekset::setDirect(R, false, true).empty()); OK(get(kIpl) == booted(4, 1));
    OK(hekset::look(R, false).state == S::On); OK(!hekset::stopLoop(R)); OK(hekset::placeEntries(R, true).empty()); OK(get(kIpl) == booted(4, 1));
    OK(hekset::setDirect(R, false, false).empty()); OK(get(kIpl) == bare); OK(hekset::setDirect(R, false, true).empty()); OK(get(kIpl) == booted(4, 1));
    // From a loop straight to a good one; what was kept from before is not put back if it goes round.
    put(kIpl, booted(3, 1)); OK(hekset::setDirect(R, false, true).empty()); OK(get(kIpl) == booted(4, 1));
    put(kIpl, bare); put("config/OmniLaunch/hekate_direct.ini", booted(3, 1)); OK(!hekset::look(R, false).back); OK(hekset::setDirect(R, false, true).empty()); OK(get(kIpl) == booted(4, 1));
    // Two fusees, the other mode, or a real entry in hekate_ipl.ini: not ours to guess.
    put(kIpl, bare); OK(hekset::look(R, true).entry.empty()); put("bootloader/payloads/Fusee-old.bin", "f"); fs::remove(R + "config/OmniLaunch/hekate_direct.ini");
    OK(hekset::look(R, false).entry.empty()); OK(hekset::setDirect(R, false, true) == "hekate"); fs::remove(R + "bootloader/payloads/Fusee-old.bin");
    put(kIpl, three); OK(hekset::placeEntries(R, true).empty()); OK(get(hekset::kIni).find("[Prisma HOME]") == std::string::npos); OK(hekset::look(R, false).entry == "CFW (SYSNAND)");
    printf("setup: %s\n", bad ? "FAILED" : "ok");
    return bad;
}
