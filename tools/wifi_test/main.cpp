// The real Wi-Fi screen on the PC, with a fake console. See test.sh.
#include "fake.hpp"
#include "draw.hpp"
#include "core/WifiControl.hpp"
#include "core/WifiNifm.hpp"
#include <cassert>
#include <cstring>
#include <mutex>
#include <sstream>

// ---- The console: networks around, networks saved, and what it answers.
struct Air { std::string ssid, key; int rssi, bars; u8 auth, cipher, ok; int refuse = 0; bool silent = false; int channel = 0; };
static std::recursive_mutex g_lock;
static std::vector<Air> g_air;
static std::vector<NifmSfNetworkProfileData> g_kept;
static Uuid g_now{};
static bool g_radio = true, g_text = false, g_blind = false; // g_text: keys as text; g_blind: keys cannot be read
static int g_scanFail = 0, g_admin = 0;
static std::string g_log;
#define LOCK std::lock_guard<std::recursive_mutex> lk(g_lock)

extern "C" void svcSleepThread(s64 ns) { std::this_thread::sleep_for(std::chrono::nanoseconds(ns / 50)); }
static bool eq(const Uuid& a, const Uuid& b) { return !std::memcmp(&a, &b, 16); }
static NifmSfNetworkProfileData* kept(const Uuid& id) { for (auto& k : g_kept) if (eq(k.uuid, id)) return &k; return nullptr; }
static std::string ssidOf(const NifmSfNetworkProfileData& p) { return {p.wireless_setting_data.ssid, p.wireless_setting_data.ssid_len}; }
static std::string keyOf(const NifmSfNetworkProfileData& p) { const auto& k = p.wireless_setting_data.passphrase; return g_text ? std::string(reinterpret_cast<const char*>(k)) : std::string(reinterpret_cast<const char*>(k) + 1, k[0]); }
static Uuid save(NifmSfNetworkProfileData p) { static u8 n = 1; if (eq(p.uuid, Uuid{})) { p.uuid.uuid[0] = n++; g_kept.push_back(p); return p.uuid; } *kept(p.uuid) = p; return p.uuid; }
static void own(const std::string& s, const std::string& key, u8 auth = 6, u8 cipher = 4) {
    NifmSfNetworkProfileData p{}; p.unk_x112 = p.unk_x113 = 1; auto& w = p.wireless_setting_data; w.ssid_len = s.size(); std::memcpy(w.ssid, s.data(), s.size());
    w.unk_x22 = auth; w.unk_x23 = cipher; if (!key.empty()) { if (!g_text) w.passphrase[0] = key.size(); std::memcpy(w.passphrase + !g_text, key.data(), key.size()); } save(p); }
static const NifmSfNetworkProfileData* named(const std::string& s) { for (auto& k : g_kept) if (ssidOf(k) == s) return &k; return nullptr; }

