#include "core/WifiControl.hpp"
#include "core/DebugLog.hpp"
#include "core/WifiNifm.hpp"
#include "services/NetRuntime.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace wifi {

namespace {

enum : std::uint8_t { kOpen = 1, kWpa = 4, kWpa2 = 6 };
enum : std::uint8_t { kNoCipher = 1, kTkip = 3, kAes = 4 };
constexpr int kConnectMs = 45000;
constexpr int kStepMs = 100;

void pause(int ms) { svcSleepThread(static_cast<s64>(ms) * 1'000'000LL); }

bool same(const Uuid& a, const Uuid& b) { return std::memcmp(&a, &b, sizeof(Uuid)) == 0; }

/// Not optimised away, unlike a memset of something about to go.
void wipe(void* p, std::size_t n) {
    volatile std::uint8_t* b = static_cast<std::uint8_t*>(p);
    while (n--)
        *b++ = 0;
}
void wipe(std::string& s) {
    wipe(s.data(), s.size());
    s.clear();
}

std::size_t lengthOf(const std::uint8_t* p, std::size_t max) {
    std::size_t n = 0;
    while (n < max && p[n])
        ++n;
    return n;
}

/// A name may be any 32 bytes; what is not UTF-8 is drawn as "?".
std::string drawable(const std::string& s) {
    std::string out;
    for (std::size_t i = 0; i < s.size();) {
        const auto c = static_cast<unsigned char>(s[i]);
        const std::size_t n = c < 0x80 ? 1 : c >= 0xC2 && c < 0xE0 ? 2 : c >= 0xE0 && c < 0xF0 ? 3 : c >= 0xF0 && c < 0xF5 ? 4 : 0;
        bool ok = n > 0 && i + n <= s.size() && c >= 0x20 && c != 0x7F;
        for (std::size_t k = 1; ok && k < n; ++k)
            ok = (static_cast<unsigned char>(s[i + k]) & 0xC0) == 0x80;
        out += ok ? s.substr(i, n) : "?";
        i += ok ? n : 1;
    }
    return out;
}

struct Kept {
    Uuid id{};
    std::string ssid;
    std::uint8_t auth = 0, cipher = 0;
};

std::vector<Kept> readKept() {
    std::vector<std::uint8_t> b;
    int count = 0;
    const Result rc = nifm::kept(b, count);
    if (R_FAILED(rc))
        DebugLog::log("[wifi] saved networks rc=0x%x", rc);
    std::vector<Kept> out;
    const int n = std::min(count, static_cast<int>(b.size() / nifm::kKept));
    for (int i = 0; i < n; ++i) {
        const std::uint8_t* e = b.data() + static_cast<std::size_t>(i) * nifm::kKept;
        const std::size_t len = std::min<std::size_t>(e[0x52], 32);
        if (e[0x51] != 1 || len == 0) // 1: wireless
            continue;
        Kept k;
        std::memcpy(&k.id, e, sizeof(k.id));
        k.ssid.assign(reinterpret_cast<const char*>(e + 0x53), len);
        k.auth = e[0x73];
        k.cipher = e[0x74];
        out.push_back(std::move(k));
    }
    return out;
}

/// The name of the network in use, or nothing.
std::string currentSsid(Uuid* id = nullptr) {
    NifmSfNetworkProfileData p{};
    std::string out;
    if (R_SUCCEEDED(nifm::currentProfile(p)) && p.unk_x113 == 1) {
        out.assign(p.wireless_setting_data.ssid, std::min<std::size_t>(p.wireless_setting_data.ssid_len, 32));
        if (id)
            *id = p.uuid;
    }
    wipe(&p, sizeof(p));
    return out;
}

/// What is saved and what is in use, over what was found.
void mark(std::vector<Network>& list) {
    const auto saved = readKept();
    const std::string here = currentSsid();
    for (auto& n : list) {
        n.saved = false;
        for (const auto& k : saved)
            if (k.ssid == n.ssid && (k.auth == kOpen) == !n.locked) {
                n.saved = true;
                n.id = k.id;
                break;
            }
        n.current = !here.empty() && n.ssid == here;
    }
    std::stable_sort(list.begin(), list.end(), [](const Network& a, const Network& b) {
        if (a.current != b.current) return a.current;
        if (a.saved != b.saved) return a.saved;
        if (a.supported != b.supported) return a.supported;
        return a.rssi > b.rssi;
    });
}

void putKey(std::uint8_t (&key)[0x41], const std::string& password, KeyForm form) {
    std::memset(key, 0, sizeof(key));
    const std::size_t n = std::min<std::size_t>(password.size(), 64);
    if (form == KeyForm::Counted)
        key[0] = static_cast<std::uint8_t>(n);
    std::memcpy(key + (form == KeyForm::Counted ? 1 : 0), password.data(), n);
}

/// How this console writes them, from one that it already has.
KeyForm learnKeyForm() {
    KeyForm form = KeyForm::Unknown;
    for (const auto& k : readKept()) {
        if (k.auth == kOpen)
            continue;
        NifmSfNetworkProfileData p{};
        const Result rc = nifm::profile(k.id, p);
        if (R_SUCCEEDED(rc))
            form = keyForm(p.wireless_setting_data.passphrase);
        wipe(&p, sizeof(p));
        if (form != KeyForm::Unknown)
            break;
    }
    DebugLog::log("[wifi] key form %d", static_cast<int>(form));
    return form;
}

NifmSfNetworkProfileData fresh(const Network& n) {
    NifmSfNetworkProfileData p{};
    p.ip_setting_data.ip_address_setting.is_automatic = 1;
    p.ip_setting_data.dns_setting.is_automatic = 1;
    p.ip_setting_data.mtu = 1400;
    const std::string name = n.name.substr(0, sizeof(p.network_name) - 1);
    std::memcpy(p.network_name, name.data(), name.size());
    p.unk_x112 = 1; // saved by the user
    p.unk_x113 = 1; // wireless
    p.unk_x114 = 1; // connects by itself
    p.unk_x115 = 1; // large downloads allowed: as the ones made by the console
    p.wireless_setting_data.ssid_len = static_cast<std::uint8_t>(n.ssid.size());
    std::memcpy(p.wireless_setting_data.ssid, n.ssid.data(), std::min<std::size_t>(n.ssid.size(), 32));
    return p;
}

struct Attempt {
    bool ok = false, cancelled = false;
    Failure failure = Failure::Other;
    Result rc = 0;
};

/// Asks for a saved network and waits for the console's answer.
Attempt reach(nifm::Request& req, const Uuid& id, const std::function<bool()>& stop) {
    Attempt a;
    a.rc = req.begin(id);
    if (R_FAILED(a.rc)) {
        DebugLog::log("[wifi] request rc=0x%x", a.rc);
        return a;
    }
    u32 last = 99;
    for (int ms = 0; ms < kConnectMs; ms += kStepMs) {
        if (stop()) {
            a.cancelled = true;
            break;
        }
        u32 st = 0;
        if (a.rc = req.state(st); R_FAILED(a.rc)) {
            DebugLog::log("[wifi] state rc=0x%x", a.rc);
            return a;
        }
        if (st != last)
            DebugLog::log("[wifi] state %u at %d ms", st, ms);
        last = st;
        if (st == NifmRequestState_Available) {
            // Accepted: is it this one, and not the one it had?
            for (int i = 0; i < 40 && !stop(); ++i) {
                Uuid in{};
                if (!currentSsid(&in).empty() && same(in, id)) {
                    a.ok = true;
                    a.failure = Failure::None;
                    DebugLog::log("[wifi] connected after %d ms", ms + i * kStepMs);
                    return a;
                }
                pause(kStepMs);
            }
            a.cancelled = stop();
            DebugLog::log("[wifi] accepted, but on another network");
            return a;
        }
        if (st != NifmRequestState_OnHold && st != NifmRequestState_Unknown4) {
            const Result why = req.result();
            // It may not have begun yet.
            if (!(R_VALUE(why) == MAKERESULT(110, 311) && ms < 1000) && !(R_SUCCEEDED(why) && ms < 1000)) {
                a.rc = why;
                a.failure = failureOf(why);
                DebugLog::log("[wifi] refused: %s (0x%x) after %d ms", codeOf(why).c_str(), why, ms);
                return a;
            }
        }
        pause(kStepMs);
    }
    if (!a.cancelled) {
        a.rc = req.result();
        a.failure = Failure::TimeOut;
        DebugLog::log("[wifi] no answer: state %u, %s", last, codeOf(a.rc).c_str());
    }
    req.cancel();
    return a;
}

/// It got as far as the network itself: what is saved is good.
bool passwordWorked(const Attempt& a) {
    return a.ok || a.failure == Failure::Portal || a.failure == Failure::NoInternet;
}

Ip fromNifm(const NifmIpV4Address& a) { return {a.addr[0], a.addr[1], a.addr[2], a.addr[3]}; }
void toNifm(NifmIpV4Address& to, const Ip& ip) { std::memcpy(to.addr, ip.data(), 4); }

template <std::size_t N> void putText(char (&to)[N], const std::string& s) {
    std::memset(to, 0, N);
    std::memcpy(to, s.data(), std::min(s.size(), N - 1));
}
template <std::size_t N> std::string getText(const char (&from)[N]) {
    return std::string(from, lengthOf(reinterpret_cast<const std::uint8_t*>(from), N));
}

Settings settingsOf(const NifmSfNetworkProfileData& p) {
    const auto& d = p.ip_setting_data;
    Settings s;
    s.joins = p.unk_x114 != 0;
    s.autoIp = d.ip_address_setting.is_automatic != 0;
    s.ip = fromNifm(d.ip_address_setting.current_addr);
    if (!s.autoIp) s.mask = fromNifm(d.ip_address_setting.subnet_mask);
    s.gateway = fromNifm(d.ip_address_setting.gateway);
    s.autoDns = d.dns_setting.is_automatic != 0;
    s.dns1 = fromNifm(d.dns_setting.primary_dns_server);
    s.dns2 = fromNifm(d.dns_setting.secondary_dns_server);
    s.proxy = d.proxy_setting.enabled != 0;
    s.server = getText(d.proxy_setting.server);
    if (d.proxy_setting.port != 0) s.port = d.proxy_setting.port;
    s.login = d.proxy_setting.auto_auth_enabled != 0;
    s.user = getText(d.proxy_setting.user);
    s.password = getText(d.proxy_setting.password);
    s.mtu = d.mtu;
    return s;
}

void apply(const Settings& s, NifmSfNetworkProfileData& p) {
    auto& d = p.ip_setting_data;
    p.unk_x114 = s.joins ? 1 : 0;
    d.ip_address_setting = {};
    d.ip_address_setting.is_automatic = s.autoIp ? 1 : 0;
    if (!s.autoIp) {
        toNifm(d.ip_address_setting.current_addr, s.ip);
        toNifm(d.ip_address_setting.subnet_mask, s.mask);
        toNifm(d.ip_address_setting.gateway, s.gateway);
    }
    d.dns_setting = {};
    d.dns_setting.is_automatic = s.autoDns ? 1 : 0;
    if (!s.autoDns) {
        toNifm(d.dns_setting.primary_dns_server, s.dns1);
        toNifm(d.dns_setting.secondary_dns_server, s.dns2);
    }
    // Off, it stays written down: to turn it on again without typing it.
    d.proxy_setting.enabled = s.proxy ? 1 : 0;
    d.proxy_setting.port = static_cast<u16>(s.port);
    putText(d.proxy_setting.server, s.server);
    d.proxy_setting.auto_auth_enabled = s.login ? 1 : 0;
    putText(d.proxy_setting.user, s.user);
    putText(d.proxy_setting.password, s.password);
    d.mtu = static_cast<u16>(s.mtu);
}

} // namespace

