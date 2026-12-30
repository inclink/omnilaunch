// The way through the PS Vita setup, screen by screen: what is asked, and in what order things are done.
#include <atomic>
#include "cards/CardsHomeActivity.hpp"
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
namespace fs = std::filesystem;
Log g_log;
static xeno::Status g_status; static std::string g_prepare, g_keep; static bool g_have = false; static int g_bad = 0;
namespace xeno {
const Build* buildFor(const syscheck::Version&) { static const Build b{{1, 12, 2}, "t", "o", "p"}; return &b; }
std::string url(const Build&) { return "u"; }
Status look(const Console&, const std::string&) { g_log.add("look"); return g_status; }
std::string prepare(const Console&, const std::string& fresh, int& e, const std::string&) { if (fresh.empty() && !g_have) return "missing"; g_log.add("make trial"); e = 2; return g_prepare; }
void forgetTrial(const std::string&) { g_log.add("forget"); }
std::string keep(const Console&, const std::string&) { g_log.add("keep"); return g_keep; }
std::string remove(const Console&, const std::string&) { return {}; }
}
using cards::CardsHomeActivity;
static void vista(bool there) { fs::remove_all("sdmc:"); fs::create_directories("sdmc:/switch/vista"); if (there) std::ofstream("sdmc:/switch/vista/vista.nro") << 1; }
static void state() { fs::create_directories("sdmc:/config/OmniLaunch/xenosphere"); std::ofstream("sdmc:/config/OmniLaunch/xenosphere/state.txt") << 1; }
static void start() { g_log.all.clear(); g_status = {}; g_prepare.clear(); g_keep.clear(); g_have = false; }
static void frames(CardsHomeActivity& h, int n = 6) { while (n--) h.pollVitaSetup(); }
static void arrives(CardsHomeActivity& h) { std::ofstream("sdmc:/switch/vista/vista.nro") << 1; h.vistaArrived(true, h.fetched); }
static int asks() { return static_cast<int>(std::count_if(g_log.all.begin(), g_log.all.end(), [](auto& s) { return s.rfind("ask: ", 0) == 0; })); }
static bool said(const std::string& what) { return std::any_of(g_log.all.begin(), g_log.all.end(), [&](auto& s) { return s.find(what) != std::string::npos; }); }
static int place(const std::string& what) { const auto i = std::find_if(g_log.all.begin(), g_log.all.end(), [&](auto& s) { return s.find(what) != std::string::npos; }); return i == g_log.all.end() ? -1 : static_cast<int>(i - g_log.all.begin()); }
#define CHECK(x) do { if (!(x)) { ++g_bad; std::printf("!! %s:%d %s\n", name, __LINE__, #x); for (auto& s : g_log.all) std::printf("     %s\n", s.c_str()); } } while (0)

