// CardsHomeActivity, Settings › Bluetooth (4.7): the switch, the search under it,
// what is near and what is paired, all in the page itself. It was a row that
// opened a window with two tabs. The rows are made again only when something of
// what they say changed (BluetoothPage::said).
// The console only hands over audio devices here; controllers are paired in
// Settings › Controllers (CardsPads.cpp).

#include "cards/CardsHomeActivity.hpp"
#include "bluetooth/BluetoothManager.hpp"
#include "core/DebugLog.hpp"
#include "home/HomeCore.hpp"
#include "widgets/OverlayDialog.hpp"
#include <nxui/core/I18n.hpp>
#include <algorithm>
#include <cstring>

namespace cards {

namespace {
constexpr float kJoinFor = 15.f; // a headset out of reach never answers
const std::array<std::uint8_t, 6> kNobody{};

std::string named(std::string text, const std::string& name) {
    if (const auto at = text.find("{name}"); at != std::string::npos) text.replace(at, 6, name);
    return text;
}

std::array<std::uint8_t, 6> addressOf(const BtmAudioDevice& d) {
    std::array<std::uint8_t, 6> out{};
    std::memcpy(out.data(), &d.addr, out.size());
    return out;
}

BtmAudioDevice deviceOf(const std::array<std::uint8_t, 6>& address) { // all its orders need is the address
    BtmAudioDevice d{};
    std::memcpy(&d.addr, address.data(), address.size());
    return d;
}
} // namespace

void CardsHomeActivity::addBluetoothSettings(SettingsMap& all) {
    CardsSheet::Section s{"Bluetooth", bluetoothRows(), "bluetooth", nxui::Color(0.05f, 0.65f, 0.91f)};
    all["bluetooth"] = std::move(s);
}

std::vector<CardsSheet::Row> CardsHomeActivity::bluetoothRows() {
    using Row = CardsSheet::Row;
    auto& t = nxui::I18n::instance();
    std::vector<Row> rows;
    const auto title = [&](const char* key, const char* text) {
        Row r;
        r.label = t.tr(key, text);
        r.header = true;
        r.enabled = false;
        rows.push_back(std::move(r));
    };
    const auto device = [&](const BluetoothPage::Device& d, int index, bool paired) {
        Row r;
        r.label = d.name;
        r.picture = []() -> const nxui::Texture* { return nullptr; };
        r.pictureIcon = "headphones";
        const bool joining = m_bt.joining == d.address;
        const std::string says = joining ? t.tr("cards.bt_joining", "Connecting") : d.connected ? t.tr("cards.bt_connected", "Connected")
                               : paired ? t.tr("cards.bt_away", "Not connected") : t.tr("cards.bt_pair", "Pair and connect");
        r.subline = [says]() { return says; };
        r.busy = [joining]() { return joining; };
        if (d.connected) {
            r.value = []() { return std::string(" "); };
            r.valueIcon = []() { return std::string("speaker"); };
        }
        r.onA = [this, index, paired]() { bluetoothMenu(index, paired); };
        rows.push_back(std::move(r));
    };
    const auto note = [&](const std::string& label, bool busy) {
        Row r;
        r.label = label;
        r.detail = t.tr("cards.bt_only_audio", "Headphones and speakers. Controllers are paired in Controllers");
        r.busy = [busy]() { return busy; };
        r.enabled = false;
        rows.push_back(std::move(r));
    };

    Row power;
    power.label = "Bluetooth";
    power.detail = t.tr("cards.bt_desc", "Sound on headphones and speakers. Wireless controllers use it too");
    power.toggle = [this]() { return m_bt.on; };
    power.onChange = [this](int) {
        m_core.startBluetooth();
        const bool want = !bluetooth::IsRadioEnabled();
        if (R_FAILED(bluetooth::SetRadioEnabled(want))) {
            showToast(nxui::I18n::instance().tr("cards.bluetooth_failed", "Bluetooth change failed"));
            return;
        }
        m_bt.on = want;
        m_bt.joining = kNobody;
        m_bt.searched = false;
        m_bt.lookAt = m_time + 0.6f; // the radio takes a moment to say so
    };
    rows.push_back(std::move(power));
    if (!m_bt.on)
        return rows;
    Row search;
    search.label = t.tr("cards.bt_search", "Search for devices");
    search.detail = t.tr("cards.bt_search_desc", "Turn on the pairing mode of the headphones or the speaker first");
    search.busy = [this]() { return m_bt.searching; };
    search.onA = [this]() {
        if (bluetooth::IsDiscovering()) {
            bluetooth::StopDiscovery();
        } else {
            m_core.startBluetooth();
            bluetooth::StartDiscovery();
            m_bt.searched = true;
        }
        m_bt.lookAt = -10.f;
    };
    rows.push_back(std::move(search));
    if (m_bt.searching || m_bt.searched) {
        title("cards.bt_near", "Nearby devices");
        for (std::size_t i = 0; i < m_bt.found.size(); ++i)
            device(m_bt.found[i], static_cast<int>(i), false);
        if (m_bt.found.empty())
            note(m_bt.searching ? t.tr("cards.bt_searching", "Searching") : t.tr("cards.bt_none_near", "No device found"), false);
    }
    title("cards.bt_paired", "Paired devices");
    for (std::size_t i = 0; i < m_bt.paired.size(); ++i)
        device(m_bt.paired[i], static_cast<int>(i), true);
    if (m_bt.paired.empty())
        note(m_bt.ready ? t.tr("cards.bt_no_paired", "No paired device") : std::string("..."), false);
    return rows;
}

// A near one is paired and connected at once, as on a phone; one of the console
// asks what to do with it.
void CardsHomeActivity::bluetoothMenu(int index, bool paired) {
    const auto& list = paired ? m_bt.paired : m_bt.found;
    if (index < 0 || index >= static_cast<int>(list.size()))
        return;
    const BluetoothPage::Device d = list[static_cast<std::size_t>(index)];
    const auto join = [this, d]() {
        m_bt.joining = d.address;
        m_bt.joinAt = m_time;
        m_bt.lookAt = -10.f;
        bluetooth::ConnectAudioDevice(deviceOf(d.address));
    };
    if (!paired) {
        if (m_bt.joining == kNobody) join();
        return;
    }
    auto& t = nxui::I18n::instance();
    std::vector<OverlayDialog::ButtonDef> buttons;
    if (d.connected)
        buttons.push_back({t.tr("cards.bt_leave", "Disconnect"), [this, d]() {
            bluetooth::DisconnectAudioDevice(deviceOf(d.address));
            m_bt.lookAt = -10.f;
        }, true});
    else
        buttons.push_back({t.tr("cards.bt_join", "Connect"), join, true});
    buttons.push_back({t.tr("cards.bt_forget", "Remove device"), [this, d]() {
        bluetooth::UnpairAudioDevice(deviceOf(d.address));
        if (m_bt.joining == d.address) m_bt.joining = kNobody;
        m_bt.lookAt = -10.f;
    }, true});
    buttons.push_back({t.tr("button.cancel", "Cancel"), []() {}, true});
    m_audio.playSfx(Sfx::ModalShow);
    m_userSelect->show(d.name, d.connected ? t.tr("cards.bt_connected", "Connected") : t.tr("cards.bt_away", "Not connected"), std::move(buttons), 0, {});
    focusManager().setFocus(m_userSelect.get());
}

void CardsHomeActivity::readBluetooth() {
    auto& b = m_bt;
    auto& t = nxui::I18n::instance();
    b.ready = bluetooth::IsAvailable();
    b.on = bluetooth::IsRadioEnabled();
    b.searching = b.on && bluetooth::IsDiscovering();
    b.paired.clear();
    b.found.clear();
    if (!b.ready)
        return;
    const BtmAudioDevice connected = bluetooth::GetConnectedAudioDevice();
    const auto here = bluetooth::IsDeviceValid(connected) ? addressOf(connected) : kNobody;
    for (const auto& d : bluetooth::ListPairedAudioDevices())
        b.paired.push_back({addressOf(d), bluetooth::DeviceName(d), here != kNobody && addressOf(d) == here});
    std::stable_sort(b.paired.begin(), b.paired.end(), [](const auto& x, const auto& y) { return x.connected && !y.connected; });
    for (const auto& d : bluetooth::ListDiscoveredAudioDevices()) {
        const auto address = addressOf(d);
        if (std::none_of(b.paired.begin(), b.paired.end(), [&](const auto& p) { return p.address == address; }))
            b.found.push_back({address, bluetooth::DeviceName(d), false});
    }
    if (b.joining != kNobody) {
        std::string name;
        for (const auto* list : {&b.found, &b.paired})
            for (const auto& d : *list)
                if (d.address == b.joining) name = d.name;
        if (here == b.joining) {
            b.joining = kNobody;
            showToast(named(t.tr("cards.bt_joined", "{name} connected"), name), "speaker");
        } else if (m_time - b.joinAt > kJoinFor) {
            b.joining = kNobody;
            m_audio.playSfx(Sfx::ToggleOff);
            showToast(named(t.tr("cards.bt_not_joined", "{name} did not answer. It must be on and near"), name), "bluetooth");
        }
    }
    if (bluetooth::DiscoveryFailed()) {
        b.searched = false;
        m_audio.playSfx(Sfx::ToggleOff);
        showToast(t.tr("cards.bt_search_failed", "The search could not start"), "bluetooth");
    }
}

void CardsHomeActivity::pumpBluetoothPage() {
    auto& b = m_bt;
    const bool shown = m_sheet.isSettings() && !m_sheet.isClosing() && m_sheet.sectionKey() == "bluetooth";
    if (!shown) {
        if (b.shown) { // left: nothing goes on looking
            b.shown = b.searched = false;
            bluetooth::StopDiscovery();
        }
        if (b.joining == kNobody)
            return;
    } else if (!b.shown) {
        b.shown = true;
        b.lookAt = -10.f;
        m_core.startBluetoothAsync();
    }
    if (m_time < b.lookAt || (b.lookAt > 0.f && m_time - b.lookAt < 0.25f))
        return;
    b.lookAt = m_time;
    readBluetooth();
    if (!shown)
        return;
    std::string say = std::to_string(b.ready) + std::to_string(b.on) + std::to_string(b.searching) + std::to_string(b.searched);
    for (const auto* list : {&b.found, &b.paired}) {
        say += "|";
        for (const auto& d : *list) say += d.name + (d.connected ? "+" : "-") + (d.address == b.joining ? "*" : "") + "/";
    }
    if (say != b.said && m_sheet.setRows("bluetooth", bluetoothRows()))
        b.said = std::move(say);
}

} // namespace cards
