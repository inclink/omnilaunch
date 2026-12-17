#include "core/WifiProbe.hpp"
#include "core/DebugLog.hpp"

#include <switch.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <sys/stat.h>
#include <vector>

namespace wifiprobe {

namespace {

constexpr const char* kOut = "sdmc:/config/OmniLaunch/wifi_probe2.txt";
constexpr const char* kPart = "sdmc:/config/OmniLaunch/wifi_probe2.part";

void hex(std::FILE* out, const std::vector<std::uint8_t>& b, std::size_t n) {
    n = std::min(n, b.size());
    for (std::size_t i = 0; i < n; i += 16) {
        std::fprintf(out, "  %04x ", static_cast<unsigned>(i));
        for (std::size_t k = i; k < std::min(i + 16, n); ++k)
            std::fprintf(out, " %02x", b[k]);
        std::fputs("  ", out);
        for (std::size_t k = i; k < std::min(i + 16, n); ++k)
            std::fputc(b[k] >= 32 && b[k] < 127 ? b[k] : '.', out);
        std::fputc('\n', out);
    }
}

struct Closing { // a session, closed on the way out
    Service s{};
    ~Closing() { serviceClose(&s); }
};

Result general(const char* name, Closing& srv, Closing& out) {
    const Result rc = smGetService(&srv.s, name);
    if (R_FAILED(rc))
        return rc;
    const u64 reserved = 0;
    return serviceDispatchIn(&srv.s, 5, reserved, .in_send_pid = true, .out_num_objects = 1, .out_objects = &out.s);
}

constexpr std::size_t kEntry = 0x34; // one network of the scan (18.0.1 IPC table)

/// One network per line, so its fields line up from one to the next.
void entries(std::FILE* out, const std::vector<std::uint8_t>& b, std::size_t count) {
    for (std::size_t e = 0; e < std::min(count, b.size() / kEntry); ++e) {
        std::fprintf(out, "  #%02u ", static_cast<unsigned>(e));
        for (std::size_t k = 0; k < kEntry; ++k)
            std::fprintf(out, "%s%02x", k % 4 ? "" : " ", b[e * kEntry + k]);
        std::fputs("  ", out);
        for (std::size_t k = 0; k < kEntry; ++k) {
            const std::uint8_t c = b[e * kEntry + k];
            std::fputc(c >= 32 && c < 127 ? c : '.', out);
        }
        std::fputc('\n', out);
    }
}

/// False if it was stopped half way. `req` stays open: the answer is its.
bool scan(std::FILE* out, Service* igs, Closing& req, const std::function<bool()>& stop) {
    Result rc = serviceDispatch(igs, 2, .out_num_objects = 1, .out_objects = &req.s);
    std::fprintf(out, "CreateScanRequest rc=0x%x\n", rc);
    if (R_FAILED(rc))
        return true;
    rc = serviceDispatch(&req.s, 0);
    std::fprintf(out, "Submit rc=0x%x\n", rc);
    if (R_FAILED(rc))
        return true;
    u8 busy = 1;
    int waited = 0;
    for (; busy && waited < 10000; waited += 100) {
        if (stop())
            return false;
        svcSleepThread(100000000LL);
        if (R_FAILED(rc = serviceDispatchOut(&req.s, 1, busy)))
            break;
    }
    const Result result = serviceDispatch(&req.s, 2);
    std::fprintf(out, "scan: %d ms busy=%d rc=0x%x result=0x%x\n", waited, busy, rc, result);
    return true;
}

/// Order 47 takes a number nobody documents, and a refused order closes its
/// session (that is what spoiled the first probe): a session for each try.
void readScan(std::FILE* out) {
    struct Try {
        u32 cmd;
        bool sends;
        u32 value;
    };
    static constexpr Try kTries[] = {{47, true, 0},  {47, true, 1},    {47, true, 2},           {47, true, 3},
                                     {47, true, 4},  {47, true, 8},    {47, true, 16},          {47, true, kEntry},
                                     {47, true, 64}, {47, true, 1000}, {47, true, 0xFFFFFFFFu}, {35, false, 0}};
    std::vector<std::uint8_t> shown;
    for (const Try& t : kTries) {
        Closing srv, igs;
        if (const Result rc = general("nifm:s", srv, igs); R_FAILED(rc)) {
            std::fprintf(out, "session rc=0x%x\n", rc);
            return;
        }
        std::vector<std::uint8_t> buf(kEntry * 256, 0);
        s32 count = 0;
        const Result rc =
            t.sends ? serviceDispatchInOut(&igs.s, t.cmd, t.value, count,
                                           .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_Out},
                                           .buffers = {{buf.data(), buf.size()}})
                    : serviceDispatchOut(&igs.s, t.cmd, count,
                                         .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_Out},
                                         .buffers = {{buf.data(), buf.size()}});
        std::fprintf(out, "GetScanData cmd=%u in=%s%u rc=0x%x count=%d", t.cmd, t.sends ? "" : "none/", t.value, rc,
                     count);
        if (R_FAILED(rc) || count <= 0) {
            std::fputc('\n', out);
            continue;
        }
        if (buf == shown) {
            std::fputs(" (same as above)\n", out);
            continue;
        }
        std::fputc('\n', out);
        entries(out, buf, std::min<std::size_t>(static_cast<std::size_t>(count), 48));
        shown = std::move(buf);
    }
}