namespace wifi::nifm {
Result radioOn(bool& on) { LOCK; on = g_radio; return 0; }
Result turnRadioOn() { LOCK; g_radio = true; return 0; }
Result scan(const std::function<bool()>& stop) { for (int i = 0; i < 45 && !stop(); ++i) svcSleepThread(100000000); LOCK; return g_scanFail ? 0x1906e : 0; }
Result seen(std::vector<u8>& b, int& n) { LOCK; b.assign(kSeen * 256, 0); n = g_scanFail ? 0 : g_air.size(); for (int i = 0; i < n; ++i) { u8* e = b.data() + i * kSeen; const Air& a = g_air[i]; e[0] = a.ssid.size(); std::memcpy(e + 1, a.ssid.data(), a.ssid.size()); const s32 r = a.rssi; std::memcpy(e + 0x28, &r, 4); e[0x2C] = a.bars; e[0x2E] = a.channel; e[0x30] = a.auth; e[0x31] = e[0x32] = a.cipher; e[0x33] = a.ok; } return 0; }
Result kept(std::vector<u8>& b, int& n) { LOCK; b.assign(kKept * 64, 0); n = g_kept.size(); for (int i = 0; i < n; ++i) { u8* e = b.data() + i * kKept; const auto& p = g_kept[i]; std::memcpy(e, &p.uuid, 16); e[0x50] = p.unk_x112; e[0x51] = p.unk_x113; std::memcpy(e + 0x52, &p.wireless_setting_data, 0x21); e[0x73] = p.wireless_setting_data.unk_x22; e[0x74] = p.wireless_setting_data.unk_x23; } return 0; }
Result currentProfile(NifmSfNetworkProfileData& o) { LOCK; auto* k = ::kept(g_now); if (!k) return 0xd46e; o = *k; return 0; }
Result profile(const Uuid& id, NifmSfNetworkProfileData& o) { LOCK; auto* k = ::kept(id); if (!k) return 0x1; o = *k; if (g_blind) std::memset(o.wireless_setting_data.passphrase, 0, 0x41); return 0; }
Result setProfile(const NifmSfNetworkProfileData& p, Uuid& id) { LOCK; id = save(p); return 0; }
Result accessPoint(u8 (&e)[kSeen]) { LOCK; std::memset(e, 0, kSeen); auto* k = ::kept(g_now); for (auto& a : g_air) if (k && a.ssid == ssidOf(*k)) { e[0] = a.ssid.size(); std::memcpy(e + 1, a.ssid.data(), a.ssid.size()); const s32 r = a.rssi; std::memcpy(e + 0x28, &r, 4); e[0x2C] = a.bars; e[0x2E] = a.channel; e[0x30] = a.auth; e[0x31] = a.cipher; e[0x33] = 1; return 0; } return 1; }
Result addresses(NifmIpAddressSetting& ip, NifmDnsSetting& dns) { LOCK; auto* k = ::kept(g_now); ip = k->ip_setting_data.ip_address_setting; dns = k->ip_setting_data.dns_setting; if (ip.is_automatic || !ip.current_addr.addr[0]) { ip.current_addr = {{192, 168, 1, 35}}; ip.subnet_mask = {{255, 255, 255, 0}}; ip.gateway = {{192, 168, 1, 1}}; } if (dns.is_automatic || !dns.primary_dns_server.addr[0]) { dns.primary_dns_server = {{8, 8, 8, 8}}; dns.secondary_dns_server = {{1, 1, 1, 1}}; } return 0; }
Result online(bool& y) { y = true; return 0; } std::string macAddress() { return "98:B6:E9:12:34:56"; }
Result removeProfile(const Uuid& id) { LOCK; std::erase_if(g_kept, [&](auto& k) { return eq(k.uuid, id); }); return 0; }
static Uuid g_want{}, g_before{}; static int g_ticks = 0; static Result g_why = 0;
Result Request::begin(const Uuid& id) { close(); LOCK; g_want = id; g_before = g_now; g_ticks = 0; g_why = 0; m_request.session = 1; return 0; }
Result Request::state(u32& out) {
    LOCK; const int i = g_ticks++; if (i == 0) { out = 1; g_why = MAKERESULT(110, 311); return 0; } out = 2; if (i < 20) return 0;
    auto* k = ::kept(g_want); const Air* a = nullptr; for (auto& x : g_air) if (k && x.ssid == ssidOf(*k) && (!a || x.rssi > a->rssi)) a = &x;
    if (a && a->silent) return 0;
    const int why = !a ? 1100 : a->key != keyOf(*k) ? 2003 : a->refuse; if (why) { out = 1; g_why = MAKERESULT(110, why); return 0; } g_now = g_want; out = 3; return 0; }
Result Request::result() { LOCK; return g_why; }
void Request::cancel() {}
void Request::close() { m_request = {}; }
}

