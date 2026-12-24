#include "core/PadRemap.hpp"
#include "core/DebugLog.hpp"
#include <algorithm>
#include <cstring>
#ifdef __SWITCH__
#include <switch.h>
#endif

namespace padremap {
namespace {
constexpr std::size_t kBlock = 40, kStick = 16;
} // namespace

const std::vector<int>& buttonsOf(Kind kind) {
    static const std::vector<int> full{Left, Up, Right, Down, A, B, X, Y, StickL, StickR, L, R, ZL, ZR, Minus, Plus, Capture};
    static const std::vector<int> left{Left, Up, Right, Down, StickL, L, ZL, Minus, LeftSL, LeftSR, Capture};
    static const std::vector<int> right{A, B, X, Y, StickR, R, ZR, Plus, RightSL, RightSR};
    return kind == Kind::Full ? full : kind == Kind::Left ? left : right;
}

std::size_t bytesOf(Kind kind) { return buttonsOf(kind).size() * kBlock + (kind == Kind::Full ? 2 : 1) * kStick; }

// Turns it on or off with what it has to have, and looks that it took it.
bool Session::put(Part& part, const std::vector<std::uint8_t>& bytes, bool custom) {
    if (custom ? !m_console->write(part.unit, bytes) : !m_console->remove(part.unit))
        return false;
    bool on = false;
    std::vector<std::uint8_t> back;
    if (!m_console->enabled(part.unit, on) || on != custom || (custom && (!m_console->read(part.unit, back) || back != bytes))) {
        DebugLog::log("[remap] not as asked: on=%d want=%d", on ? 1 : 0, custom ? 1 : 0);
        return false;
    }
    part.now = custom ? bytes : part.base;
    part.custom = custom;
    return true;
}

bool Session::load(Console& console, std::vector<Unit> units) {
    m_console = &console;
    m_usable = false;
    m_parts.clear();
    m_does.clear();
    m_before.clear();
    for (const Unit& unit : units) {
        Part part;
        part.unit = unit;
        if (!console.supported(unit) || !console.enabled(unit, part.custom) || !console.read(unit, part.now))
            return false;
        if (part.now.size() != bytesOf(unit.kind))
            return false;
        part.base = part.now;
        if (part.custom) {
            // Changed before: for a moment as it came, to read that, and back.
            const std::vector<std::uint8_t> own = part.now;
            const bool seen = console.remove(unit) && console.read(unit, part.base);
            if (!put(part, own, true)) {
                DebugLog::log("[remap] its own buttons did not come back");
                return false;
            }
            if (!seen || part.base.size() != own.size())
                return false;
        }
        const auto& buttons = buttonsOf(unit.kind);
        for (std::size_t i = 0; i < buttons.size(); ++i) {
            Block block;
            std::memcpy(block.data(), part.base.data() + i * kBlock, kBlock);
            // One for each and no two alike, or this is not what we think.
            if (std::all_of(block.begin(), block.end(), [](std::uint8_t b) { return b == 0; }) ||
                std::any_of(m_does.begin(), m_does.end(), [&](const auto& d) { return d.second == block; })) {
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

private:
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
