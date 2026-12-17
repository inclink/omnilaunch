#include "core/WifiNifm.hpp"
#include "core/DebugLog.hpp"

namespace wifi::nifm {

namespace {

constexpr auto kOutList = SfBufferAttr_HipcMapAlias | SfBufferAttr_Out;
constexpr auto kOutFixed = SfBufferAttr_FixedSize | SfBufferAttr_HipcPointer | SfBufferAttr_Out;
constexpr auto kInFixed = SfBufferAttr_FixedSize | SfBufferAttr_HipcPointer | SfBufferAttr_In;

Result openGeneral(const char* name, Service& srv, Service& general) {
    const Result rc = smGetService(&srv, name);
    if (R_FAILED(rc))
        return rc;
    const u64 reserved = 0;
    return serviceDispatchIn(&srv, 5, reserved, .in_send_pid = true, .out_num_objects = 1, .out_objects = &general);
}

struct General { // one session, closed on the way out
    Service srv{}, s{};
    Result rc;
    explicit General(const char* name) : rc(openGeneral(name, srv, s)) {}
    ~General() {
        serviceClose(&s);
        serviceClose(&srv);
    }
};

// nifm:a may save and remove; only two may have it open, so never for long.
constexpr const char* kAdmin = "nifm:a";
constexpr const char* kSystem = "nifm:s";

} // namespace

Result radioOn(bool& on) {
    General g(kSystem);
    if (R_FAILED(g.rc))
        return g.rc;
    u8 wireless = 0;
    Result rc = serviceDispatchOut(&g.s, 17, wireless);
    bool lan = true;
    if (R_SUCCEEDED(rc))
        rc = setsysGetWirelessLanEnableFlag(&lan);
    on = (wireless & 1) && lan;
    return rc;
}

Result turnRadioOn() {
    const Result flag = setsysSetWirelessLanEnableFlag(true);
    General g(kSystem);
    if (R_FAILED(g.rc))
        return g.rc;
    const u8 yes = 1;
    const Result rc = serviceDispatchIn(&g.s, 16, yes);
    DebugLog::log("[wifi] radio on flag=0x%x rc=0x%x", flag, rc);
    return R_FAILED(rc) ? rc : flag;
}

Result scan(const std::function<bool()>& stop) {
    General g(kSystem);
    if (R_FAILED(g.rc))
        return g.rc;
    Service req{};
    Result rc = serviceDispatch(&g.s, 2, .out_num_objects = 1, .out_objects = &req);
    if (R_FAILED(rc))
        return rc;
    rc = serviceDispatch(&req, 0);
    u8 busy = 1;
    for (int i = 0; R_SUCCEEDED(rc) && (busy & 1) && i < 120 && !stop(); ++i) {
        svcSleepThread(100'000'000LL);
        rc = serviceDispatchOut(&req, 1, busy);
    }
    if (R_SUCCEEDED(rc) && !(busy & 1))
        rc = serviceDispatch(&req, 2);
    serviceClose(&req);
    return rc;
}

Result seen(std::vector<std::uint8_t>& entries, int& count) {
    count = 0;
    General g(kSystem);
    if (R_FAILED(g.rc))
        return g.rc;
    entries.assign(kSeen * 256, 0);
    s32 n = 0;
    const u32 version = 0; // any number gives the same list (wifi_probe2.txt)
    const Result rc = serviceDispatchInOut(&g.s, 47, version, n, .buffer_attrs = {kOutList},
                                           .buffers = {{entries.data(), entries.size()}});
    count = R_SUCCEEDED(rc) ? n : 0;
    return rc;
}

Result kept(std::vector<std::uint8_t>& entries, int& count) {
    count = 0;
    General g(kSystem);
    if (R_FAILED(g.rc))
        return g.rc;
    entries.assign(kKept * 64, 0);
    s32 n = 0;
    const u8 user = 1;
    const Result rc = serviceDispatchInOut(&g.s, 7, user, n, .buffer_attrs = {kOutList},
                                           .buffers = {{entries.data(), entries.size()}});
    count = R_SUCCEEDED(rc) ? n : 0;
    return rc;
}

Result currentProfile(NifmSfNetworkProfileData& out) {
    General g(kSystem);
    if (R_FAILED(g.rc))
        return g.rc;
    return serviceDispatch(&g.s, 5, .buffer_attrs = {kOutFixed}, .buffers = {{&out, sizeof(out)}});
}

Result profile(const Uuid& id, NifmSfNetworkProfileData& out) {
    General g(kAdmin);
    if (R_FAILED(g.rc))
        return g.rc;
    return serviceDispatchIn(&g.s, 8, id, .buffer_attrs = {kOutFixed}, .buffers = {{&out, sizeof(out)}});
}

Result setProfile(const NifmSfNetworkProfileData& data, Uuid& id) {
    General g(kAdmin);
    if (R_FAILED(g.rc))
        return g.rc;
    return serviceDispatchOut(&g.s, 9, id, .buffer_attrs = {kInFixed}, .buffers = {{&data, sizeof(data)}});
}

Result removeProfile(const Uuid& id) {
    General g(kAdmin);
    if (R_FAILED(g.rc))
        return g.rc;
    return serviceDispatchIn(&g.s, 10, id);
}

Result Request::begin(const Uuid& id) {
    close();
    Result rc = openGeneral(kSystem, m_static, m_general);
    const s32 preset = 2; // "needs the internet", what every program asks for
    if (R_SUCCEEDED(rc))
        rc = serviceDispatchIn(&m_general, 4, preset, .out_num_objects = 1, .out_objects = &m_request);
    if (R_SUCCEEDED(rc))
        rc = serviceDispatchIn(&m_request, 9, id);
    if (R_SUCCEEDED(rc))
        rc = serviceDispatch(&m_request, 4);
    return rc;
}

Result Request::state(u32& out) { return serviceDispatchOut(&m_request, 0, out); }

Result Request::result() { return serviceDispatch(&m_request, 1); }

void Request::cancel() {
    if (serviceIsActive(&m_request))
        serviceDispatch(&m_request, 3);
}

void Request::close() {
    serviceClose(&m_request);
    serviceClose(&m_general);
    serviceClose(&m_static);
}

} // namespace wifi::nifm