namespace nat { const std::vector<Server>& servers() { static std::vector<Server> s; return s; } Result probe(const std::vector<Server>&, std::uint32_t, const std::function<bool()>&) { svcSleepThread(4'000'000'000LL); return {Kind::Moderate, "187.190.12.34"}; } }

// ---- The screen.
static cards::CardsHomeActivity h;
static std::string out;
static void frame() { h.m_time += 1 / 60.f; h.updateWifi(1 / 60.f); nxui::Renderer r; r.c = scratch(); h.drawWifi(r); }
static void run(float s) { for (int i = 0; i < static_cast<int>(s * 60); ++i) { frame(); h.m_waitRelease = false; } }
/// Until the worker has finished.
static void idle(int ms = 6000);
static void shot(const char* n) { cairo_surface_t* s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1280, 720); nxui::Renderer r; r.c = cairo_create(s); cairo_set_source_rgb(r.c, 0.2, 0.22, 0.32); cairo_paint(r.c); h.drawWifi(r); cairo_surface_write_to_png(s, (out + "/" + n + ".png").c_str()); }
static void press(nxui::Button b) { nxui::Input i; i.down = static_cast<uint64_t>(b); h.m_waitRelease = false; h.handleWifiInput(i); run(0.05f); }
static void type(const std::string& s) { h.m_text->active = false; auto f = h.typed; h.typed = {}; f(s); run(0.05f); }
static void finger(float x, float y, int phase) { nxui::Input i; i.x = x; i.y = y; i.pressed = phase == 0; i.touching = phase < 2; i.up = phase == 2; h.m_waitRelease = false; h.handleWifiInput(i); frame(); }
static std::string names() { LOCK; std::string s; for (auto& k : g_kept) s += ssidOf(k) + "|"; return s; }
static void pass(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
static void idle(int ms) { pass(15); for (int i = 0; i < ms / 10; ++i) { pass(10); run(0.02f); } run(0.5f); }
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s (saved %s; top: %s)\n", __LINE__, #c, names().c_str(), g_top.c_str()); std::fflush(stdout); std::_Exit(1); } } while (0)
static std::string tr(const char* k) { return nxui::I18n::instance().tr(std::string("cards.wifi_") + k); }

int main(int c, char** v) {
    using B = nxui::Button;
    out = v[1];
    if (c > 2) { // the console's own list
        std::ifstream f(v[2]); std::string l; std::vector<u8> b; int n = 0; bool in = false;
        while (std::getline(f, l)) { if (l.rfind("GetScanData", 0) == 0) { if (in) break; in = true; continue; } if (!in || l.rfind("  #", 0)) continue;
            std::string x = l.substr(6, 13 * 9); std::string d; for (char ch : x) if (ch != ' ') d += ch; for (int i = 0; i < 52; ++i) b.push_back(std::stoi(d.substr(i * 2, 2), nullptr, 16)); ++n; }
        for (auto& w : wifi::readSeen(b.data(), b.size(), n)) std::printf("  %-28s %d dBm bars=%d lock=%d ok=%d\n", w.name.c_str(), w.rssi, w.bars, w.locked, w.supported);
    }
    const std::string hidden(9, '\0');
    g_air = {{"Casa", "clave-casa", -51, 3, 6, 4, 1}, {"Casa", "clave-casa", -80, 1, 6, 4, 1}, {"Vecino 5G", "otra-clave", -60, 3, 6, 4, 1}, {"Plaza Abierta", "", -66, 2, 1, 1, 1},
             {hidden, "", -50, 3, 6, 4, 1}, {"", "", -50, 3, 6, 4, 1}, {"Oficina", "x", -70, 2, 5, 4, 1}, {"Solo WPA3", "x", -71, 2, 7, 4, 0}, {"Café \xff", "cafe-12345", -75, 1, 4, 3, 1},
             {"Abuela", "nueva-clave", -77, 1, 6, 4, 1}, {"Una red con nombre de treinta y", "k", -88, 0, 6, 4, 1}};
    g_air[0].channel = 44; g_air[1].channel = 6; g_air[2].channel = 149; g_air[3].channel = 1; own("Casa", "clave-casa"); own("Abuela", "vieja-clave"); g_now = named("Casa")->uuid;

    std::printf("1. search\n");
    h.openWifi(true); run(0.4f); shot("1-searching"); CHECK(g_top == tr("searching")); idle(300); shot("2-list"); CHECK(g_top == tr("hint"));
    press(B::A); run(.1f); shot("20-details-in"); run(.3f); shot("21-details-measuring"); idle(400); shot("22-details"); press(B::B); run(.4f); CHECK(g_top == tr("hint")); press(B::X); run(.3f); press(B::B); run(.4f);
    press(B::DDown); press(B::DDown); press(B::X); press(B::DUp); press(B::X); run(.4f); shot("16-options"); press(B::B); CHECK(names() == "Casa|Abuela|"); press(B::DUp);
    std::printf("2. a short password is not sent; a wrong one is not left saved\n");
    press(B::DDown); press(B::DDown); press(B::A); CHECK(h.m_text->active); type("corta"); CHECK(g_top == tr("short")); CHECK(names() == "Casa|Abuela|");
    press(B::A); type("equivocada"); run(0.3f); shot("3-connecting"); idle(300); shot("4-wrong"); CHECK(names() == "Casa|Abuela|"); CHECK(eq(g_now, named("Casa")->uuid));
    std::printf("3. the right one\n");
    press(B::A); CHECK(h.m_text->active && h.initial == "equivocada"); type("otra-clave"); idle(300); shot("5-connected"); CHECK(names() == "Casa|Abuela|Vecino 5G|"); CHECK(eq(g_now, named("Vecino 5G")->uuid)); CHECK(h.m_audio.last == Sfx::ConfirmPositive);
    { const auto* p = named("Vecino 5G"); CHECK(p->unk_x112 == 1 && p->unk_x114 == 1 && p->ip_setting_data.ip_address_setting.is_automatic == 1 && p->ip_setting_data.mtu == 1400 && !std::strcmp(p->network_name, "Vecino 5G")); }
    std::printf("4. saved with an old password: asks, and a bad one leaves the old\n");
    h.closeWifi(); run(0.5f); CHECK(!h.m_wifi); h.openWifi(false); idle(300); press(B::DDown); press(B::DDown); press(B::A); idle(300); shot("6-old-password"); press(B::A); CHECK(h.m_text->active); type("mala-mala"); idle(300); CHECK(keyOf(*named("Abuela")) == "vieja-clave");
    press(B::A); type("nueva-clave"); idle(300); CHECK(keyOf(*named("Abuela")) == "nueva-clave" && eq(g_now, named("Abuela")->uuid)); CHECK(g_kept.size() == 3);
    std::printf("5. an open one that asks to sign in stays saved and offers Nintendo's screen\n");
    g_air[3].refuse = 3400; h.closeWifi(); run(0.5f); h.openWifi(false); idle(300); for (int i = 0; i < 3; ++i) press(B::DDown); press(B::A); idle(300); shot("7-portal"); CHECK(named("Plaza Abierta")); press(B::A); CHECK(h.nintendo == 0 && h.wifiOpen()); h.closeWifi(); run(0.5f);
    std::printf("6. cancelled and closed half way: nothing is left\n");
    removeProfile: { LOCK; std::erase_if(g_kept, [](auto& k) { return ssidOf(k) == "Vecino 5G" || ssidOf(k) == "Plaza Abierta"; }); g_now = named("Casa")->uuid; }
    h.openWifi(false); idle(300); press(B::DDown); press(B::DDown); press(B::A); type("otra-clave"); pass(10); press(B::B); idle(200); CHECK(names() == "Casa|Abuela|");
    press(B::A); CHECK(h.m_text->active); type("otra-clave"); pass(10); h.closeWifi(); run(0.5f); pass(200); CHECK(names() == "Casa|Abuela|" && !h.m_wifi);
    std::printf("7. the network does not answer\n");
    g_air[2].silent = true; h.openWifi(false); idle(300); press(B::DDown); press(B::DDown); press(B::A); type("otra-clave"); idle(1600); shot("8-timeout"); CHECK(names() == "Casa|Abuela|"); press(B::B); g_air[2].silent = false;
    std::printf("8. a console that writes keys as text, readable or not\n");
    h.closeWifi(); run(0.5f); g_text = true; g_kept.clear(); own("Casa", "clave-casa"); g_now = named("Casa")->uuid;
    for (const bool blind : {false, true}) { g_blind = blind; h.openWifi(false); idle(300); press(B::DDown); press(B::A); type("otra-clave"); idle(500); CHECK(named("Vecino 5G") && keyOf(*named("Vecino 5G")) == "otra-clave"); h.closeWifi(); run(0.5f); g_kept.pop_back(); g_now = named("Casa")->uuid; CHECK(names() == "Casa|"); }
    std::printf("9. not supported; held, it stops at the last one; a finger moves the list\n");
    h.openWifi(false); idle(300); nxui::Input hold; hold.held = true; hold.down = static_cast<uint64_t>(B::DDown); for (int i = 0; i < 30; ++i) h.handleWifiInput(hold); run(1.f); shot("9-end"); press(B::A); CHECK(g_top == tr("unsupported"));
    press(B::DUp); for (int i = 0; i < 30; ++i) press(B::DUp); shot("10-buttons"); press(B::Y); run(0.2f); finger(400, 450, 0); for (int y = 440; y > 100; y -= 20) finger(400, y, 1); finger(400, 100, 2); CHECK(!h.m_text->active); for (int y = 200; y < 700; y += 20) finger(400, y, y == 200 ? 0 : 1); finger(400, 700, 2); run(1.f); shot("11-dragged"); CHECK(h.wifiOpen());
    finger(400, 200, 0); finger(400, 200, 2); run(0.1f); press(B::B);
    { const auto keep = g_kept; const auto was = g_now; for (int i = 0; i < 30; ++i) press(B::DUp); press(B::DDown); const auto had = g_kept.size(); press(B::X); idle(400); CHECK(g_kept.size() == had); press(B::DDown); press(B::DDown); press(B::A); run(.4f); shot("17a-remove-asks"); press(B::DUp); press(B::A); idle(300); CHECK(g_kept.size() == had - 1); CHECK(g_top == tr("removed")); shot("17-removed"); g_kept = keep; g_now = was; }
    h.closeWifi(true); run(0.5f); CHECK(!h.m_wifi);
    std::printf("10. off, and on again; nothing around; a failed search\n");
    g_radio = false; h.openWifi(true); idle(200); shot("12-off"); press(B::A); idle(500); CHECK(g_radio && g_top == tr("hint")); h.closeWifi(true); run(0.5f); CHECK(h.settings == 1);
    const auto air = g_air; g_air.clear(); h.openWifi(false); idle(300); shot("13-none"); g_scanFail = 1; press(B::A); idle(300); shot("14-failed"); g_scanFail = 0; g_air = air; press(B::A); idle(300); h.closeWifi(); run(0.5f);
    std::printf("12. how a network is set: by hand, wrong, saved, and what does not connect\n");
    g_text = g_blind = false; g_kept.clear(); own("Casa", "clave-casa"); g_kept.back().ip_setting_data.ip_address_setting.is_automatic = g_kept.back().ip_setting_data.dns_setting.is_automatic = 1; g_kept.back().ip_setting_data.mtu = 1400; g_kept.back().unk_x114 = 1; g_now = named("Casa")->uuid;
    h.openWifi(false); idle(300); press(B::A); idle(400); press(B::A); idle(200); run(.4f); shot("23-settings");
    const auto down = [&](int n) { for (int i = 0; i < n; ++i) press(B::DDown); };
    press(B::A); down(1); press(B::A); run(.3f); shot("24-settings-manual"); down(1); press(B::A); CHECK(h.initial == "192.168.1.35"); type("192.168.1.999"); CHECK(g_top == tr("bad_ip")); press(B::A); type("192.168.7.50"); press(B::X); CHECK(g_top == tr("bad_gateway")); press(B::A); type("192.168.1.50");
    down(3); press(B::A); down(2); press(B::A); type("1.0.0.1"); down(1); press(B::A); down(1); press(B::A); type("proxy.casa.mx"); down(1); press(B::A); type("99999"); CHECK(g_top == tr("bad_port")); press(B::A); type("3128"); down(1); press(B::A); down(1); press(B::A); type("pepe"); down(1); press(B::A); type("secreta"); down(1); press(B::A); type("1500"); run(.5f); shot("25-settings-end");
    press(B::B); run(.4f); shot("26-unsaved"); press(B::A); run(.2f); idle(400); shot("27-saved"); CHECK(g_top == tr("settings_saved"));
    { const auto& p = *named("Casa"); const auto& d = p.ip_setting_data; CHECK(keyOf(p) == "clave-casa" && p.unk_x114 == 0 && !d.ip_address_setting.is_automatic && d.ip_address_setting.current_addr.addr[3] == 50 && d.ip_address_setting.gateway.addr[3] == 1 && !d.dns_setting.is_automatic && d.dns_setting.primary_dns_server.addr[0] == 8 && d.dns_setting.secondary_dns_server.addr[3] == 1 && d.proxy_setting.enabled && d.proxy_setting.port == 3128 && !std::strcmp(d.proxy_setting.server, "proxy.casa.mx") && d.proxy_setting.auto_auth_enabled && !std::strcmp(d.proxy_setting.user, "pepe") && !std::strcmp(d.proxy_setting.password, "secreta") && d.mtu == 1500); }
    g_air[0].refuse = g_air[1].refuse = 3300; run(.5f); for (int i = 0; i < 9; ++i) press(B::DUp); press(B::A); idle(200); press(B::X); idle(400); shot("28-does-not-connect"); g_air[0].refuse = g_air[1].refuse = 0; press(B::DDown); press(B::A); idle(400); CHECK(named("Casa")->ip_setting_data.ip_address_setting.is_automatic && !named("Casa")->ip_setting_data.proxy_setting.enabled && keyOf(*named("Casa")) == "clave-casa");
    g_blind = true; run(.3f); for (int i = 0; i < 9; ++i) press(B::DUp); press(B::A); idle(200); press(B::A); press(B::X); idle(300); CHECK(keyOf(*named("Casa")) == "clave-casa" && named("Casa")->unk_x114 == 0); shot("29-not-saved"); g_blind = false; press(B::B);
    std::printf("13. the page with a finger: a flick goes on, stops at the end; a tap flips\n");
    { finger(600, 560, 0); for (int y = 540; y > 300; y -= 30) finger(600, y, 1); finger(600, 300, 2); shot("30-flick"); run(1.5f); shot("31-flick-end"); }
    h.closeWifi(); run(0.5f);
    { // 4.2: the router's other band
        const auto net = [](const char* n, int ch) { wifi::Network w; w.ssid = w.name = n; w.channel = ch; w.on24 = ch < 15; w.on5 = ch > 14; w.supported = true; return w; };
        const std::vector<wifi::Network> v{net("Casa", 6), net("Casa_5G", 44), net("INFINITUM12_2.4", 1), net("INFINITUM12_5", 36), net("Totalplay-2.4G-1a", 11), net("Totalplay-5G-1a", 149), net("Casa 2", 48), net("5G", 40), net("Vecino", 6)};
        const auto of = [&](int i, bool five) { return wifi::otherBand(v, v[i], five); };
        CHECK(of(0, true) == 1 && of(1, false) == 0 && of(2, true) == 3 && of(3, false) == 2 && of(4, true) == 5 && of(5, false) == 4);
        CHECK(of(7, true) == -1 && of(8, true) == -1 && of(6, false) == -1); }
    { using wifi::Ip; Ip x; CHECK(wifi::readIp("10.0.0.1", x) && x == (Ip{10, 0, 0, 1}) && !wifi::readIp("10.0.0", x) && !wifi::readIp("10.0.0.1.", x) && !wifi::readIp("10..0.1", x) && !wifi::readIp("", x) && !wifi::readIp("1.2.3.4a", x)); CHECK(wifi::validMask({255, 255, 254, 0}) && !wifi::validMask({255, 0, 255, 0}) && !wifi::validMask({0, 0, 0, 0})); }
    std::printf("11. passwords\n");
    CHECK(wifi::validPassword(std::string(63, 'a')) && wifi::validPassword(std::string(64, 'f')) && !wifi::validPassword(std::string(64, 'z')) && !wifi::validPassword("1234567") && !wifi::validPassword(""));
    pass(100); std::printf("ALL OK\n"); std::fflush(stdout); std::_Exit(0);
}
