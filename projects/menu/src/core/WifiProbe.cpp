#include "core/WifiProbe.hpp"
#include "core/DebugLog.hpp"

#include <switch.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <sys/stat.h>
#include <vector>

namespace wifiprobe {

namespace {

constexpr const char* kOut = "sdmc:/config/OmniLaunch/wifi_probe.txt";
constexpr const char* kPart = "sdmc:/config/OmniLaunch/wifi_probe.part";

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

/// False if it was stopped half way.
bool scan(std::FILE* out, Service* igs, const std::function<bool()>& stop) {
    Closing req;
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
    // 47 since 19.0.0, 35 since 4.0.0: both, to see what changed.
    for (const u32 cmd : {47u, 35u}) {
        std::vector<std::uint8_t> buf(64 * 1024, 0);
        s32 count = 0;
        rc = serviceDispatchOut(igs, cmd, count, .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_Out},
                                .buffers = {{buf.data(), buf.size()}});
        std::fprintf(out, "GetScanData cmd=%u rc=0x%x count=%d\n", cmd, rc, count);
        if (R_SUCCEEDED(rc) && count > 0)
            hex(out, buf, 0x600);
    }
    return true;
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
                hex(out, buf, 0x180);
            whole = scan(out, &igs.s, stop);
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
