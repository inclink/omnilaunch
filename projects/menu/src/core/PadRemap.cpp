#include "core/PadRemap.hpp"
#include "core/DebugLog.hpp"
#include <algorithm>
#include <cstring>
#include <cstdio>
#ifdef __SWITCH__
#include <switch.h>
#endif

namespace padremap {
namespace {
constexpr std::size_t kBlock = 40, kStick = 16;
constexpr int kTries = 10; // with Console::wait between them

// One block for each button, none empty and no two alike: a controller as it
// came. With a button doing what another does, two are the same.
bool plain(Kind kind, const std::vector<std::uint8_t>& bytes) {
    const std::size_t n = buttonsOf(kind).size();
    if (bytes.size() != bytesOf(kind)) return false;
    for (std::size_t i = 0; i < n; ++i) {
        const std::uint8_t* at = bytes.data() + i * kBlock;
        if (std::all_of(at, at + kBlock, [](std::uint8_t b) { return b == 0; })) return false;
        for (std::size_t j = 0; j < i; ++j)
            if (std::memcmp(at, bytes.data() + j * kBlock, kBlock) == 0) return false;
    }
    return true;
}
} // namespace

const std::vector<int>& buttonsOf(Kind kind) {
    static const std::vector<int> full{Left, Up, Right, Down, A, B, X, Y, StickL, StickR, L, R, ZL, ZR, Minus, Plus, Capture};
    static const std::vector<int> left{Left, Up, Right, Down, StickL, L, ZL, Minus, LeftSL, LeftSR, Capture};
    static const std::vector<int> right{A, B, X, Y, StickR, R, ZR, Plus, RightSL, RightSR};
    return kind == Kind::Full ? full : kind == Kind::Left ? left : right;
}

std::size_t bytesOf(Kind kind) { return buttonsOf(kind).size() * kBlock + (kind == Kind::Full ? 2 : 1) * kStick; }

// Turns it on or off with what it has to have, and looks that it took it (it
// may take a moment to show).
bool Session::put(Part& part, const std::vector<std::uint8_t>& bytes, bool custom) {
    if (custom ? !m_console->write(part.unit, bytes) : !m_console->remove(part.unit))
        return false;
    for (int i = 0; i < kTries; ++i) {
        if (i > 0) m_console->wait();
        bool on = false;
        std::vector<std::uint8_t> back;
        if (m_console->enabled(part.unit, on) && on == custom && (!custom || (m_console->read(part.unit, back) && back == bytes))) {
            part.now = custom ? bytes : part.base;
            part.custom = custom;
            return true;
        }
    }
    DebugLog::log("[remap] not as asked: want=%d", custom ? 1 : 0);
    return false;
}

// What each of its buttons does as it came. Kept from the first time it was
// read (2.2.1): up to then it was taken off for a moment on every visit, and a
// controller changed before could not be read again.
bool Session::factoryOf(Part& part) {
    const Kind kind = part.unit.kind;
    if (m_console->known(kind, part.base) && plain(kind, part.base)) {
        if (!part.custom) part.now = part.base; // what is kept but turned off does nothing
        return true;
    }
    if (!part.custom && plain(kind, part.now)) {
        part.base = part.now;
        m_console->remember(kind, part.base);
        return true;
    }
    // Changed before and never seen as it came: off for a moment, and back.
    const std::vector<std::uint8_t> own = part.now;
    const bool custom = part.custom;
    bool seen = false;
    if (m_console->remove(part.unit))
        for (int i = 0; i < kTries && !seen; ++i) {
            if (i > 0) m_console->wait();
            seen = m_console->read(part.unit, part.base) && part.base != own && plain(kind, part.base);
        }
    DebugLog::log("[remap] kind %d changed before (on=%d): as it came %s", static_cast<int>(kind), custom ? 1 : 0, seen ? "read" : "not read");
    if (seen) m_console->remember(kind, part.base);
    part.now = part.base;
    part.custom = false;
    if (custom && !put(part, own, true)) {
        DebugLog::log("[remap] its own buttons did not come back");
        if (seen) seen = put(part, part.base, false); // then as it came, which can be changed again
    }
    return seen;
}

bool Session::load(Console& console, std::vector<Unit> units) {
    m_console = &console;
    m_usable = false;
    m_units.clear();
    m_parts.clear();
    m_does.clear();
    m_before.clear();
    m_current.clear();
    for (const Unit& unit : units)
        if (!console.supported(unit)) {
            DebugLog::log("[remap] kind %d: not supported", static_cast<int>(unit.kind));
            return false;
        }
    m_units = std::move(units);
    for (const Unit& unit : m_units) {
        Part part;
        part.unit = unit;
        if (!console.enabled(unit, part.custom) || !console.read(unit, part.now) || !factoryOf(part)) {
            DebugLog::log("[remap] kind %d: could not be read as it came", static_cast<int>(unit.kind));
            return false;
        }
        const auto& buttons = buttonsOf(unit.kind);
        for (std::size_t i = 0; i < buttons.size(); ++i) {
            Block block;
            std::memcpy(block.data(), part.base.data() + i * kBlock, kBlock);
            // No two alike between both Joy-Con either, or this is not what we think.
            if (std::any_of(m_does.begin(), m_does.end(), [&](const auto& d) { return d.second == block; })) {
                DebugLog::log("[remap] unknown layout at button %d", buttons[i]);
                return false;
            }
            m_does[buttons[i]] = block;
        }
        m_parts.push_back(std::move(part));
    }
    m_usable = !m_parts.empty();
    refresh();
    return m_usable;
}

bool Session::restore() {
    if (!m_console || m_units.empty())
        return false;
    bool ok = true;
    for (const Unit& unit : m_units)
        ok = m_console->remove(unit) && ok;
    m_console->wait();
    DebugLog::log("[remap] taken back to how it came: %s", ok ? "ok" : "failed");
    Console& console = *m_console;
    return load(console, std::vector<Unit>(m_units)) && ok;
}

std::map<int, int> Session::read(const Part& part) const {
    std::map<int, int> out;
    const auto& buttons = buttonsOf(part.unit.kind);
    for (std::size_t i = 0; i < buttons.size(); ++i) {
        out[buttons[i]] = None; // something only the console's settings can set
        for (const auto& [fn, block] : m_does)
            if (std::memcmp(block.data(), part.now.data() + i * kBlock, kBlock) == 0)
                out[buttons[i]] = fn;
    }
    return out;
}

void Session::refresh() {
    m_current.clear();
    for (const Part& part : m_parts)
        m_current.merge(read(part));
}

std::vector<int> Session::functions() const {
    std::vector<int> out;
    for (const auto& [fn, block] : m_does)
        out.push_back(fn);
    return out;
}

std::map<int, int> Session::factory() const {
    std::map<int, int> out;
    for (const auto& [fn, block] : m_does)
        out[fn] = fn;
    return out;
}

bool Session::apply(const std::map<int, int>& map) {
    if (!m_usable)
        return false;
    m_before.clear();
    for (const Part& part : m_parts)
        m_before.emplace_back(part.now, part.custom);
    bool ok = true;
    for (Part& part : m_parts) {
        std::vector<std::uint8_t> bytes = part.now;
        const auto& buttons = buttonsOf(part.unit.kind);
        for (std::size_t i = 0; i < buttons.size(); ++i) {
            const auto want = map.find(buttons[i]);
            if (want == map.end()) continue;
            if (const auto does = m_does.find(want->second); does != m_does.end())
                std::memcpy(bytes.data() + i * kBlock, does->second.data(), kBlock);
        }
        if (bytes == part.now) continue;
        if (!put(part, bytes, bytes != part.base)) {
            ok = false;
            break;
        }
    }
    if (!ok) undo();
    refresh();
    return ok;
}

bool Session::undo() {
    bool ok = true;
    for (std::size_t i = 0; i < m_parts.size() && i < m_before.size(); ++i)
        ok = put(m_parts[i], m_before[i].first, m_before[i].second) && ok;
    m_before.clear();
    refresh();
    return ok;
}

#ifdef __SWITCH__
namespace {

// 11.0.0 to 17.0.1 in hid:sys (as in libnx); from 18.0.0 the same ones are in
// hid:dbg, 601 to 616 (switchbrew, HID services).
class Hid final : public Console {
public:
    ~Hid() override { if (m_open) serviceClose(&m_srv); }
    bool open() {
        m_new = hosversionAtLeast(18, 0, 0);
        if (hosversionBefore(11, 0, 0)) return false;
        const Result rc = smGetService(&m_srv, m_new ? "hid:dbg" : "hid:sys");
        m_open = R_SUCCEEDED(rc);
        if (!m_open) DebugLog::log("[remap] service rc=0x%x", rc);
        return m_open;
    }
    bool supported(const Unit& u) override { return flag(u, m_new ? 601 : 1200, "supported", nullptr); }
    bool enabled(const Unit& u, bool& on) override {
        bool got = false;
        on = flag(u, m_new ? 607 : 1206, "enabled", &got);
        return got;
    }
    bool read(const Unit& u, std::vector<std::uint8_t>& bytes) override {
        bytes.assign(bytesOf(u.kind), 0);
        const u32 cmd = (m_new ? 614 : 1213) + part(u);
        const BtdrvAddress a = address(u);
        const Result rc = serviceDispatchIn(&m_srv, cmd, a,
            .buffer_attrs = {SfBufferAttr_FixedSize | SfBufferAttr_HipcMapAlias | SfBufferAttr_Out},
            .buffers = {{bytes.data(), bytes.size()}});
        return good(rc, "read");
    }
    bool write(const Unit& u, const std::vector<std::uint8_t>& bytes) override {
        static constexpr u32 kOld[3] = {1209, 12010, 1211};
        const u32 cmd = m_new ? 610 + part(u) : kOld[part(u)];
        const BtdrvAddress a = address(u);
        const Result rc = serviceDispatchIn(&m_srv, cmd, a,
            .buffer_attrs = {SfBufferAttr_FixedSize | SfBufferAttr_HipcMapAlias | SfBufferAttr_In},
            .buffers = {{bytes.data(), bytes.size()}});
        if (!good(rc, "write")) return false;
        const struct { u8 on; BtdrvAddress a; } in = {1, a};
        return good(serviceDispatchIn(&m_srv, m_new ? 605 : 1204, in), "turn on");
    }
    bool remove(const Unit& u) override {
        const BtdrvAddress a = address(u);
        return good(serviceDispatchIn(&m_srv, m_new ? 603 : 1202, a), "remove");
    }
    void wait() override { svcSleepThread(20'000'000); }
    bool known(Kind kind, std::vector<std::uint8_t>& bytes) override {
        std::FILE* f = std::fopen(file(kind).c_str(), "rb");
        if (!f) return false;
        bytes.assign(bytesOf(kind), 0);
        const bool ok = std::fread(bytes.data(), 1, bytes.size(), f) == bytes.size() && std::fgetc(f) == EOF;
        std::fclose(f);
        return ok;
    }
    void remember(Kind kind, const std::vector<std::uint8_t>& bytes) override {
        std::FILE* f = std::fopen(file(kind).c_str(), "wb");
        if (!f) return;
        const bool ok = std::fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size();
        if (std::fclose(f) != 0 || !ok) std::remove(file(kind).c_str());
    }

private:
    // For each firmware: what is in them is the console's business.
    static std::string file(Kind kind) {
        char name[96];
        std::snprintf(name, sizeof(name), "sdmc:/config/OmniLaunch/buttons_%x_%d.bin", static_cast<unsigned>(hosversionGet()), static_cast<int>(kind));
        return name;
    }
    static u32 part(const Unit& u) { return u.kind == Kind::Full ? 0 : u.kind == Kind::Left ? 1 : 2; }
    static BtdrvAddress address(const Unit& u) {
        BtdrvAddress a{};
        std::memcpy(a.address, u.address.data(), sizeof(a.address));
        return a;
    }
    static bool good(Result rc, const char* what) {
        if (R_FAILED(rc)) DebugLog::log("[remap] %s rc=0x%x", what, rc);
        return R_SUCCEEDED(rc);
    }
    bool flag(const Unit& u, u32 cmd, const char* what, bool* got) {
        const BtdrvAddress a = address(u);
        u8 out = 0;
        const bool ok = good(serviceDispatchInOut(&m_srv, cmd, a, out), what);
        if (got) *got = ok;
        return ok && (out & 1);
    }
    Service m_srv{};
    bool m_open = false, m_new = false;
};

} // namespace

std::unique_ptr<Console> openConsole() {
    auto hid = std::make_unique<Hid>();
    if (!hid->open()) return nullptr;
    return hid;
}

std::vector<Pad> padsInUse() {
    std::vector<Pad> out;
    if (R_FAILED(hidsysInitialize()))
        return out;
    for (int slot = 0; slot <= 8; ++slot) {
        const HidNpadIdType id = slot == 0 ? HidNpadIdType_Handheld : static_cast<HidNpadIdType>(HidNpadIdType_No1 + slot - 1);
        HidsysUniquePadId pads[2]{};
        s32 count = 0;
        if (R_FAILED(hidsysGetUniquePadsFromNpad(id, pads, 2, &count)))
            continue;
        Pad pad;
        pad.player = slot;
        for (s32 i = 0; i < count && i < 2; ++i) {
            HidsysUniquePadType type{};
            BtdrvAddress address{};
            if (R_FAILED(hidsysGetUniquePadType(pads[i], &type)) || R_FAILED(hidsysGetUniquePadBluetoothAddress(pads[i], &address)))
                continue;
            Unit unit;
            if (type == HidsysUniquePadType_FullKeyController) unit.kind = Kind::Full;
            else if (type == HidsysUniquePadType_LeftController) unit.kind = Kind::Left;
            else if (type == HidsysUniquePadType_RightController) unit.kind = Kind::Right;
            else continue;
            std::memcpy(unit.address.data(), address.address, unit.address.size());
            pad.units.push_back(unit);
        }
        if (!pad.units.empty()) {
            std::sort(pad.units.begin(), pad.units.end(), [](const Unit& a, const Unit& b) { return a.kind < b.kind; }); // left first
            out.push_back(std::move(pad));
        }
    }
    hidsysExit();
    return out;
}
#endif

} // namespace padremap