bool readIp(const std::string& text, Ip& out) {
    int part = 0, value = -1;
    for (std::size_t i = 0; i <= text.size(); ++i) {
        const char c = i < text.size() ? text[i] : '.';
        if (c >= '0' && c <= '9') {
            value = (value < 0 ? 0 : value * 10) + (c - '0');
            if (value > 255) return false;
        } else if (c == '.' && value >= 0 && part < 4) {
            out[static_cast<std::size_t>(part++)] = static_cast<std::uint8_t>(value);
            value = -1;
        } else {
            return false;
        }
    }
    return part == 4;
}

std::string ipText(const Ip& ip) {
    char b[24];
    std::snprintf(b, sizeof(b), "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
    return b;
}

bool validMask(const Ip& m) {
    const std::uint32_t v = static_cast<std::uint32_t>(m[0]) << 24 | static_cast<std::uint32_t>(m[1]) << 16 |
                            static_cast<std::uint32_t>(m[2]) << 8 | m[3];
    return v != 0 && v != 0xFFFFFFFFu && (~v & (~v + 1u)) == 0; // ones and then zeros
}

Wrong check(const Settings& s) {
    const auto host = [](const Ip& a) { return a[0] >= 1 && a[0] <= 223 && a[0] != 127; };
    if (!s.autoIp) {
        if (!host(s.ip)) return Wrong::Ip;
        if (!validMask(s.mask)) return Wrong::Mask;
        if (!host(s.gateway) || s.gateway == s.ip) return Wrong::Gateway;
        for (std::size_t i = 0; i < 4; ++i) // on the same street
            if ((s.gateway[i] & s.mask[i]) != (s.ip[i] & s.mask[i])) return Wrong::Gateway;
    }
    if (!s.autoDns && !host(s.dns1)) return Wrong::Dns;
    if (s.proxy && s.server.empty()) return Wrong::Server;
    return Wrong::No;
}

KeyForm keyForm(const std::uint8_t (&key)[0x41]) {
    if (key[0] >= 8 && key[0] <= 64 && lengthOf(key + 1, 64) == key[0])
        return KeyForm::Counted;
    const std::size_t n = lengthOf(key, sizeof(key));
    if (n >= 8 && n <= 64 && std::all_of(key, key + n, [](std::uint8_t c) { return c >= 0x20; }))
        return KeyForm::Text;
    return KeyForm::Unknown;
}

bool validPassword(const std::string& p) {
    if (p.size() == 64)
        return std::all_of(p.begin(), p.end(), [](unsigned char c) {
            return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
        });
    return p.size() >= 8 && p.size() <= 63;
}

// Nintendo's own error numbers: 2110 and the rest of the result. 2003, 2004
// and 22xx are the router refusing it, nearly always for the password; 3400 is
// a network with a page to sign in; from 3000 on it already had the network.
Failure failureOf(Result rc) {
    if (R_MODULE(rc) != 110)
        return Failure::Other;
    const int d = R_DESCRIPTION(rc);
    if (d == 3400)
        return Failure::Portal;
    if (d == 2003 || d == 2004 || (d >= 2200 && d < 2300))
        return Failure::Password;
    return d >= 3000 && d < 4000 ? Failure::NoInternet : Failure::Other;
}

std::string codeOf(Result rc) {
    if (R_SUCCEEDED(rc))
        return {};
    char b[32];
    std::snprintf(b, sizeof(b), "%04u-%04u", 2000u + static_cast<unsigned>(R_MODULE(rc)),
                  static_cast<unsigned>(R_DESCRIPTION(rc)));
    return b;
}

namespace {
// Its name without what says the band.
std::string plainName(const std::string& ssid) {
    std::string out, word;
    const auto isBand = [](std::string w) {
        for (const char* unit : {"ghz", "g"})
            if (const std::size_t n = std::strlen(unit); w.size() > n && w.compare(w.size() - n, n, unit) == 0) {
                w.resize(w.size() - n);
                break;
            }
        return w == "5" || w == "5.0" || w == "2.4" || w == "24";
    };
    for (std::size_t i = 0; i <= ssid.size(); ++i) {
        const char c = i < ssid.size() ? ssid[i] : ' ';
        if (c != ' ' && c != '-' && c != '_') {
            word += static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
            continue;
        }
        if (!word.empty() && !isBand(word)) out += (out.empty() ? "" : " ") + word;
        word.clear();
    }
    return out;
}
} // namespace

int otherBand(const std::vector<Network>& all, const Network& n, bool five) {
    const std::string plain = plainName(n.ssid);
    int best = -1;
    for (std::size_t i = 0; i < all.size() && !plain.empty(); ++i) {
        const Network& o = all[i];
        if (o.ssid == n.ssid || !o.supported || !(five ? o.on5 : o.on24) || (five ? o.on24 : o.on5) || plainName(o.ssid) != plain) continue;
        if (best < 0 || (o.saved && !all[static_cast<std::size_t>(best)].saved)) best = static_cast<int>(i);
    }
    return best;
}

// 0x00 length of the name, 0x01 name (32), 0x21 address of the router, 0x28
// signal in dBm, 0x2C bars, 0x2E channel, 0x30 security, 0x31 and 0x32
// ciphers, 0x33 the console can use it (wifi_probe2.txt, firmware 22.5.0).
std::vector<Network> readSeen(const std::uint8_t* data, std::size_t size, int count) {
    std::vector<Network> out;
    const std::size_t n = std::min(size / nifm::kSeen, static_cast<std::size_t>(std::max(count, 0)));
    for (std::size_t i = 0; i < n; ++i) {
        const std::uint8_t* e = data + i * nifm::kSeen;
        const std::size_t len = e[0];
        // A hidden one sends no name, or only zeros.
        if (len == 0 || len > 32 || std::all_of(e + 1, e + 1 + len, [](std::uint8_t c) { return c == 0; }))
            continue;
        Network w;
        w.ssid.assign(reinterpret_cast<const char*>(e + 1), len);
        w.name = drawable(w.ssid);
        std::int32_t rssi = 0;
        std::memcpy(&rssi, e + 0x28, sizeof(rssi));
        w.rssi = rssi;
        w.bars = std::min<int>(e[0x2C], 3);
        std::uint16_t channel = 0;
        std::memcpy(&channel, e + 0x2E, sizeof(channel));
        w.channel = channel <= 196 ? channel : 0;
        w.on24 = w.channel >= 1 && w.channel <= 14;
        w.on5 = w.channel > 14;
        w.auth = e[0x30];
        w.cipher = e[0x31];
        const bool open = w.auth == kOpen && w.cipher == kNoCipher;
        w.locked = !open;
        w.supported = e[0x33] != 0 &&
                      (open || ((w.auth == kWpa || w.auth == kWpa2) && (w.cipher == kTkip || w.cipher == kAes)));
        const auto it = std::find_if(out.begin(), out.end(), [&](const Network& o) { return o.ssid == w.ssid && o.locked == w.locked; });
        if (it != out.end()) { // one name may be on both bands
            w.on24 = it->on24 = w.on24 || it->on24;
            w.on5 = it->on5 = w.on5 || it->on5;
        }
        if (it == out.end())
            out.push_back(std::move(w));
        else if ((w.supported && !it->supported) || (w.supported == it->supported && w.rssi > it->rssi))
            *it = std::move(w);
    }
    return out;
}

struct Control::Shared {
    mutable std::mutex lock;
    Snapshot snap;
    std::atomic<bool> gone{false};
    std::atomic<bool> inspecting{false};
    std::atomic<int> turn{0};       ///< a cancelled job sees that it is no longer its turn
    nifm::Request held;             ///< the network stays asked for while the screen is open
};

Control::Control(Run run) : m_run(std::move(run)), m_shared(std::make_shared<Shared>()) {}

Control::~Control() { m_shared->gone = true; }

Snapshot Control::now() const {
    std::lock_guard<std::mutex> g(m_shared->lock);
    return m_shared->snap;
}

void Control::cancel() { ++m_shared->turn; }

bool Control::start(Busy what, std::function<void(Shared&, const std::function<bool()>&)> work) {
    {
        std::lock_guard<std::mutex> g(m_shared->lock);
        if (m_shared->snap.busy != Busy::No)
            return false;
        m_shared->snap.busy = what;
    }
    const int turn = m_shared->turn;
    const bool ok = m_run([s = m_shared, turn, work = std::move(work)]() {
        try {
            work(*s, [&s, turn]() { return s->gone || s->turn != turn; });
        } catch (...) {
            DebugLog::log("[wifi] stopped by an error");
        }
        std::lock_guard<std::mutex> g(s->lock);
        s->snap.busy = Busy::No;
    });
    if (!ok) {
        std::lock_guard<std::mutex> g(m_shared->lock);
        m_shared->snap.busy = Busy::No;
    }
    return ok;
}

bool Control::search(bool turnOn) {
    return start(Busy::Searching, [turnOn](Shared& s, const std::function<bool()>& stop) {
        if (turnOn)
            nifm::turnRadioOn();
        bool radio = true;
        Result rc = nifm::radioOn(radio);
        for (int i = 0; turnOn && R_SUCCEEDED(rc) && !radio && i < 20 && !stop(); ++i) {
            pause(kStepMs);
            rc = nifm::radioOn(radio);
        }
        std::vector<Network> found;
        if (radio || R_FAILED(rc)) {
            // Just turned on, the first look may come back empty.
            for (int i = 0; i < (turnOn ? 3 : 1) && found.empty() && !stop(); ++i) {
                if (turnOn)
                    pause(800);
                std::vector<std::uint8_t> b;
                int count = 0;
                rc = nifm::scan(stop);
                const Result read = stop() ? 0 : nifm::seen(b, count);
                if (R_SUCCEEDED(rc))
                    rc = read;
                found = readSeen(b.data(), b.size(), count);
                DebugLog::log("[wifi] search rc=0x%x: %d seen, %d with a name", rc, count, static_cast<int>(found.size()));
            }
            if (stop())
                return;
            mark(found);
        }
        std::lock_guard<std::mutex> g(s.lock);
        s.snap.radio = radio;
        s.snap.searched = true;
        s.snap.searchFailed = radio && R_FAILED(rc) && found.empty();
        if (!s.snap.searchFailed) // what was there is better than nothing
            s.snap.networks = std::move(found);
        ++s.snap.listId;
    });
}

bool Control::remove(const Network& n) {
    if (!n.saved)
        return false;
    return start(Busy::Removing, [n](Shared& s, const std::function<bool()>&) {
        s.held.close(); // nobody keeps asking for it
        const Result rc = nifm::removeProfile(n.id);
        DebugLog::log("[wifi] removed rc=0x%x", rc);
        std::vector<Network> list;
        {
            std::lock_guard<std::mutex> g(s.lock);
            list = s.snap.networks;
        }
        mark(list);
        std::lock_guard<std::mutex> g(s.lock);
        s.snap.networks = std::move(list);
        s.snap.failure = R_SUCCEEDED(rc) ? Failure::None : Failure::Save;
        ++s.snap.listId;
        ++s.snap.removedId;
    });
}

bool Control::read(const Network& n) {
    if (!n.saved)
        return false;
    return start(Busy::Reading, [n](Shared& s, const std::function<bool()>&) {
        NifmSfNetworkProfileData p{};
        const Result rc = nifm::profile(n.id, p);
        Settings got = settingsOf(p);
        wipe(&p, sizeof(p));
        if (R_FAILED(rc)) DebugLog::log("[wifi] settings rc=0x%x", rc);
        std::lock_guard<std::mutex> g(s.lock);
        s.snap.settings = std::move(got);
        s.snap.settingsOk = R_SUCCEEDED(rc);
        ++s.snap.settingsId;
    });
}

bool Control::configure(const Network& n, const Settings& want) {
    if (!n.saved)
        return false;
    return start(Busy::Connecting, [n, want](Shared& s, const std::function<bool()>& stop) {
        Attempt a;
        NifmSfNetworkProfileData p{};
        a.rc = nifm::profile(n.id, p);
        // Written back whole, password included: only if it could be read.
        if (R_SUCCEEDED(a.rc) && (!n.locked || keyForm(p.wireless_setting_data.passphrase) != KeyForm::Unknown)) {
            apply(want, p);
            Uuid id = n.id;
            a.rc = nifm::setProfile(p, id);
            DebugLog::log("[wifi] settings saved rc=0x%x: ip=%d dns=%d proxy=%d mtu=%d", a.rc, want.autoIp ? 0 : 1,
                          want.autoDns ? 0 : 1, want.proxy ? 1 : 0, want.mtu);
            a.failure = R_SUCCEEDED(a.rc) ? Failure::None : Failure::Save;
            a.ok = R_SUCCEEDED(a.rc);
            if (a.ok && n.current) {
                s.held.close();
                a = reach(s.held, id, stop);
                if (!a.ok) s.held.close();
            }
        } else {
            DebugLog::log("[wifi] settings not saved: rc=0x%x", a.rc);
            a.failure = Failure::Save;
        }
        wipe(&p, sizeof(p));
        std::vector<Network> list;
        {
            std::lock_guard<std::mutex> g(s.lock);
            list = s.snap.networks;
        }
        if (!s.gone)
            mark(list);
        std::lock_guard<std::mutex> g(s.lock);
        s.snap.networks = std::move(list);
        ++s.snap.listId;
        s.snap.failure = a.ok ? Failure::None : a.failure;
        s.snap.failedCode = a.ok ? std::string() : codeOf(a.rc);
        s.snap.cancelled = a.cancelled;
        ++s.snap.endedId;
    });
}

bool Control::inspect() {
    if (m_shared->inspecting.exchange(true))
        return false;
    const bool ok = m_run([s = m_shared]() {
        struct Done { Shared& s; ~Done() { s.inspecting = false; } } done{*s};
        const auto stop = [&s]() { return s->gone.load(); };
        Details d;
        NifmSfNetworkProfileData p{};
        if (R_SUCCEEDED(nifm::currentProfile(p)) && p.unk_x113 == 1) {
            const Settings set = settingsOf(p);
            d.known = true;
            d.ssid.assign(p.wireless_setting_data.ssid, std::min<std::size_t>(p.wireless_setting_data.ssid_len, 32));
            d.autoIp = set.autoIp;
            d.autoDns = set.autoDns;
            d.proxy = set.proxy;
            d.mtu = set.mtu;
        }
        wipe(&p, sizeof(p));
        if (d.known) {
            NifmIpAddressSetting ip{};
            NifmDnsSetting dns{};
            if (R_SUCCEEDED(nifm::addresses(ip, dns))) {
                d.ip = fromNifm(ip.current_addr);
                d.mask = fromNifm(ip.subnet_mask);
                d.gateway = fromNifm(ip.gateway);
                d.dns1 = fromNifm(dns.primary_dns_server);
                d.dns2 = fromNifm(dns.secondary_dns_server);
            }
            std::uint8_t e[nifm::kSeen];
            const Result rc = nifm::accessPoint(e);
            const auto here = R_SUCCEEDED(rc) ? readSeen(e, sizeof(e), 1) : std::vector<Network>{};
            if (!here.empty() && here.front().ssid == d.ssid) { // the shape that was expected
                d.channel = here.front().channel;
                d.rssi = here.front().rssi;
            }
            DebugLog::log("[wifi] access point rc=0x%x, channel %d", rc, d.channel);
            d.mac = nifm::macAddress();
            nifm::online(d.online);
            d.measuring = d.online;
        }
        {
            std::lock_guard<std::mutex> g(s->lock);
            d.id = s->snap.details.id + 1;
            s->snap.details = d;
        }
        if (d.measuring && !stop()) {
            if (const switchu::services::net::Guard net; net) {
                std::uint32_t local = 0;
                std::memcpy(&local, d.ip.data(), 4);
                d.nat = nat::probe(nat::servers(), local, stop);
            }
            std::lock_guard<std::mutex> g(s->lock);
            s->snap.details.nat = d.nat;
            s->snap.details.measuring = false;
        }
    });
    if (!ok)
        m_shared->inspecting = false;
    return ok;
}

bool Control::connect(const Network& n, const std::string& password) {
    return start(Busy::Connecting, [n, password = std::string(password)](Shared& s, const std::function<bool()>& stop) mutable {
        Attempt a;
        DebugLog::log("[wifi] connect: security=%u/%u saved=%d new password=%d", n.auth, n.cipher, n.saved ? 1 : 0,
                      password.empty() ? 0 : 1);
        if (n.saved && password.empty()) {
            a = reach(s.held, n.id, stop);
        } else {
            NifmSfNetworkProfileData old{};
            const bool hadOld = n.saved && R_SUCCEEDED(nifm::profile(n.id, old));
            std::vector<KeyForm> forms{KeyForm::Counted};
            if (n.locked) {
                const KeyForm f = learnKeyForm();
                if (f == KeyForm::Unknown)
                    forms.push_back(KeyForm::Text); // no example to look at: one, then the other
                else
                    forms = {f};
            }
            Uuid id = n.id;
            bool kept = false;
            for (const KeyForm f : forms) {
                NifmSfNetworkProfileData p = hadOld ? old : fresh(n);
                p.uuid = id;
                p.wireless_setting_data.unk_x22 = n.auth;
                p.wireless_setting_data.unk_x23 = n.cipher;
                if (n.locked)
                    putKey(p.wireless_setting_data.passphrase, password, f);
                a = {};
                a.rc = nifm::setProfile(p, id);
                wipe(&p, sizeof(p));
                DebugLog::log("[wifi] save rc=0x%x", a.rc);
                if (R_FAILED(a.rc)) {
                    a.failure = Failure::Save;
                    break;
                }
                kept = true;
                a = reach(s.held, id, stop);
                if (a.ok || a.cancelled || a.failure != Failure::Password)
                    break;
            }
            if (kept && !passwordWorked(a)) {
                s.held.close();
                Result rc = 0;
                if (!n.saved)
                    rc = nifm::removeProfile(id);
                else if (hadOld && keyForm(old.wireless_setting_data.passphrase) != KeyForm::Unknown)
                    rc = nifm::setProfile(old, id);
                DebugLog::log("[wifi] left as it was rc=0x%x", rc);
            }
            wipe(&old, sizeof(old));
        }
        wipe(password);
        if (!a.ok)
            s.held.close(); // back to the network it had, by itself
        std::vector<Network> list;
        {
            std::lock_guard<std::mutex> g(s.lock);
            list = s.snap.networks;
        }
        if (!s.gone)
            mark(list);
        std::lock_guard<std::mutex> g(s.lock);
        s.snap.networks = std::move(list);
        ++s.snap.listId;
        s.snap.failure = a.ok ? Failure::None : a.failure;
        s.snap.failedCode = a.ok ? std::string() : codeOf(a.rc);
        s.snap.cancelled = a.cancelled;
        ++s.snap.endedId;
    });
}

} // namespace wifi