/// The network in use, seen three ways: what it is called and how it is
/// protected is known, so it tells which byte is which in the list above.
void current(std::FILE* out) {
    {
        Closing srv, igs;
        if (R_FAILED(general("nifm:s", srv, igs)))
            return;
        struct {
            u8 type, bars, state;
        } st{};
        const Result rc = serviceDispatchOut(&igs.s, 18, st);
        std::fprintf(out, "connection rc=0x%x type=%u bars=%u state=%u\n", rc, st.type, st.bars, st.state);
        std::vector<std::uint8_t> ap(kEntry, 0);
        const Result seen = serviceDispatch(
            &igs.s, 36, .buffer_attrs = {SfBufferAttr_FixedSize | SfBufferAttr_HipcPointer | SfBufferAttr_Out},
            .buffers = {{ap.data(), ap.size()}});
        std::fprintf(out, "GetCurrentAccessPoint rc=0x%x\n", seen);
        if (R_SUCCEEDED(seen))
            entries(out, ap, 1);
    }
    Closing srv, igs;
    if (R_FAILED(general("nifm:s", srv, igs)))
        return;
    NifmSfNetworkProfileData p{};
    const Result rc = serviceDispatch(
        &igs.s, 5, .buffer_attrs = {SfBufferAttr_FixedSize | SfBufferAttr_HipcPointer | SfBufferAttr_Out},
        .buffers = {{&p, sizeof(p)}});
    const auto& w = p.wireless_setting_data;
    // The password (w.passphrase) and the address of the console stay out.
    std::fprintf(out, "current profile rc=0x%x kind=%u,%u,%u,%u ssid_len=%u wireless=%u,%u,%u ip_auto=%u dns_auto=%u mtu=%u\n",
                 rc, p.unk_x112, p.unk_x113, p.unk_x114, p.unk_x115, w.ssid_len, w.unk_x21, w.unk_x22, w.unk_x23,
                 p.ip_setting_data.ip_address_setting.is_automatic, p.ip_setting_data.dns_setting.is_automatic,
                 static_cast<unsigned>(p.ip_setting_data.mtu));
    std::memset(&p, 0, sizeof(p));
}

} // namespace

void runOnce(const std::function<bool()>& stop) {
    struct stat st{};
    if (stat(kOut, &st) == 0 || hosversionBefore(19, 0, 0))
        return;
    std::FILE* out = std::fopen(kPart, "w");
    if (!out)
        return;
    const u32 hos = hosversionGet();
    std::fprintf(out, "firmware %u.%u.%u\n", HOSVER_MAJOR(hos), HOSVER_MINOR(hos), HOSVER_MICRO(hos));
    bool whole = true;
    {
        Closing srv, igs;
        const Result rc = general("nifm:s", srv, igs);
        std::fprintf(out, "nifm:s rc=0x%x\n", rc);
        if (R_SUCCEEDED(rc)) {
            // Saved networks: names only, this list carries no passwords.
            std::vector<std::uint8_t> buf(32 * 1024, 0);
            s32 count = 0;
            const u8 user = 1;
            const Result saved = serviceDispatchInOut(&igs.s, 7, user, count,
                                                      .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_Out},
                                                      .buffers = {{buf.data(), buf.size()}});
            std::fprintf(out, "EnumerateNetworkProfiles rc=0x%x count=%d\n", saved, count);
            if (R_SUCCEEDED(saved) && count > 0)
                hex(out, buf, std::min<std::size_t>(static_cast<std::size_t>(count), 32) * 0x75);
            Closing req;
            whole = scan(out, &igs.s, req, stop);
            if (whole) {
                readScan(out);
                current(out);
            }
        }
    }
    if (whole) { // can this menu open the session that saves a network?
        Closing srv, igs;
        std::fprintf(out, "nifm:a rc=0x%x\n", general("nifm:a", srv, igs));
    }
    const bool ok = std::fclose(out) == 0 && whole;
    DebugLog::log("[wifi] probe %s", ok ? "written" : "left for later");
    if (!ok || std::rename(kPart, kOut) != 0)
        std::remove(kPart);
}

} // namespace wifiprobe