int main() {
    const char* name;
    { name = "nothing there"; start(); vista(false); CardsHomeActivity h; frames(h);
      CHECK(asks() == 1 && h.m_userSelect->buttons.size() == 2 && h.m_userSelect->at == 1);
      CHECK(h.m_userSelect->body.find("restart once") != std::string::npos && h.m_userSelect->body.find("56 MB") != std::string::npos && h.m_userSelect->body.find("Xenosphere") == std::string::npos);
      std::puts(h.m_userSelect->body.c_str());
      h.m_userSelect->press(1); frames(h); CHECK(said("fetch Vista") && !said("REBOOT") && !said("make trial"));
      arrives(h); frames(h); CHECK(asks() == 1 && place("download xeno") > place("fetch Vista") && place("REBOOT") > place("make trial") && said("hekate entry") && !said("LAUNCH")); }
    { name = "after the trial"; start(); vista(true); state(); g_status.trying = g_status.tried = true; CardsHomeActivity h; h.m_core.c.cards.vitaSaid = 1; frames(h);
      CHECK(said("keep") && asks() == 1 && h.m_userSelect->title == "PS Vita is ready" && h.m_userSelect->buttons.size() == 1);
      CHECK(h.m_userSelect->body.find("Before updating Atmosphere") != std::string::npos && h.m_userSelect->body.find("Xenosphere") == std::string::npos);
      h.m_userSelect->press(0); frames(h); CHECK(asks() == 1 && h.m_vitaReady && !said("REBOOT")); }
    { name = "it did not start"; start(); vista(true); state(); g_status.failed = true; CardsHomeActivity h; h.m_core.c.cards.vitaSaid = 1; frames(h);
      CHECK(asks() == 1 && !said("keep") && h.m_userSelect->title == "PS Vita could not be prepared"); }
    { name = "keeping fails"; start(); vista(true); state(); g_status.trying = true; g_keep = "write"; CardsHomeActivity h; frames(h);
      CHECK(asks() == 1 && h.m_userSelect->title == "PS Vita could not be prepared" && !h.m_vitaReady); }
    { name = "only Vista missing"; start(); vista(false); g_status.ready = true; CardsHomeActivity h; h.askVitaSetup(7); frames(h);
      CHECK(asks() == 1 && h.m_userSelect->body.find("does not restart") != std::string::npos && h.m_userSelect->body.find("hold the power") == std::string::npos);
      h.m_userSelect->press(1); arrives(h); frames(h); CHECK(said("LAUNCH") && !said("REBOOT") && !said("make trial")); }
    { name = "the owner's: all there"; start(); vista(true); g_status.ready = true; CardsHomeActivity h; frames(h); CHECK(g_log.all.empty());
      h.askVitaSetup(7); frames(h); CHECK(asks() == 0 && said("LAUNCH") && h.m_vitaReady); }
    { name = "only Xenosphere missing"; start(); vista(true); CardsHomeActivity h; h.m_core.l.game = 5; h.askVitaSetup(7); frames(h);
      CHECK(asks() == 1 && h.m_userSelect->body.find("game will be closed") != std::string::npos && h.m_userSelect->body.find("~2 MB") != std::string::npos);
      h.m_userSelect->press(1); frames(h); CHECK(!said("fetch") && said("REBOOT")); }
    { name = "tried with 5.0 and left for later"; start(); vista(true); state(); g_status.tried = true; g_have = true; CardsHomeActivity h; h.m_core.c.cards.vitaSaid = 1; frames(h);
      CHECK(asks() == 0 && !said("keep")); h.askVitaSetup(7); frames(h); CHECK(asks() == 1); h.m_userSelect->press(1); frames(h); CHECK(said("REBOOT") && !said("download xeno") && !said("keep")); }
    { name = "later"; start(); vista(false); CardsHomeActivity h; frames(h); h.m_userSelect->press(0); frames(h); CHECK(asks() == 1 && !said("fetch") && !said("make trial")); }
    { name = "offline"; start(); vista(false); CardsHomeActivity h; h.m_core.n.on = false; frames(h); h.m_userSelect->press(1); frames(h); CHECK(said("No internet") && !said("fetch") && !said("make trial")); }
    { name = "a copy in progress"; start(); vista(false); CardsHomeActivity h; h.copying = true; frames(h); h.m_userSelect->press(1); frames(h); CHECK(said("copy is in progress") && !said("fetch")); }
    { name = "Vista does not come"; start(); vista(false); CardsHomeActivity h; frames(h); h.m_userSelect->press(1); h.vistaArrived(false, 0); frames(h); CHECK(!said("make trial") && !said("REBOOT") && !h.m_vitaThenTry); }
    { name = "Xenosphere does not come"; start(); vista(false); CardsHomeActivity h; h.m_core.n.works = false; frames(h); h.m_userSelect->press(1); arrives(h); frames(h); CHECK(asks() == 2 && !said("REBOOT") && said("forget")); }
    { name = "it cannot be done here"; start(); vista(false); g_status.why = "changed"; CardsHomeActivity h; frames(h); CHECK(asks() == 1 && h.m_userSelect->buttons.size() == 1 && !said("fetch")); }
    fs::remove_all("sdmc:");
    std::puts(g_bad ? "FAILED" : "vita setup: all well");
    return g_bad ? 1 : 0;
}
