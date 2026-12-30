// The steps of core/Xenosphere on a folder that stands for the SD card.
#include "core/Xenosphere.hpp"
#include <switchu/hekate_entries.hpp>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
namespace fs = std::filesystem;
static int g_bad = 0;
#define CHECK(x) do { if (!(x)) { ++g_bad; std::cout << "!! line " << __LINE__ << ": " #x "\n"; } } while (0)
static std::string text(const std::string& p) { std::ifstream f(p, std::ios::binary); return {std::istreambuf_iterator<char>(f), {}}; }
static void put(const std::string& p, const std::string& s) { fs::create_directories(fs::path(p).parent_path()); std::ofstream(p, std::ios::binary) << s; }
static std::string g_files, g_card;
static const std::string kHead = "[config]\r\nautoboot=1\r\nautoboot_list=0\r\nbootwait=3\r\n\r\n";
static void card(const std::string& ipl, const std::string& package) {
    fs::remove_all(g_card);
    put(g_card + "/bootloader/hekate_ipl.ini", ipl);
    put(g_card + "/bootloader/ini/android.ini", "[LineageOS]\nl4t=1\nid=SWANDR\n");
    fs::create_directories(g_card + "/atmosphere");
    fs::copy_file(g_files + "/" + package, g_card + "/atmosphere/package3");
}
static std::string fresh(const std::string& v) { fs::copy_file(g_files + "/xeno-" + v, g_card + "/new", fs::copy_options::overwrite_existing); return g_card + "/new"; }
static std::string bootsWith(bool emummc) { // what Hekate would start
    switchu::hekate_entries::Usual u; std::vector<std::string> b;
    return switchu::hekate_entries::entryInUse(text(g_card + "/bootloader/hekate_ipl.ini"), emummc, u, b) ? u.path : "?";
}
int main(int, char** argv) {
    g_files = argv[1]; g_card = argv[2];
    const std::string ipl = g_card + "/bootloader/hekate_ipl.ini", ini = g_card + "/bootloader/ini/zz-prisma-vita.ini";
    const std::string kUsual = kHead + "[CFW]\r\nfss0=atmosphere/package3\r\nkip1patch=nosigchk\r\nid=CFW\r\nicon=bootloader/res/a.bmp\r\n{---}\r\n";
    int entry = 0;

    for (const auto& f : fs::directory_iterator(g_files)) { // each version there is, from start to end
        const std::string v = f.path().filename().string();
        if (v.rfind("xeno-", 0) != 0) continue;
        const std::string ver = v.substr(5);
        std::cout << "== " << ver << "\n";
        xeno::Console c; c.known = true;
        std::sscanf(ver.c_str(), "%d.%d.%d", &c.atmosphere.major, &c.atmosphere.minor, &c.atmosphere.micro);
        c.firmware = {20, 1, 0};
        card(kUsual, "off-" + ver);
        auto s = xeno::look(c, g_card);
        CHECK(!s.ready && s.why.empty() && !s.trying && !s.failed);
        CHECK(xeno::prepareAgain(c, entry, g_card) == "missing");
        CHECK(xeno::keep(c, g_card) == "wrong"); // never without a trial
        CHECK(xeno::prepare(c, fresh(ver), entry, g_card).empty() && entry == 2);
        CHECK(text(ipl) == kUsual);              // nothing usual has changed
        s = xeno::look(c, g_card);               // an ordinary start instead: the trial did not get here
        CHECK(s.failed && !s.tried);
        CHECK(!xeno::look(c, g_card).failed);    // said once
        CHECK(xeno::prepareAgain(c, entry, g_card).empty());
        auto trial = c; trial.usb3 = !c.usb3;
        s = xeno::look(trial, g_card);
        CHECK(s.trying && s.tried && !s.ready && s.why.empty());
        s = xeno::look(c, g_card);               // "Later", and another day
        CHECK(!s.trying && s.tried && !s.failed);
        CHECK(xeno::keep(c, g_card).empty());
        CHECK(bootsWith(false).rfind("atmosphere/package3-prisma-vita-", 0) == 0);
        CHECK(xeno::hashOfFile(g_card + "/" + bootsWith(false)) == xeno::buildFor(c.atmosphere)->package);
        CHECK(xeno::hashOfFile(g_card + "/atmosphere/package3") == xeno::buildFor(c.atmosphere)->official);
        s = xeno::look(c, g_card);
        CHECK(s.ready && s.ours && !s.undone);
        CHECK(text(ini).find("[ATMOSPHERE ORIGINAL (RESPALDO)]\r\nfss0=atmosphere/package3\r\n") == 0 && text(ini).find("PRISMA PS VITA") == std::string::npos);
        CHECK(xeno::remove(c, g_card).empty() && text(ipl) == kUsual && !fs::exists(ini)); // as before, to the letter
        s = xeno::look(c, g_card);
        CHECK(!s.ready && !s.ours);
        // Put by hand by somebody.
        card(kUsual, v);
        s = xeno::look(c, g_card);
        CHECK(s.ready && !s.ours);
        CHECK(xeno::look(c, g_card).ready); // from what was noted
    }

    std::cout << "== cases\n";
    xeno::Console c; c.known = true; c.atmosphere = {1, 12, 2}; c.firmware = {22, 5, 0};
    // Atmosphère updated on a computer after keeping it.
    const auto kept = [&](const std::string& with, xeno::Console& who) {
        card(with, "off-1.12.2");
        CHECK(xeno::prepare(who, fresh("1.12.2"), entry, g_card).empty());
        auto t = who; t.usb3 = !who.usb3;
        CHECK(xeno::look(t, g_card).trying);
        CHECK(xeno::keep(who, g_card).empty());
        CHECK(xeno::look(who, g_card).ours);
    };
    kept(kUsual, c);
    fs::remove(g_card + "/atmosphere/package3"); fs::copy_file(g_files + "/off-1.12.1", g_card + "/atmosphere/package3");
    fs::last_write_time(g_card + "/atmosphere/package3", fs::file_time_type::clock::now() - std::chrono::hours(500));
    auto s = xeno::look(c, g_card);
    CHECK(s.undone && !s.ready && text(ipl) == kUsual);
    CHECK(!xeno::look(c, g_card).undone);
    // The power goes while hekate_ipl.ini is replaced.
    kept(kUsual, c);
    fs::remove(ipl);
    s = xeno::look(c, g_card);
    CHECK(text(ipl) == kUsual && !s.ready);
    // USB 3.0 on already.
    auto fast = c; fast.usb3 = true;
    kept(kUsual, fast);
    // emuMMC, waiting in Hekate's menu, among others.
    const std::string many = "[config]\nautoboot=0\nautoboot_list=0\n\n[CFW (emuMMC)]\nemummcforce=1\nfss0=atmosphere/package3\nusb3force=0\n\n[CFW (sysMMC)]\nemummc_force_disable=1\npkg3=atmosphere/package3\n\n"
                             "[Stock SysMMC]\nfss0=atmosphere/package3\nstock=1\nemummc_force_disable=1\n";
    auto emu = c; emu.emummc = true;
    card(many, "off-1.12.2");
    CHECK(xeno::prepare(emu, fresh("1.12.2"), entry, g_card).empty());
    CHECK(text(ini).find("[PRISMA PS VITA]\r\nemummcforce=1\r\nfss0=atmosphere/package3-prisma-vita-") == 0);
    CHECK(text(ini).find("usb3force=1") != std::string::npos && text(ini).find("usb3force=0") > text(ini).find("RESPALDO"));
    kept(many, emu);
    { std::string t = text(ipl); CHECK(t.find("[CFW (sysMMC)]\nemummc_force_disable=1\npkg3=atmosphere/package3\n") != std::string::npos); }
    CHECK(!xeno::look(c, g_card).ready); // the console's own memory starts as always
    kept(many, c);
    CHECK(text(ini).find("emummc_force_disable=1") != std::string::npos);
    // What is refused.
    const auto why = [&](const std::string& with, const char* file = "off-1.12.2") { card(with, file); return xeno::look(c, g_card).why; };
    CHECK(why(kUsual).empty());
    CHECK(why(kHead + "[CFW]\nfss0=/atmosphere/package3\n").empty());
    CHECK(why(kHead + "[CFW]\npkg3=atmosphere/package3\nkip1=atmosphere/kips/hoc.kip\n") == "hekate");
    CHECK(why(kHead + "[CFW]\npkg3=atmosphere/package3\nkernel=atmosphere/mesosphere.bin\n") == "hekate");
    CHECK(why(kHead + "[F]\npayload=bootloader/payloads/fusee.bin\n") == "hekate");
    CHECK(why("[config]\nautoboot=1\nautoboot_list=1\n[CFW]\npkg3=atmosphere/package3\n") == "hekate");
    CHECK(why("[config]\nautoboot=0\nautoboot_list=0\n[A]\npkg3=atmosphere/package3\n[B]\npkg3=atmosphere/package3\n") == "hekate");
    CHECK(why("[config]\nautoboot=3\nautoboot_list=0\n[A]\npkg3=atmosphere/package3\n[B]\npkg3=atmosphere/package3\n[C]\npkg3=atmosphere/package3\n").empty());
    CHECK(why("") == "hekate");
    CHECK(why(kUsual, "off-1.12.1") == "changed"); // half an update
    { auto x = c; x.firmware = {23, 6, 0}; CHECK(xeno::look(x, g_card).why == "firmware"); }
    { auto x = c; x.atmosphere = {1, 12, 3}; CHECK(xeno::look(x, g_card).why == "version"); }
    { auto x = c; x.known = false; CHECK(xeno::look(x, g_card).why == "read"); }
    card(kUsual, "off-1.12.2");
    CHECK(xeno::prepare(c, fresh("1.12.1"), entry, g_card) == "wrong" && text(ipl) == kUsual && !fs::exists(ini));
    { std::string bad = text(g_files + "/xeno-1.12.2"); bad[5000000] ^= 1; put(g_card + "/new", bad); }
    CHECK(xeno::prepare(c, g_card + "/new", entry, g_card) == "wrong");
    CHECK(xeno::prepare(c, fresh("1.12.2"), entry, g_card).empty());
    { std::fstream f(g_card + "/atmosphere/package3-prisma-vita-42e2a87d", std::ios::in | std::ios::out | std::ios::binary); f.seekp(5000000); f.put(1); }
    { auto t = c; t.usb3 = true; CHECK(xeno::look(t, g_card).trying); }
    CHECK(xeno::keep(c, g_card) == "wrong" && text(ipl) == kUsual); // damaged since
    if (argv[3]) { // the owner's: with the USB module, from a file of its own
        card(kHead + "[CFW]\r\npkg3=atmosphere/package3-prisma-65304258\r\n", "xeno-1.12.2");
        fs::copy_file(argv[3], g_card + "/atmosphere/package3-prisma-65304258");
        s = xeno::look(c, g_card);
        CHECK(s.ready && !s.ours && xeno::remove(c, g_card).empty() && bootsWith(false) == "atmosphere/package3-prisma-65304258");
    }
    for (auto& x : fs::recursive_directory_iterator(g_card)) CHECK(x.path().extension() != ".nuevo");
    std::cout << (g_bad ? "FAILED\n" : "xenosphere OK\n");
    return g_bad ? 1 : 0;
}
