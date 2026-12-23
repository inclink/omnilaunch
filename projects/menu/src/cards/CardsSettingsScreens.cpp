// CardsHomeActivity, screens of their own opened from Settings (OmniLaunch-Mod,
// Ronda 74): external storage, SteamGridDB and updates. Ronda 76: LocalSend,
// NFC (amiibo) and the screen size on the TV (that one over the whole screen). They open over
// Settings, which stays behind; B goes back to it, HOME closes both. One shape
// for the three: what can be done on the left, what is true now on the right.
// What they do is what Settings already did (eject, format, the key, the
// update); here it is shown whole.

#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsHomeShared.hpp"
#include "cards/CardsMotion.hpp"
#include "core/ButtonGlyph.hpp"
#include "core/DebugLog.hpp"
#include "home/HomeCore.hpp"
#include "home/HomeFrontend.hpp"
#include "localsend/LocalSendServer.hpp"
#include "net/NetService.hpp"
#include "steamgriddb/SteamGridDbManager.hpp"
#include "widgets/OverlayDialog.hpp"
#include <nlohmann/json.hpp>
#include <nxui/core/I18n.hpp>
#include <nxui/core/ThreadPool.hpp>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <mutex>
#include <utility>
#include <switch.h>

namespace cards {

namespace {

constexpr float kNoteFor = 3.f;
constexpr float kRowStep = 66.f, kRowTall = 58.f;
constexpr float kRefreshEvery = 2.f; // the drive, while its screen is open
constexpr float kNoteLine = 30.f, kNotesView = 364.f; // the notes: a line, and how much of them shows
const nxui::Rect kPanel{60.f, 44.f, 1160.f, 622.f};
const nxui::Rect kItems{92.f, 136.f, 500.f, 450.f};
const nxui::Rect kCard{620.f, 136.f, 568.f, 450.f};
constexpr const char* kReleasesUrl = "https://api.github.com/repos/inclink/omnilaunch/releases?per_page=6";

// Updates: what there is to install goes first, over the rows (Ronda 82).
const nxui::Rect kUpdateHead{92.f, 136.f, 500.f, 128.f};

nxui::Rect itemRect(int i, bool underHead) {
    const float top = underHead ? kUpdateHead.bottom() + 16.f : kItems.y;
    return {kItems.x, top + static_cast<float>(i) * kRowStep, kItems.width, kRowTall};
}

std::string mbText(std::uint64_t bytes) {
    char text[32];
    std::snprintf(text, sizeof(text), "%.1f MB", static_cast<double>(bytes) / 1e6);
    return text;
}

// The groups of a version's notes, as the commit writes them: 0 new, 1
// better, 2 fixed, -1 any other line.
int noteGroup(std::string l) {
    if (!l.empty() && l.back() == ':') l.pop_back();
    return l == "Nuevo" || l == "New" ? 0 : l == "Mejorado" || l == "Improved" ? 1 : l == "Corregido" || l == "Fixed" ? 2 : -1;
}

double gigabytes(long long bytes) {
    return static_cast<double>(std::max(0LL, bytes)) / (1024.0 * 1024.0 * 1024.0);
}

std::string gbText(long long bytes) {
    char text[32];
    std::snprintf(text, sizeof(text), "%.1f GB", gigabytes(bytes));
    return text;
}

// As printed on the drive (the same as the format dialogs say).
std::string driveSize(unsigned long long size) {
    char text[32];
    const double gb = static_cast<double>(size) / 1e9;
    std::snprintf(text, sizeof(text), gb >= 1000.0 ? "%.1f TB" : "%.0f GB", gb >= 1000.0 ? gb / 1000.0 : gb);
    return text;
}

int buildOfTag(const std::string& tag) {
    int n = 0;
    bool any = false;
    for (char c : tag) {
        if (c >= '0' && c <= '9') {
            n = std::min(100000000, n * 10 + (c - '0'));
            any = true;
        } else if (any) {
            break;
        }
    }
    return any ? n : 0;
}

// The key is never shown whole: its last four characters, after dots.
std::string maskedKey(const std::string& key) {
    if (key.empty())
        return {};
    const std::string tail = key.size() > 4 ? key.substr(key.size() - 4) : std::string();
    return std::string("\u2022\u2022\u2022\u2022\u2022\u2022\u2022\u2022  ") + tail;
}

void drawSwitch(nxui::Renderer& ren, float x, float cy, bool on, float a) {
    const nxui::Rect pill{x, cy - 16.f, 56.f, 32.f};
    ren.drawRoundedRect(pill, on ? CardsChrome::kGreen.withAlpha(a) : nxui::Color(1.f, 1.f, 1.f, 0.22f * a), 16.f);
    ren.drawCircle({on ? pill.right() - 16.f : pill.x + 16.f, cy}, 12.5f, nxui::Color(1.f, 1.f, 1.f, a), 28);
}

const nxui::Color kDanger{1.f, 0.45f, 0.42f, 1.f};
const nxui::Color kWarn{1.f, 0.72f, 0.30f, 1.f};

constexpr int kTvMost = 5; // underscan 0..5: 100 % .. 95 %, as Nintendo's own screen

int tvUnderscan() {
    SetSysTvSettings tv{};
    if (R_FAILED(setsysGetTvSettings(&tv)))
        return 0;
    return std::clamp(static_cast<int>(tv.underscan), 0, kTvMost);
}

bool setTvUnderscan(int value) {
    SetSysTvSettings tv{};
    if (R_FAILED(setsysGetTvSettings(&tv)))
        return false;
    tv.underscan = static_cast<u32>(std::clamp(value, 0, kTvMost));
    const Result rc = setsysSetTvSettings(&tv);
    DebugLog::log("[screen] tv underscan -> %u rc=0x%X", tv.underscan, rc);
    return R_SUCCEEDED(rc);
}

// A Mii's name (UTF-16) as UTF-8.
std::string fromUtf16(const u16* text, int most) {
    std::string out;
    for (int i = 0; i < most && text[i]; ++i) {
        const unsigned c = text[i];
        if (c < 0x80) {
            out += static_cast<char>(c);
        } else if (c < 0x800) {
            out += static_cast<char>(0xC0 | (c >> 6));
            out += static_cast<char>(0x80 | (c & 0x3F));
        } else if (c < 0xD800 || c > 0xDFFF) {
            out += static_cast<char>(0xE0 | (c >> 12));
            out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (c & 0x3F));
        }
    }
    return out;
}

std::string dateText(int year, int month, int day);

// libnx changed these structs (dates in an NfpDate, the model split in its
// parts): both shapes are read, so the PC check and the Switch build agree.
template <class R> std::string madeText(const R& r) {
    if constexpr (requires { r.first_write_date.year; })
        return dateText(r.first_write_date.year, r.first_write_date.month, r.first_write_date.day);
    else
        return dateText(r.first_write_year, r.first_write_month, r.first_write_day);
}
template <class C> std::string writtenText(const C& c) {
    if constexpr (requires { c.last_write_date.year; })
        return dateText(c.last_write_date.year, c.last_write_date.month, c.last_write_date.day);
    else
        return dateText(c.last_write_year, c.last_write_month, c.last_write_day);
}
template <class M> void modelText(const M& m, std::string& id, int& kind) {
    u8 b[8]{};
    if constexpr (requires { m.nfp_type; }) {
        // As written on the tag: character (3), type, number (2, big-endian), series.
        b[0] = m.character_id[0]; b[1] = m.character_id[1]; b[2] = m.character_id[2];
        b[3] = m.nfp_type;
        const u16 number = m.numbering_id;
        b[4] = static_cast<u8>(number >> 8); b[5] = static_cast<u8>(number & 0xFF);
        b[6] = m.series_id; b[7] = 0x02;
        kind = m.nfp_type;
    } else {
        for (int i = 0; i < 8; ++i) b[i] = m.amiibo_id[i];
        kind = b[3];
    }
    char text[24];
    std::snprintf(text, sizeof(text), "%02X%02X%02X%02X %02X%02X%02X%02X", b[0], b[1], b[2], b[3], b[4], b[5], b[6], b[7]);
    id = text;
}

std::string dateText(int year, int month, int day) {
    if (year <= 0)
        return "\u2014";
    char buf[24];
    std::snprintf(buf, sizeof(buf), "%02d/%02d/%04d", day, month, year);
    return buf;
}

} // namespace

struct CardsHomeActivity::ScreenItem {
    std::string label, value;
    enum class Type { Button, Switch, Stepper } type = Type::Button;
    bool on = false;       // a switch
    bool enabled = true;
    bool danger = false;   // what deletes
    bool opens = false;    // goes on to another screen: ›
    std::string why;       // said when A is pressed while it is off
    int act = 0;
};

struct CardsHomeActivity::SubScreen {
    enum Act {
        // storage
        ActEject, ActFormat, ActUsb3, ActModule,
        // SteamGridDB
        ActType, ActFromSd, ActTest, ActLanguage, ActRemove,
        // updates
        ActUpdate, ActAuto, ActHomebrew,
        // LocalSend (Ronda 76)
        ActLsOpen, ActLsOn, ActLsFor, ActLsAuto, ActLsLed,
        // NFC (Ronda 76)
        ActNfcRead, ActNfcStop,
    };
    // What a worker leaves for the frame; the screen may be gone by then.
    struct Shared {
        std::mutex mutex;
        // storage
        std::atomic<bool> driveBusy{false};
        bool driveRead = false;
        UsbDrive drive;
        bool usb3 = false;
        // SteamGridDB
        std::atomic<bool> keyBusy{false};
        int keyResult = -1; // a SteamGridDbManager::KeyCheck, -1 none yet
        // updates
        std::atomic<bool> notesBusy{false};
        bool notesDone = false, notesFailed = false;
        struct Release { int build; std::string date, body, version; };
        std::vector<Release> releases;
        // LocalSend: the console's address, read once
        std::string ip;
        // NFC: a worker waits for an amiibo and reads it
        enum class Nfc { Idle, Starting, Waiting, Reading, Done, Failed };
        std::atomic<int> nfc{0};
        std::atomic<bool> nfcCancel{false};
        struct Amiibo {
            std::string name, owner, made, written, id;
            int writes = -1, kind = -1; // kind: 0 figure, 1 card, 2 yarn
            bool registered = false;
        } amiibo;
        std::string nfcWhy;
        Result nfcRc = 0;
    };

    SubScreenKind kind = SubScreenKind::Storage;
    std::shared_ptr<Shared> shared; // made in openScreen
    bool open = false, back = false;
    float in = 0.f;
    int focus = 0;
    bool inCard = false;          // updates: the notes have the controller
    bool held = false;            // a dialog or the keyboard has the controller
    std::string note;
    float noteAt = -100.f;
    float readAt = -100.f;        // the drive, last asked
    // SteamGridDB: the test answers for the key it was asked about.
    std::string keyTested;
    enum class Key { Untested, Testing, Good, Bad, Offline } key = Key::Untested;
    // Updates: the notes, laid out once for the card's width.
    struct Line { std::string text; int style; }; // 0 heading, 1 text, 2 a point, 3 its next lines, 10-12 a group
    std::vector<Line> lines;
    bool laidOut = false;
    float scroll = 0.f, scrollTo = 0.f;
    bool touching = false, dragging = false;
    float touchY = 0.f, touchScroll = 0.f;
    // TV size: what it was when opened (B puts it back) and what it is now.
    int tvStart = 0, tvNow = 0;
    int focusCountNfc = -1;       // NFC: the reader's phase last seen
    float tvChangedAt = -100.f;

    void say(const std::string& s, float now) { note = s; noteAt = now; }
};

bool CardsHomeActivity::screenOpen() const { return m_screen && m_screen->open; }

bool CardsHomeActivity::screenShows(SubScreenKind kind) const { return screenOpen() && m_screen->kind == kind; }

void CardsHomeActivity::openScreen(SubScreenKind kind, bool fromSettings) {
    if (screenOpen())
        return;
    m_screen = std::make_shared<SubScreen>();
    SubScreen& s = *m_screen;
    s.shared = std::make_shared<SubScreen::Shared>();
    s.kind = kind;
    s.open = true;
    s.back = fromSettings;
    m_waitRelease = true;
    m_popupBackdropValid = false;
    m_audio.playSfx(Sfx::ModalShow);
    auto shared = s.shared;
    switch (kind) {
    case SubScreenKind::Storage:
        checkUsbModule(); // what "USB module" says, as Settings asks
        break;
    case SubScreenKind::SteamGridDb:
        if (!m_core.config().steamGridDbApiKey.empty())
            testSgdbKey();
        break;
    case SubScreenKind::LocalSend:
        if (R_SUCCEEDED(nifmInitialize(NifmServiceType_User))) {
            u32 ip = 0;
            if (R_SUCCEEDED(nifmGetCurrentIpAddress(&ip)) && ip != 0) {
                char buf[24];
                std::snprintf(buf, sizeof(buf), "%u.%u.%u.%u", ip & 0xFF, (ip >> 8) & 0xFF, (ip >> 16) & 0xFF, (ip >> 24) & 0xFF);
                shared->ip = buf;
            }
            nifmExit();
        }
        break;
    case SubScreenKind::Nfc:
        startNfcRead(); // it starts looking at once
        break;
    case SubScreenKind::TvSize:
        s.tvStart = s.tvNow = tvUnderscan();
        break;
    case SubScreenKind::Updates: {
        const SysUpdateState st = sysUpdateState();
        if (st != SysUpdateState::Downloading && st != SysUpdateState::Ready && st != SysUpdateState::Checking)
            checkSystemUpdate(true);
        // The notes of the last builds (the workflow writes them from the commit).
        if (!m_core.threadPool().acceptingTasks()) {
            shared->notesDone = shared->notesFailed = true;
            break;
        }
        net::NetService* service = &m_core.net();
        shared->notesBusy = true;
        try {
            (void)m_core.threadPool().submit([shared, service]() {
                std::vector<SubScreen::Shared::Release> got;
                bool failed = true;
                try {
                    net::Request req;
                    req.url = kReleasesUrl;
                    req.headers = {"Accept: application/vnd.github+json", "X-GitHub-Api-Version: 2022-11-28",
                                   "User-Agent: Prisma-HOME"};
                    req.maxBytes = 1u << 20;
                    req.waitOnlineMs = 8000;
                    const net::Response res = service->request(req);
                    if (res.ok()) {
                        const auto json = nlohmann::json::parse(res.body);
                        if (json.is_array()) {
                            for (const auto& r : json) {
                                if (!r.is_object()) continue;
                                const int build = buildOfTag(r.value("tag_name", ""));
                                if (build <= 0) continue;
                                const std::string when = r.value("published_at", "");
                                std::string date;
                                if (when.size() >= 10) // 2026-12-18 -> 18/12
                                    date = when.substr(8, 2) + "/" + when.substr(5, 2);
                                const auto text = [&r](const char* key) {
                                    return r.contains(key) && r[key].is_string() ? r[key].get<std::string>() : std::string();
                                };
                                got.push_back({build, date, text("body"), versionOfTitle(text("name"))});
                            }
                            failed = false;
                        }
                    } else {
                        DebugLog::log("[screen] release notes: HTTP %d %s", res.status, res.error.c_str());
                    }
                } catch (const std::exception& e) {
                    DebugLog::log("[screen] release notes: %s", e.what());
                } catch (...) {
                }
                std::sort(got.begin(), got.end(), [](const auto& a, const auto& b) { return a.build > b.build; });
                std::lock_guard<std::mutex> lock(shared->mutex);
                shared->releases = std::move(got);
                shared->notesFailed = failed;
                shared->notesDone = true;
                shared->notesBusy = false;
            });
        } catch (...) {
            shared->notesBusy = false;
            shared->notesDone = shared->notesFailed = true;
        }
        break;
    }
    }
}

void CardsHomeActivity::closeScreen(bool back) {
    if (!screenOpen())
        return;
    SubScreen& s = *m_screen;
    s.open = false;
    s.shared->nfcCancel = true; // a reader waiting for an amiibo lets go
    m_waitRelease = true;
    if (back) {
        m_audio.playSfx(Sfx::ModalHide);
        if (s.back)
            reopenSettings(); // what changed shows there too
    }
}

void CardsHomeActivity::testSgdbKey() {
    if (!m_screen)
        return;
    SubScreen& s = *m_screen;
    const std::string key = m_core.config().steamGridDbApiKey;
    if (key.empty() || s.shared->keyBusy || !m_core.threadPool().acceptingTasks())
        return;
    auto shared = s.shared;
    {
        std::lock_guard<std::mutex> lock(shared->mutex);
        shared->keyResult = -1;
    }
    shared->keyBusy = true;
    s.keyTested = key;
    s.key = SubScreen::Key::Testing;
    try {
        (void)m_core.threadPool().submit([shared, key]() {
            const auto result = SteamGridDbManager::checkKey(key);
            std::lock_guard<std::mutex> lock(shared->mutex);
            shared->keyResult = static_cast<int>(result);
            shared->keyBusy = false;
        });
    } catch (...) {
        shared->keyBusy = false;
        s.key = SubScreen::Key::Untested;
    }
}

void CardsHomeActivity::updateScreen(float dt) {
    if (!m_screen)
        return;
    SubScreen& s = *m_screen;
    if (!s.open) {
        if (s.in <= 0.f)
            m_screen.reset(); // faded out
        return;
    }
    const bool dialog = (m_userSelect && m_userSelect->isActive()) || (m_text && m_text->isActive());
    if (s.held && !dialog) {
        s.held = false;
        m_waitRelease = true; // the press that closed it
    }
    auto& shared = *s.shared;
    switch (s.kind) {
    case SubScreenKind::Storage:
        // Read away from the frame, now and then: it changes when the drive comes or goes.
        if (!shared.driveBusy && m_time - s.readAt >= kRefreshEvery && m_core.threadPool().acceptingTasks()) {
            s.readAt = m_time;
            auto keep = s.shared;
            keep->driveBusy = true;
            try {
                (void)m_core.threadPool().submit([keep]() {
                    const UsbDrive drive = usbDrive();
                    const bool usb3 = usb3Enabled();
                    std::lock_guard<std::mutex> lock(keep->mutex);
                    keep->drive = drive;
                    keep->usb3 = usb3;
                    keep->driveRead = true;
                    keep->driveBusy = false;
                });
            } catch (...) {
                keep->driveBusy = false;
            }
        }
        break;
    case SubScreenKind::SteamGridDb: {
        const std::string& key = m_core.config().steamGridDbApiKey;
        if (key != s.keyTested && s.key != SubScreen::Key::Testing) {
            s.key = SubScreen::Key::Untested; // another key: what was said no longer applies
            s.keyTested.clear();
        }
        if (s.key == SubScreen::Key::Testing && !shared.keyBusy) {
            int result;
            {
                std::lock_guard<std::mutex> lock(shared.mutex);
                result = shared.keyResult;
            }
            using K = SteamGridDbManager::KeyCheck;
            s.key = result == static_cast<int>(K::Good) ? SubScreen::Key::Good
                  : result == static_cast<int>(K::Bad) ? SubScreen::Key::Bad
                  : result < 0 ? SubScreen::Key::Untested : SubScreen::Key::Offline;
            if (s.keyTested != key)
                s.key = SubScreen::Key::Untested;
            else if (s.key == SubScreen::Key::Good)
                m_audio.playSfx(Sfx::ConfirmPositive);
            else if (s.key == SubScreen::Key::Bad)
                m_audio.playSfx(Sfx::ToggleOff);
        }
        break;
    }
    case SubScreenKind::Updates:
        if (!s.dragging)
            s.scroll += (s.scrollTo - s.scroll) * (1.f - std::exp(-dt * 16.f));
        break;
    case SubScreenKind::Nfc: {
        // The reader's end, said once.
        using N = SubScreen::Shared::Nfc;
        const int phase = shared.nfc.load();
        if (phase != s.focusCountNfc) {
            if (phase == static_cast<int>(N::Done))
                m_audio.playSfx(Sfx::ConfirmPositive);
            else if (phase == static_cast<int>(N::Failed) && s.focusCountNfc >= 0)
                m_audio.playSfx(Sfx::ToggleOff);
            s.focusCountNfc = phase;
        }
        break;
    }
    case SubScreenKind::LocalSend:
    case SubScreenKind::TvSize:
        break;
    }
}

// Ronda 76: waits for an amiibo on any controller that reads them (the right
// Joy-Con's stick, the Pro Controller's mark) and reads what it says about
// itself. Only reads: nothing is written to it.
void CardsHomeActivity::startNfcRead() {
    if (!m_screen)
        return;
    auto shared = m_screen->shared;
    using N = SubScreen::Shared::Nfc;
    const int phase = shared->nfc.load();
    if (phase == static_cast<int>(N::Starting) || phase == static_cast<int>(N::Waiting) || phase == static_cast<int>(N::Reading))
        return;
    if (!m_core.threadPool().acceptingTasks())
        return;
    shared->nfcCancel = false;
    shared->nfc = static_cast<int>(N::Starting);
    try {
        (void)m_core.threadPool().submit([shared]() {
            auto fail = [&shared](const char* why, Result rc) {
                DebugLog::log("[nfc] %s rc=0x%X", why, rc);
                std::lock_guard<std::mutex> lock(shared->mutex);
                shared->nfcWhy = why;
                shared->nfcRc = rc;
                shared->nfc = static_cast<int>(N::Failed);
            };
            Result rc = nfpInitialize(NfpServiceType_User);
            if (R_FAILED(rc))
                rc = nfpInitialize(NfpServiceType_System);
            if (R_FAILED(rc))
                return fail("init", rc);
            NfcDeviceHandle handles[4]{};
            s32 total = 0;
            for (int i = 0; i < 20 && total <= 0 && !shared->nfcCancel; ++i) { // a controller may take a moment
                rc = nfpListDevices(&total, handles, 4);
                if (total <= 0)
                    svcSleepThread(100'000'000);
            }
            total = std::clamp<s32>(total, 0, 4);
            if (total <= 0) {
                nfpExit();
                return fail(shared->nfcCancel ? "cancelled" : "no reader", rc);
            }
            int started = 0;
            for (s32 i = 0; i < total; ++i)
                if (R_SUCCEEDED(nfpStartDetection(&handles[i])))
                    ++started;
            if (started == 0) {
                nfpExit();
                return fail("detection", rc);
            }
            shared->nfc = static_cast<int>(N::Waiting);
            int found = -1;
            for (int tick = 0; tick < 300 && found < 0 && !shared->nfcCancel; ++tick) { // 30 s
                for (s32 i = 0; i < total && found < 0; ++i) {
                    NfpDeviceState st = NfpDeviceState_Initialized;
                    if (R_SUCCEEDED(nfpGetDeviceState(&handles[i], &st)) && st == NfpDeviceState_TagFound)
                        found = static_cast<int>(i);
                }
                if (found < 0)
                    svcSleepThread(100'000'000);
            }
            auto stop = [&]() {
                for (s32 i = 0; i < total; ++i)
                    nfpStopDetection(&handles[i]);
                nfpExit();
            };
            if (found < 0) {
                stop();
                return fail(shared->nfcCancel ? "cancelled" : "timeout", 0);
            }
            shared->nfc = static_cast<int>(N::Reading);
            const NfcDeviceHandle& h = handles[found];
            rc = nfpMount(&h, NfpDeviceType_Amiibo, NfpMountTarget_All);
            if (R_FAILED(rc)) {
                stop();
                return fail("not an amiibo", rc);
            }
            SubScreen::Shared::Amiibo got;
            NfpRegisterInfo reg{};
            if (R_SUCCEEDED(nfpGetRegisterInfo(&h, &reg))) {
                got.registered = true;
                std::size_t len = 0; // no strnlen: the Switch build is strict C++
                while (len < sizeof(reg.amiibo_name) && reg.amiibo_name[len]) ++len;
                got.name = std::string(reg.amiibo_name, len);
                u16 owner[11]{}; // copied out: the struct is packed
                std::memcpy(owner, &reg.mii.mii_name, std::min(sizeof(owner), sizeof(reg.mii.mii_name)));
                got.owner = fromUtf16(owner, 10);
                got.made = madeText(reg);
            }
            NfpCommonInfo common{};
            if (R_SUCCEEDED(nfpGetCommonInfo(&h, &common))) {
                got.written = writtenText(common);
                got.writes = common.write_counter;
            }
            NfpModelInfo model{};
            if (R_SUCCEEDED(nfpGetModelInfo(&h, &model)))
                modelText(model, got.id, got.kind);
            nfpUnmount(&h);
            stop();
            DebugLog::log("[nfc] read: registered=%d kind=%d", got.registered ? 1 : 0, got.kind);
            std::lock_guard<std::mutex> lock(shared->mutex);
            shared->amiibo = std::move(got);
            shared->nfc = static_cast<int>(N::Done);
        });
    } catch (...) {
        shared->nfc = static_cast<int>(N::Idle);
    }
}

void CardsHomeActivity::screenItems(std::vector<ScreenItem>& out) {
    out.clear();
    if (!m_screen)
        return;
    SubScreen& s = *m_screen;
    auto& t = nxui::I18n::instance();
    using Act = SubScreen::Act;
    using Type = ScreenItem::Type;
    auto add = [&out](ScreenItem item) { out.push_back(std::move(item)); };
    switch (s.kind) {
    case SubScreenKind::Storage: {
        UsbDrive drive;
        bool read, usb3;
        {
            std::lock_guard<std::mutex> lock(s.shared->mutex);
            drive = s.shared->drive;
            read = s.shared->driveRead;
            usb3 = s.shared->usb3;
        }
        const std::string none = t.tr("cards.usb_not_there", "External storage not connected.");
        ScreenItem eject;
        eject.label = t.tr("cards.usb_eject_short", "Eject");
        eject.act = Act::ActEject;
        eject.enabled = read && drive.count > 0 && m_ejectAskedAt < 0.f;
        eject.why = m_ejectAskedAt >= 0.f ? t.tr("cards.usb_ejecting", "Ejecting...") : none;
        add(eject);
        ScreenItem format;
        format.label = t.tr("cards.usb_format_short", "Format");
        format.act = Act::ActFormat;
        format.danger = true;
        format.enabled = read && drive.needsFormat && m_formatAskedAt < 0.f;
        format.value = format.enabled ? t.tr("cards.usb_format_all", "Deletes everything") : std::string();
        format.why = m_formatAskedAt >= 0.f ? t.tr("cards.usb_formatting_short", "Formatting...")
                   : drive.count > 0 && drive.module < 2 ? t.tr("cards.usbmod_needed", "Requires the new USB module")
                   : drive.count > 0 ? t.tr("cards.usb_format_only", "Only FAT32 or one that cannot be read")
                                     : none;
        add(format);
        ScreenItem fast;
        fast.label = t.tr("cards.usb3", "USB 3.0");
        fast.act = Act::ActUsb3;
        fast.type = Type::Switch;
        fast.on = usb3;
        fast.enabled = read && (usb3 || drive.module >= 2);
        fast.why = t.tr("cards.usbmod_needed", "Requires the new USB module");
        add(fast);
        ScreenItem module;
        module.label = t.tr("cards.usbmod", "USB module");
        module.value = usbModuleText();
        module.act = Act::ActModule;
        module.opens = true;
        add(module);
        break;
    }
    case SubScreenKind::SteamGridDb: {
        const bool has = !m_core.config().steamGridDbApiKey.empty();
        ScreenItem type;
        type.label = has ? t.tr("cards.sgdb_type_new", "Enter a new key") : t.tr("cards.sgdb_type", "Enter the key");
        type.act = Act::ActType;
        add(type);
        ScreenItem sd;
        sd.label = t.tr("cards.sgdb_from_sd", "Read from the micro SD card");
        sd.act = Act::ActFromSd;
        add(sd);
        ScreenItem test;
        test.label = t.tr("cards.sgdb_test", "Test the key");
        test.act = Act::ActTest;
        test.enabled = has && s.key != SubScreen::Key::Testing;
        test.why = has ? t.tr("cards.sgdb_testing", "Testing...") : t.tr("cards.sgdb_no_key", "No key saved");
        add(test);
        ScreenItem lang;
        lang.label = t.tr("settings.steamgriddb.language", "Search language");
        lang.value = sgdbLanguageName(m_core.config().steamGridDbLanguage);
        lang.type = Type::Stepper;
        lang.act = Act::ActLanguage;
        add(lang);
        ScreenItem remove;
        remove.label = t.tr("cards.sgdb_remove", "Remove the key");
        remove.act = Act::ActRemove;
        remove.danger = true;
        remove.enabled = has;
        remove.why = t.tr("cards.sgdb_no_key", "No key saved");
        add(remove);
        break;
    }
    case SubScreenKind::Updates: {
        const SysUpdateState st = sysUpdateState();
        const int latest = sysUpdateLatest();
        ScreenItem update;
        update.act = Act::ActUpdate;
        if (st == SysUpdateState::Checking) {
            update.label = t.tr("cards.sysupd_checking", "Checking...");
            update.enabled = false;
            update.why = update.label;
        } else if (st == SysUpdateState::Downloading) {
            update.label = t.tr("cards.sysupd_downloading", "Downloading update...");
            update.enabled = false;
            update.why = t.tr("cards.sysupd_downloading", "Downloading update...");
        } else if (st == SysUpdateState::Ready) {
            update.label = t.tr("cards.sysupd_ready", "Ready: restarting");
            update.enabled = false;
            update.why = update.label;
        } else if (st == SysUpdateState::Checked && latest > localBuild()) {
            update.label = t.tr("cards.sysupd_install", "Download and install");
        } else {
            update.label = t.tr("cards.sysupd_check", "Check for updates");
        }
        add(update);
        ScreenItem autoChk;
        autoChk.label = t.tr("cards.sysupd_auto", "Look for updates at start");
        autoChk.type = Type::Switch;
        autoChk.on = m_core.config().cards.autoUpdateCheck;
        autoChk.act = Act::ActAuto;
        add(autoChk);
        ScreenItem hb;
        hb.label = t.tr("cards.hb_title", "Homebrew updates");
        const int n = homebrewUpdateCount();
        hb.value = n > 0 ? std::to_string(n) : std::string();
        hb.opens = true;
        hb.act = Act::ActHomebrew;
        add(hb);
        break;
    }
    case SubScreenKind::LocalSend: {
        const auto& c = m_core.config();
        ScreenItem open;
        open.label = t.tr("cards.ls_open", "Receive files now");
        open.act = Act::ActLsOpen;
        open.opens = true;
        add(open);
        ScreenItem on;
        on.label = t.tr("cards.ls_background", "Receive in the background");
        on.type = Type::Switch;
        on.on = c.receiveInBackground;
        on.act = Act::ActLsOn;
        add(on);
        ScreenItem stay;
        stay.label = t.tr("cards.receive_for", "Stays on");
        stay.type = Type::Stepper;
        stay.value = c.receiveBgMinutes <= 0 ? t.tr("cards.receive_always", "Always") : std::to_string(c.receiveBgMinutes) + " min";
        stay.act = Act::ActLsFor;
        add(stay);
        ScreenItem autoOk;
        autoOk.label = t.tr("cards.receive_auto", "Accept automatically");
        autoOk.type = Type::Switch;
        autoOk.on = c.receiveAutoAccept;
        autoOk.act = Act::ActLsAuto;
        add(autoOk);
        ScreenItem led;
        led.label = t.tr("cards.receive_led", "HOME button light");
        led.type = Type::Switch;
        led.on = c.receiveLed;
        led.act = Act::ActLsLed;
        add(led);
        break;
    }
    case SubScreenKind::Nfc: {
        using N = SubScreen::Shared::Nfc;
        const auto phase = static_cast<N>(s.shared->nfc.load());
        const bool busy = phase == N::Starting || phase == N::Waiting || phase == N::Reading;
        ScreenItem read;
        read.label = busy ? t.tr("cards.nfc_stop", "Stop") : phase == N::Done ? t.tr("cards.nfc_again", "Read another")
                                                                            : t.tr("cards.nfc_read", "Read an amiibo");
        read.act = busy ? Act::ActNfcStop : Act::ActNfcRead;
        add(read);
        break;
    }
    case SubScreenKind::TvSize:
        break;
    }
}

void CardsHomeActivity::runScreenItem(int index, int dir) {
    if (!m_screen)
        return;
    const auto keep = m_screen; // what it runs may close it
    SubScreen& s = *keep;
    std::vector<ScreenItem> items;
    screenItems(items);
    if (index < 0 || index >= static_cast<int>(items.size()))
        return;
    const ScreenItem& item = items[static_cast<std::size_t>(index)];
    auto& t = nxui::I18n::instance();
    using Act = SubScreen::Act;
    if (!item.enabled) {
        if (!item.why.empty())
            s.say(item.why, m_time);
        m_audio.playSfx(Sfx::ToggleOff);
        return;
    }
    switch (item.act) {
    case Act::ActEject:
        ejectUsb(); // says how it went at the top
        s.readAt = -100.f;
        break;
    case Act::ActFormat:
        askFormatUsb(); // two questions, the second with Cancel first
        break;
    case Act::ActUsb3:
        askUsb3();
        s.readAt = m_time - kRefreshEvery + 0.5f;
        break;
    case Act::ActModule:
        // As from Settings: the module's questions come with the HOME in front.
        closeScreen();
        m_sheet.close();
        askUsbModule();
        break;
    case Act::ActType:
        m_audio.playSfx(Sfx::Activate);
        // Empty: the saved key is never written back out.
        requestText(t.tr("cards.art_sgdb_key", "SteamGridDB API key"),
                    t.tr("cards.art_sgdb_key_desc", "Free at steamgriddb.com (Preferences > API)"), std::string(),
                    [this](const std::string& entered) {
                        std::string key;
                        for (char c : entered)
                            if (!std::isspace(static_cast<unsigned char>(c))) key += c;
                        if (key.empty())
                            return; // nothing typed: the old key stays
                        saveSgdbKey(key);
                        testSgdbKey();
                    }, 64);
        break;
    case Act::ActFromSd: {
        const std::string before = m_core.config().steamGridDbApiKey;
        loadSgdbKeyFromSd(); // says itself if the file has no key
        if (m_core.config().steamGridDbApiKey != before || !before.empty())
            testSgdbKey();
        break;
    }
    case Act::ActTest:
        m_audio.playSfx(Sfx::Activate);
        testSgdbKey();
        break;
    case Act::ActLanguage: {
        auto& c = m_core.config();
        c.steamGridDbLanguage = sgdbLanguageStep(c.steamGridDbLanguage, dir);
        saveConfig("cards steamgriddb language");
        m_audio.playSfx(Sfx::Navigate);
        break;
    }
    case Act::ActRemove:
        if (!m_userSelect)
            break;
        m_audio.playSfx(Sfx::ModalShow);
        m_userSelect->show(t.tr("cards.sgdb_remove_title", "Remove the key?"),
                           t.tr("cards.sgdb_remove_body", "Logos will no longer download."),
                           {{t.tr("button.cancel", "Cancel"), []() {}, true},
                            {t.tr("cards.sgdb_remove_go", "Remove"), [this]() { saveSgdbKey(""); }, true}},
                           0, {});
        focusManager().setFocus(m_userSelect.get());
        break;
    case Act::ActUpdate: {
        const SysUpdateState st = sysUpdateState();
        if (st == SysUpdateState::Checked && sysUpdateLatest() > localBuild()) {
            m_audio.playSfx(Sfx::Activate);
            startSystemUpdate();
        } else {
            m_audio.playSfx(Sfx::Activate);
            checkSystemUpdate(true);
        }
        break;
    }
    case Act::ActAuto: {
        auto& c = m_core.config().cards;
        c.autoUpdateCheck = !c.autoUpdateCheck;
        saveConfig("cards auto update");
        m_audio.playSfx(c.autoUpdateCheck ? Sfx::Activate : Sfx::ToggleOff);
        break;
    }
    case Act::ActHomebrew:
        closeScreen();
        openHomebrewUpdates();
        break;
    case Act::ActLsOpen:
        // Its screen opens over the HOME, as from its tile.
        closeScreen();
        m_sheet.close();
        openReceive();
        break;
    case Act::ActLsOn:
        toggleReceive(); // says it at the top, as from the tile
        break;
    case Act::ActLsFor: {
        auto& cfg = m_core.config();
        static const int kSteps[] = {0, 5, 15, 30}; // 0 always
        int cur = 0;
        for (int i = 0; i < 4; ++i)
            if (cfg.receiveBgMinutes == kSteps[i]) cur = i;
        cfg.receiveBgMinutes = kSteps[(cur + (dir < 0 ? 3 : 1)) % 4];
        if (cfg.receiveInBackground)
            cfg.receiveBgUntil = cfg.receiveBgMinutes > 0
                ? static_cast<std::int64_t>(std::time(nullptr)) + cfg.receiveBgMinutes * 60 : 0;
        m_audio.playSfx(Sfx::Navigate);
        saveConfig("cards receive time");
        break;
    }
    case Act::ActLsAuto: {
        auto& cfg = m_core.config();
        cfg.receiveAutoAccept = !cfg.receiveAutoAccept;
        m_audio.playSfx(cfg.receiveAutoAccept ? Sfx::Activate : Sfx::ToggleOff);
        saveConfig("cards receive auto");
        break;
    }
    case Act::ActLsLed: {
        auto& cfg = m_core.config();
        cfg.receiveLed = !cfg.receiveLed;
        m_audio.playSfx(cfg.receiveLed ? Sfx::Activate : Sfx::ToggleOff);
        saveConfig("cards receive led");
        break;
    }
    case Act::ActNfcRead:
        m_audio.playSfx(Sfx::Activate);
        s.focusCountNfc = -1;
        startNfcRead();
        break;
    case Act::ActNfcStop:
        s.shared->nfcCancel = true;
        m_audio.playSfx(Sfx::ModalHide);
        break;
    default: break;
    }
}

// Ronda 76: the screen size on the TV, as Nintendo's own: the whole screen
// with an arrow in each corner; it grows or shrinks until they all show.
void CardsHomeActivity::handleTvSizeInput(nxui::Input& in) {
    using B = nxui::Button;
    SubScreen& s = *m_screen;
    const bool docked = appletGetOperationMode() == AppletOperationMode_Console;
    const bool bigger = in.isStep(B::DUp) || in.isStep(B::LStickU) || in.isStep(B::DRight) || in.isStep(B::LStickR);
    const bool smaller = in.isStep(B::DDown) || in.isStep(B::LStickD) || in.isStep(B::DLeft) || in.isStep(B::LStickL);
    if (docked && (bigger || smaller)) {
        const int to = std::clamp(s.tvNow + (smaller ? 1 : -1), 0, kTvMost);
        if (to != s.tvNow && setTvUnderscan(to)) {
            s.tvNow = to;
            s.tvChangedAt = m_time;
            m_audio.playSfx(Sfx::Navigate);
        } else {
            m_audio.playSfx(Sfx::ToggleOff); // at an end
        }
    }
    if (in.isDown(B::A) || (in.touchUp() && !docked)) {
        m_audio.playSfx(docked ? Sfx::ConfirmPositive : Sfx::ModalHide);
        closeScreen(true);
    } else if (in.isDown(B::B)) {
        if (s.tvNow != s.tvStart)
            setTvUnderscan(s.tvStart); // as it was
        closeScreen(true);
    }
}

void CardsHomeActivity::drawTvSize(nxui::Renderer& ren, float a) {
    SubScreen& s = *m_screen;
    auto& t = nxui::I18n::instance();
    auto& tf = m_chrome.titleFont();
    auto& lf = m_chrome.labelFont();
    auto& sf = m_chrome.smallFont();
    const nxui::Color white = CardsChrome::kWhite;
    const bool docked = appletGetOperationMode() == AppletOperationMode_Console;
    auto centred = [&](nxui::Font& f, const std::string& str, float cy, const nxui::Color& c) {
        m_chrome.textMid(ren, f, str, 640.f - f.measure(str).x * 0.5f, cy, c);
    };
    ren.drawRect({0.f, 0.f, 1280.f, 720.f}, {0.04f, 0.05f, 0.08f, 0.96f * a});
    if (docked) {
        // The edge of the picture, and an arrow in each corner pointing out.
        const nxui::Color line = CardsChrome::accent(a);
        ren.drawRectOutline({3.f, 3.f, 1274.f, 714.f}, line, 4.f);
        const float k = 46.f;
        const nxui::Vec2 corners[4] = {{4.f, 4.f}, {1276.f, 4.f}, {4.f, 716.f}, {1276.f, 716.f}};
        for (int i = 0; i < 4; ++i) {
            const float sx = i % 2 == 0 ? 1.f : -1.f, sy = i < 2 ? 1.f : -1.f;
            const nxui::Vec2 c = corners[i];
            ren.drawTriangle(c, {c.x + sx * k, c.y}, {c.x, c.y + sy * k}, white.withAlpha(a));
            ren.drawLine({c.x + sx * 18.f, c.y + sy * 18.f}, {c.x + sx * 70.f, c.y + sy * 70.f}, white.withAlpha(a), 6.f);
        }
    }
    centred(tf, t.tr("cards.tv_size", "Screen size"), 250.f, white.withAlpha(a));
    if (!docked) {
        centred(sf, t.tr("cards.tv_size_dock", "Put the console in the dock to adjust it on the TV"), 330.f, white.withAlpha(0.8f * a));
    } else {
        const std::string value = std::to_string(100 - s.tvNow) + " %";
        const float pop = std::clamp((m_time - s.tvChangedAt) / 0.25f, 0.f, 1.f);
        centred(tf, value, 330.f - 6.f * (1.f - pop), white.withAlpha(a));
        // Six steps, the one in use lit.
        for (int i = 0; i <= kTvMost; ++i) {
            const float x = 640.f + (static_cast<float>(i) - 2.5f) * 34.f;
            const bool on = kTvMost - i == s.tvNow;
            ren.drawCircle({x, 380.f}, on ? 8.f : 5.f, on ? CardsChrome::accent(a) : white.withAlpha(0.35f * a), 20);
        }
        centred(sf, t.tr("cards.tv_size_hint", "Adjust until the four arrows show whole on the TV"), 440.f, white.withAlpha(0.8f * a));
        centred(sf, t.tr("cards.tv_size_note", "Applies to the whole console"), 474.f, white.withAlpha(0.5f * a));
    }
    std::vector<ui::glyph::ActionHint> hints;
    if (docked) {
        hints.push_back({ui::glyph::dpad(), t.tr("hint.change", "Change")});
        hints.push_back({ui::glyph::button(nxui::Button::A), t.tr("hint.save", "Save")});
        hints.push_back({ui::glyph::button(nxui::Button::B), t.tr("button.cancel", "Cancel")});
    } else {
        hints.push_back({ui::glyph::button(nxui::Button::B), t.tr("hint.back", "Back")});
    }
    ui::glyph::drawHintBar(ren, m_fontIcons, sf, hints, 1200.f, 660.f, a);
    (void)lf;
}

void CardsHomeActivity::handleScreenInput(nxui::Input& in) {
    using B = nxui::Button;
    const auto keep = m_screen;
    SubScreen& s = *keep;
    if ((m_userSelect && m_userSelect->isActive()) || (m_text && m_text->isActive())) {
        s.held = true; // a question or the keyboard over the screen
        return;
    }
    if (s.held)
        return; // updateScreen lets go once it has closed
    if (m_waitRelease) {
        if (!home::anyInputHeld(in))
            m_waitRelease = false;
        return;
    }
    if (s.kind == SubScreenKind::TvSize) {
        handleTvSizeInput(in);
        return;
    }
    std::vector<ScreenItem> items;
    screenItems(items);
    const int n = static_cast<int>(items.size());
    const bool up = in.isStep(B::DUp) || in.isStep(B::LStickU), down = in.isStep(B::DDown) || in.isStep(B::LStickD);
    const bool left = in.isStep(B::DLeft) || in.isStep(B::LStickL), right = in.isStep(B::DRight) || in.isStep(B::LStickR);
    const bool tap = in.touchUp();
    const float tx = in.touchX(), ty = in.touchY();
    const bool notes = s.kind == SubScreenKind::Updates;
    const float maxScroll = std::max(0.f, static_cast<float>(s.lines.size()) * kNoteLine - kNotesView);

    // A finger: a row, the notes dragged, or out of the window.
    if (in.touchDown()) {
        s.touching = notes && kCard.contains(tx, ty);
        s.dragging = false;
        s.touchY = ty;
        s.touchScroll = s.scroll;
    } else if (s.touching && in.isTouching()) {
        if (std::abs(ty - s.touchY) > 12.f)
            s.dragging = true;
        if (s.dragging)
            s.scroll = s.scrollTo = std::clamp(s.touchScroll + s.touchY - ty, 0.f, maxScroll);
    }
    if (tap) {
        const bool dragged = s.dragging;
        s.touching = s.dragging = false;
        if (dragged)
            return;
        for (int i = 0; i < n; ++i)
            if (itemRect(i, s.kind == SubScreenKind::Updates).contains(tx, ty)) {
                s.focus = i;
                s.inCard = false;
                const ScreenItem& it = items[static_cast<std::size_t>(i)];
                // A stepper's two halves step back and forth.
                const int dir = it.type == ScreenItem::Type::Stepper && tx < itemRect(i, s.kind == SubScreenKind::Updates).x + itemRect(i, s.kind == SubScreenKind::Updates).width * 0.5f ? -1 : 1;
                runScreenItem(i, dir);
                return;
            }
        if (!kPanel.contains(tx, ty))
            closeScreen(true);
        return;
    }

    if (s.inCard) {
        if (up)
            s.scrollTo = std::max(0.f, s.scrollTo - 60.f);
        else if (down)
            s.scrollTo = std::min(maxScroll, s.scrollTo + 60.f);
        if (left || in.isDown(B::B) || in.isDown(B::A)) {
            s.inCard = false;
            m_audio.playSfx(Sfx::Navigate);
        }
        return;
    }
    if (n > 0)
        s.focus = std::clamp(s.focus, 0, n - 1);
    int to = s.focus;
    if (down && to + 1 < n) ++to;
    if (up && to > 0) --to;
    if (to != s.focus) {
        s.focus = to;
        s.noteAt = -100.f;
        m_audio.playSfx(Sfx::Navigate);
    }
    const ScreenItem* it = n > 0 ? &items[static_cast<std::size_t>(s.focus)] : nullptr;
    if (it && it->type == ScreenItem::Type::Stepper && (left || right)) {
        runScreenItem(s.focus, left ? -1 : 1);
        return;
    }
    if (notes && right && !s.lines.empty()) {
        s.inCard = true; // the notes, to read them
        m_audio.playSfx(Sfx::Navigate);
        return;
    }
    // The right stick reads the notes from anywhere.
    if (notes && std::abs(in.rightStickY()) > 0.3f)
        s.scrollTo = std::clamp(s.scrollTo - in.rightStickY() * 14.f, 0.f, maxScroll);
    if (in.isDown(B::B))
        closeScreen(true);
    else if (in.isDown(B::A) && it)
        runScreenItem(s.focus, 1);
}

void CardsHomeActivity::drawScreen(nxui::Renderer& ren) {
    if (!m_screen)
        return;
    SubScreen& s = *m_screen;
    const float a = motion::step(s.in, s.open);
    if (a <= 0.f)
        return;
    auto& t = nxui::I18n::instance();
    auto& tf = m_chrome.titleFont();
    auto& lf = m_chrome.labelFont();
    auto& sf = m_chrome.smallFont();
    const nxui::Color white = CardsChrome::kWhite;
    const nxui::Color soft(0.80f, 0.83f, 0.90f, 1.f);
    const float rise = (1.f - a) * 20.f;
    const float pulse = 0.8f + 0.2f * std::sin(m_time * 5.f);
    auto lowered = [rise](nxui::Rect r) { r.y += rise; return r; };
    auto centred = [&](nxui::Font& f, const std::string& str, float cx, float cy, const nxui::Color& c) {
        m_chrome.textMid(ren, f, str, cx - f.measure(str).x * 0.5f, cy, c);
    };
    auto rightText = [&](nxui::Font& f, const std::string& str, float right, float cy, const nxui::Color& c) {
        m_chrome.textMid(ren, f, str, right - f.measure(str).x, cy, c);
    };
    if (s.kind == SubScreenKind::TvSize) {
        drawTvSize(ren, a);
        return;
    }
    const nxui::Rect panel = lowered(kPanel);
    drawGlassCard(ren, panel, 32.f, a);

    // Title, and the line under it: a note for a moment, or what is going on.
    std::string titleText;
    switch (s.kind) {
    case SubScreenKind::Storage: titleText = t.tr("cards.usb_storage", "External storage"); break;
    case SubScreenKind::SteamGridDb: titleText = "SteamGridDB"; break;
    case SubScreenKind::LocalSend: titleText = "LocalSend"; break;
    case SubScreenKind::Nfc: titleText = t.tr("cards.nfc_title", "amiibo (NFC)"); break;
    default: titleText = t.tr("cards.set_updates", "Updates"); break;
    }
    m_chrome.textMid(ren, tf, titleText, panel.x + 34.f, panel.y + 34.f, white.withAlpha(a));
    std::string line;
    if (m_time - s.noteAt < kNoteFor)
        line = s.note;
    else if (s.kind == SubScreenKind::Storage && m_formatAskedAt >= 0.f)
        line = t.tr("cards.usb_formatting", "Formatting. Do not disconnect the external storage");
    else if (s.kind == SubScreenKind::Storage && m_ejectAskedAt >= 0.f)
        line = t.tr("cards.usb_ejecting", "Ejecting...");
    if (!line.empty())
        m_chrome.textMarquee(ren, sf, line, panel.x + 34.f, panel.y + 68.f, 1090.f, soft.withAlpha(0.9f * a));

    // Left: what can be done.
    std::vector<ScreenItem> items;
    screenItems(items);
    const int n = static_cast<int>(items.size());
    for (int i = 0; i < n; ++i) {
        const ScreenItem& it = items[static_cast<std::size_t>(i)];
        const nxui::Rect r = lowered(itemRect(i, s.kind == SubScreenKind::Updates));
        const bool sel = s.focus == i && !s.inCard;
        const float ia = a * (it.enabled ? 1.f : 0.42f);
        ren.drawRoundedRect(r, {1.f, 1.f, 1.f, (sel ? 0.18f : 0.07f) * a}, 18.f);
        if (sel)
            ren.drawRoundedRectOutline(r.expanded(2.f), CardsChrome::accent(pulse * a), 20.f, 2.5f);
        const float cy = r.y + r.height * 0.5f;
        float end = r.right() - 20.f;
        if (it.type == ScreenItem::Type::Switch) {
            drawSwitch(ren, r.right() - 76.f, cy, it.on, ia);
            end = r.right() - 92.f;
        } else if (it.type == ScreenItem::Type::Stepper) {
            // ‹ value ›, as in Settings
            const nxui::Color arrow = sel ? CardsChrome::accent(ia) : white.withAlpha(0.55f * ia);
            const std::string v = m_chrome.fit(sf, it.value, 190.f);
            const float vw = sf.measure(v).x;
            rightText(lf, "\u203A", end, cy - 2.f, arrow);
            end -= lf.measure("\u203A").x + 10.f;
            rightText(sf, v, end, cy, white.withAlpha(ia));
            end -= vw + 10.f;
            rightText(lf, "\u2039", end, cy - 2.f, arrow);
            end -= lf.measure("\u2039").x + 16.f;
        } else {
            if (it.opens) {
                rightText(lf, "\u203A", end, cy - 2.f, white.withAlpha(0.6f * ia));
                end -= lf.measure("\u203A").x + 12.f;
            }
            if (!it.value.empty()) {
                const std::string v = m_chrome.fit(sf, it.value, 200.f);
                rightText(sf, v, end, cy, (it.danger ? kDanger : white).withAlpha((it.danger ? 0.9f : 0.62f) * ia));
                end -= sf.measure(v).x + 16.f;
            }
        }
        m_chrome.textMid(ren, lf, m_chrome.fit(lf, it.label, end - r.x - 22.f), r.x + 22.f, cy,
                         (it.danger && it.enabled ? kDanger : white).withAlpha(ia));
    }

    // Right: what is true now.
    const nxui::Rect card = lowered(kCard);
    ren.drawRoundedRect(card, {1.f, 1.f, 1.f, 0.06f * a}, 24.f);
    if (s.inCard)
        ren.drawRoundedRectOutline(card.expanded(2.f), CardsChrome::accent(pulse * a), 26.f, 2.5f);
    const float x0 = card.x + 28.f, x1 = card.right() - 28.f;
    // A fact: its name on the left, the value on the right.
    auto fact = [&](const std::string& name, const std::string& value, float cy, const nxui::Color& vc) {
        m_chrome.textMid(ren, sf, name, x0, cy, soft.withAlpha(0.75f * a));
        const std::string v = m_chrome.fit(sf, value, x1 - x0 - sf.measure(name).x - 24.f);
        rightText(sf, v, x1, cy, vc.withAlpha(a));
    };
    auto paragraph = [&](const std::string& text, float y, const nxui::Color& c, int maxLines) {
        for (const auto& l : m_chrome.wrap(sf, text, x1 - x0, maxLines)) {
            m_chrome.textMid(ren, sf, l, x0, y, c.withAlpha(a));
            y += 28.f;
        }
        return y;
    };

    switch (s.kind) {
    case SubScreenKind::Storage: {
        UsbDrive drive;
        bool read, usb3;
        {
            std::lock_guard<std::mutex> lock(s.shared->mutex);
            drive = s.shared->drive;
            read = s.shared->driveRead;
            usb3 = s.shared->usb3;
        }
        const float mid = card.x + card.width * 0.5f;
        if (!read) {
            centred(lf, "...", mid, card.y + card.height * 0.5f, white.withAlpha(0.6f * a));
            break;
        }
        if (drive.count <= 0 && !drive.needsFormat) {
            m_chrome.icon(ren, "usb", mid, card.y + 170.f, 96.f, white.withAlpha(0.40f * a));
            centred(sf, t.tr("cards.usb_not_there", "External storage not connected."), mid, card.y + 260.f,
                    white.withAlpha(0.65f * a));
            break;
        }
        m_chrome.icon(ren, "usb", x0 + 30.f, card.y + 56.f, 56.f, white.withAlpha(a));
        // Its size as printed on it (and its name, when the module knows one), then its format.
        const unsigned long long total = drive.needsFormat ? drive.formatSize
                                                           : static_cast<unsigned long long>(std::max(0LL, drive.size));
        std::string name = total > 0 ? driveSize(total) : std::string();
        if (drive.needsFormat && !drive.formatName.empty())
            name = drive.formatName + (name.empty() ? std::string() : "  \u00B7  " + name);
        m_chrome.textMid(ren, lf, m_chrome.fit(lf, name, x1 - x0 - 90.f), x0 + 78.f, card.y + 44.f, white.withAlpha(a));
        const std::string kindText = drive.unreadable ? t.tr("cards.usb_storage_unreadable", "Cannot be read")
                                   : drive.needsFormat ? std::string("FAT32")
                                   : drive.exfat ? std::string("exFAT") : std::string("FAT32");
        m_chrome.textMid(ren, sf, kindText, x0 + 78.f, card.y + 76.f,
                         (drive.needsFormat ? kWarn : soft).withAlpha(0.85f * a));
        float y = card.y + 128.f;
        if (drive.needsFormat) {
            // What is wrong with it, and what formatting does.
            const std::string why = drive.unreadable ? t.tr("cards.usb_storage_why_unreadable", "The console cannot read this device.")
                                                     : t.tr("cards.usb_storage_why_fat32", "FAT32 does not take files over 4 GB.");
            const std::string what = t.tr("cards.usb_storage_format_to_use", "Format it as exFAT to use it. Everything on it is deleted.");
            const auto lines = m_chrome.wrap(sf, why, x1 - x0 - 36.f, 2).size() + m_chrome.wrap(sf, what, x1 - x0 - 36.f, 3).size();
            const nxui::Rect box{x0, y - 8.f, x1 - x0, 28.f * static_cast<float>(lines) + 34.f};
            ren.drawRoundedRect(box, kWarn.withAlpha(0.14f * a), 16.f);
            float py = box.y + 31.f;
            for (const auto& l : m_chrome.wrap(sf, why, x1 - x0 - 36.f, 2)) {
                m_chrome.textMid(ren, sf, l, x0 + 18.f, py, kWarn.withAlpha(a));
                py += 28.f;
            }
            for (const auto& l : m_chrome.wrap(sf, what, x1 - x0 - 36.f, 3)) {
                m_chrome.textMid(ren, sf, l, x0 + 18.f, py, white.withAlpha(0.85f * a));
                py += 28.f;
            }
            y = box.bottom() + 36.f;
            if (drive.formatGames > 0)
                fact(t.tr("cards.usb_storage_games", "Games"), std::to_string(drive.formatGames), y, white);
            break;
        }
        // Space: used and free, on one bar.
        const long long size = std::max(1LL, drive.size);
        const long long used = std::clamp(drive.size - drive.free, 0LL, drive.size);
        const float fill = std::clamp(static_cast<float>(static_cast<double>(used) / static_cast<double>(size)), 0.f, 1.f);
        const float freeShare = 1.f - fill;
        const nxui::Rect bar{x0, y, x1 - x0, 22.f};
        ren.drawRoundedRect(bar, {1.f, 1.f, 1.f, 0.14f * a}, 11.f);
        if (fill > 0.f) {
            const nxui::Color fc = freeShare < 0.05f ? kDanger : freeShare < 0.15f ? kWarn : CardsChrome::accent(1.f);
            ren.drawRoundedRect({bar.x, bar.y, std::max(22.f, bar.width * fill), bar.height}, fc.withAlpha(a), 11.f);
        }
        y += 50.f;
        m_chrome.textMid(ren, sf, t.tr("cards.usb_storage_used", "Used") + "  " + gbText(used), x0, y, white.withAlpha(0.85f * a));
        rightText(sf, t.tr("cards.usb_storage_free", "Free") + "  " + gbText(drive.free), x1, y, white.withAlpha(a));
        y += 30.f;
        rightText(sf, t.tr("cards.usb_storage_total", "Total") + "  " + gbText(drive.size), x1, y, soft.withAlpha(0.6f * a));
        y += 52.f;
        ren.drawRect({x0, y - 26.f, x1 - x0, 1.f}, {1.f, 1.f, 1.f, 0.10f * a});
        fact(t.tr("cards.usb_storage_games", "Games"), std::to_string(m_usbGames.size()), y, white);
        y += 40.f;
        fact(t.tr("cards.usbmod", "USB module"), usbModuleText(), y, white);
        y += 40.f;
        fact(t.tr("cards.usb3", "USB 3.0"), onOff(usb3), y, white);
        break;
    }
    case SubScreenKind::SteamGridDb: {
        const std::string& key = m_core.config().steamGridDbApiKey;
        float y = card.y + 48.f;
        fact(t.tr("cards.sgdb_key", "Key"), key.empty() ? t.tr("cards.art_sgdb_none", "None") : maskedKey(key), y, white);
        y += 40.f;
        using K = SubScreen::Key;
        std::string state;
        nxui::Color sc = white;
        switch (s.key) {
        case K::Testing: state = t.tr("cards.sgdb_testing", "Testing..."); sc = white.withAlpha(0.6f + 0.4f * pulse); break;
        case K::Good: state = t.tr("cards.sgdb_good", "Works"); sc = CardsChrome::kGreen; break;
        case K::Bad: state = t.tr("cards.sgdb_bad", "Not valid"); sc = kDanger; break;
        case K::Offline: state = t.tr("cards.sgdb_offline", "Could not be checked"); sc = kWarn; break;
        default: state = key.empty() ? std::string("\u2014") : t.tr("cards.sgdb_untested", "Not tested"); break;
        }
        fact(t.tr("cards.sgdb_state", "Status"), state, y, sc);
        y += 40.f;
        fact(t.tr("settings.steamgriddb.language", "Search language"), sgdbLanguageName(m_core.config().steamGridDbLanguage), y,
             white);
        y += 30.f;
        ren.drawRect({x0, y, x1 - x0, 1.f}, {1.f, 1.f, 1.f, 0.10f * a});
        y += 34.f;
        y = paragraph(t.tr("cards.sgdb_what", "Without a key: covers, icons and backgrounds. With a key, logos too."), y,
                      white.withAlpha(0.85f), 3);
        y += 14.f;
        y = paragraph(t.tr("cards.art_sgdb_key_desc", "Free at steamgriddb.com (Preferences > API)"), y, soft.withAlpha(0.7f), 2);
        y += 14.f;
        paragraph(t.tr("cards.sgdb_file", "From the micro SD card: config/OmniLaunch/steamgriddb.txt"), y, soft.withAlpha(0.7f), 2);
        break;
    }
    case SubScreenKind::Updates: {
        const int installed = localBuild();
        const SysUpdateState st = sysUpdateState();
        const bool newer = sysUpdateLatest() > installed;
        // On the left, over the rows: what is installed, or what there is to
        // install, how big it is and how it goes (Ronda 82).
        {
            const nxui::Rect hd = lowered(kUpdateHead);
            ren.drawRoundedRect(hd, {1.f, 1.f, 1.f, 0.07f * a}, 24.f);
            m_chrome.icon(ren, "prisma", hd.x + 64.f, hd.y + 64.f, 84.f, white.withAlpha(a));
            const float hx = hd.x + 124.f, hw = hd.right() - 22.f - hx;
            const bool offer = newer && st != SysUpdateState::Checking;
            m_chrome.textMid(ren, lf, m_chrome.fit(lf, prismaName(offer ? sysUpdateVersion() : localVersion()), hw), hx,
                             hd.y + 42.f, white.withAlpha(a));
            std::string sub;
            nxui::Color sc = soft;
            if (st == SysUpdateState::Checking) {
                sub = t.tr("cards.sysupd_checking", "Checking...");
            } else if (st == SysUpdateState::Downloading) {
                sub = t.tr("cards.sysupd_dl", "Downloading") + "  \u00B7  " +
                      std::to_string(static_cast<int>(sysUpdateProgress() * 100.f)) + " %";
            } else if (st == SysUpdateState::Ready) {
                sub = t.tr("cards.sysupd_ready", "Ready: restarting");
                sc = CardsChrome::kGreen;
            } else if (st == SysUpdateState::Failed) {
                sub = newer ? t.tr("cards.sysupd_failed_short", "The download did not finish")
                            : t.tr("cards.sysupd_unknown", "Could not be checked");
                sc = kWarn;
            } else if (newer) {
                sub = sysUpdateSize() > 0 ? mbText(sysUpdateSize()) : t.tr("cards.sysupd_available", "Update available");
            } else if (st == SysUpdateState::Checked) {
                sub = t.tr("cards.sysupd_up_to_date", "Up to date");
                sc = CardsChrome::kGreen;
            }
            m_chrome.textMid(ren, sf, m_chrome.fit(sf, sub, hw), hx, hd.y + 72.f, sc.withAlpha(0.9f * a));
            if (st == SysUpdateState::Downloading) {
                const nxui::Rect bar{hx, hd.y + 94.f, hw, 8.f};
                ren.drawRoundedRect(bar, {1.f, 1.f, 1.f, 0.14f * a}, 4.f);
                ren.drawRoundedRect({bar.x, bar.y, std::max(8.f, bar.width * sysUpdateProgress()), bar.height},
                                    CardsChrome::accent(a), 4.f);
            } else if (st == SysUpdateState::Failed) {
                m_chrome.textMid(ren, sf, m_chrome.fit(sf, t.tr("cards.sysupd_try_net", "Check the Wi-Fi and try again"), hw), hx,
                                 hd.y + 99.f, soft.withAlpha(0.7f * a));
            } else if (newer && st == SysUpdateState::Checked && !localVersion().empty()) {
                m_chrome.textMid(ren, sf, m_chrome.fit(sf, t.tr("cards.sysupd_you_have", "You have version") + " " + localVersion(), hw),
                                 hx, hd.y + 99.f, soft.withAlpha(0.7f * a));
            }
        }
        m_chrome.textMid(ren, lf, t.tr("cards.sysupd_read_notes", "What's new"), x0, card.y + 36.f, white.withAlpha(a));
        const float y = card.y + 62.f;
        ren.drawRect({x0, y, x1 - x0, 1.f}, {1.f, 1.f, 1.f, 0.10f * a});
        // The notes: of the builds after the one installed, or of this one.
        bool done, failed;
        std::vector<SubScreen::Shared::Release> releases;
        {
            std::lock_guard<std::mutex> lock(s.shared->mutex);
            done = s.shared->notesDone;
            failed = s.shared->notesFailed;
            if (done && !s.laidOut)
                releases = s.shared->releases;
        }
        const nxui::Rect area{x0, y + 6.f, x1 - x0, card.bottom() - y - 18.f};
        if (!done) {
            centred(sf, t.tr("cards.sysupd_notes_loading", "Loading what's new..."), area.x + area.width * 0.5f,
                    area.y + area.height * 0.5f, white.withAlpha((0.4f + 0.3f * pulse) * a));
            break;
        }
        if (!s.laidOut) {
            s.laidOut = true;
            std::vector<const SubScreen::Shared::Release*> shown;
            for (const auto& r : releases)
                if (r.build > installed) shown.push_back(&r);
            if (shown.empty())
                for (const auto& r : releases)
                    if (r.build == installed) shown.push_back(&r);
            if (shown.empty() && !releases.empty())
                shown.push_back(&releases.front());
            const float width = area.width - 14.f;
            for (const auto* r : shown) {
                // Which version each part is of, only when there are several.
                if (shown.size() > 1) {
                    std::string head = r->version.empty() ? t.tr("cards.sysupd_earlier", "Earlier version")
                                                          : t.tr("cards.sysupd_version", "Version") + " " + r->version;
                    if (!r->date.empty()) head += "  \u00B7  " + r->date;
                    if (!s.lines.empty()) s.lines.push_back({std::string(), 1});
                    s.lines.push_back({head, 0});
                }
                // The first line only names the version: with points under it, it is not news.
                bool title = r->body.find("\n- ") != std::string::npos;
                std::size_t at = 0;
                const std::string& body = r->body;
                while (at <= body.size()) {
                    std::size_t end = body.find('\n', at);
                    if (end == std::string::npos) end = body.size();
                    std::string l = body.substr(at, end - at);
                    at = end + 1;
                    while (!l.empty() && (l.back() == '\r' || l.back() == ' ')) l.pop_back();
                    std::size_t lead = 0;
                    while (lead < l.size() && l[lead] == ' ') ++lead;
                    l.erase(0, lead);
                    if (l.empty())
                        continue;
                    if (std::exchange(title, false) && l.rfind("- ", 0) != 0 && noteGroup(l) < 0)
                        continue;
                    if (const int group = noteGroup(l); group >= 0) {
                        if (!s.lines.empty() && s.lines.back().style != 0) s.lines.push_back({std::string(), 1});
                        s.lines.push_back({group == 0 ? t.tr("cards.sysupd_new_things", "New")
                                           : group == 1 ? t.tr("cards.sysupd_better", "Improved")
                                                        : t.tr("cards.sysupd_fixed", "Fixed"), 10 + group});
                        continue;
                    }
                    // The commit's attribution lines are not news (older builds still carry them).
                    if (l.rfind("Co-Authored-By:", 0) == 0 || l.rfind("Claude-Session:", 0) == 0 ||
                        l.rfind("Signed-off-by:", 0) == 0)
                        continue;
                    const bool point = l.rfind("- ", 0) == 0 || l.rfind("* ", 0) == 0;
                    if (point) l.erase(0, 2);
                    const auto parts = m_chrome.wrap(sf, l, point ? width - 22.f : width, 12);
                    for (std::size_t p = 0; p < parts.size(); ++p)
                        s.lines.push_back({parts[p], point ? (p == 0 ? 2 : 3) : 1});
                }
            }
        }
        if (s.lines.empty()) {
            centred(sf, failed ? t.tr("cards.sysupd_notes_failed", "What's new could not be loaded")
                               : t.tr("cards.sysupd_notes_none", "No notes for this build"),
                    area.x + area.width * 0.5f, area.y + area.height * 0.5f, white.withAlpha(0.55f * a));
            break;
        }
        ren.pushClipRect({area.x - 4.f, area.y, area.width + 8.f, area.height});
        float ly = area.y + 16.f - s.scroll;
        for (const auto& l : s.lines) {
            if (ly > area.y - 30.f && ly < area.bottom() + 30.f && !l.text.empty()) {
                if (l.style == 0) {
                    m_chrome.textMid(ren, sf, l.text, area.x, ly, CardsChrome::accent(a));
                } else if (l.style >= 10) {
                    // Nuevo, Mejorado, Corregido: a pill in its own color.
                    const nxui::Color c = l.style == 10 ? CardsChrome::kGreen : l.style == 11 ? nxui::Color(0.36f, 0.68f, 1.f, 1.f)
                                                                                              : nxui::Color(1.f, 0.63f, 0.26f, 1.f);
                    const float w = sf.measure(l.text).x + 26.f;
                    ren.drawRoundedRect({area.x, ly - 13.f, w, 26.f}, c.withAlpha(0.20f * a), 13.f);
                    m_chrome.textMid(ren, sf, l.text, area.x + 13.f, ly, c.withAlpha(a));
                } else {
                    const float ix = l.style >= 2 ? area.x + 22.f : area.x;
                    if (l.style == 2)
                        ren.drawCircle({area.x + 7.f, ly}, 3.5f, white.withAlpha(0.7f * a), 12);
                    m_chrome.textMid(ren, sf, l.text, ix, ly, white.withAlpha(0.88f * a));
                }
            }
            ly += kNoteLine;
        }
        ren.popClipRect();
        const float content = static_cast<float>(s.lines.size()) * kNoteLine;
        if (content > area.height) { // how far down
            const float tall = std::max(30.f, area.height * area.height / content);
            const float maxScroll = std::max(1.f, content - kNotesView);
            const float sy = area.y + (area.height - tall) * std::clamp(s.scroll / maxScroll, 0.f, 1.f);
            ren.drawRoundedRect({card.right() - 12.f, sy, 4.f, tall}, {1.f, 1.f, 1.f, 0.30f * a}, 2.f);
        }
        break;
    }
    case SubScreenKind::LocalSend: {
        const auto& c = m_core.config();
        const bool listening = m_receiver && m_receiver->running();
        float y = card.y + 48.f;
        fact(t.tr("cards.ls_name", "Name"), t.tr("cards.receive_alias", "Nintendo Switch"), y, white);
        y += 40.f;
        std::string state = listening ? t.tr("cards.ls_listening", "Receiving") : t.tr("cards.off", "Off");
        if (c.receiveInBackground && c.receiveBgUntil > 0) {
            const long left = static_cast<long>(c.receiveBgUntil - static_cast<std::int64_t>(std::time(nullptr)));
            if (left > 0)
                state += "  \u00B7  " + std::to_string((left + 59) / 60) + " min";
        }
        fact(t.tr("cards.sgdb_state", "Status"), state, y, listening ? CardsChrome::kGreen : white);
        y += 40.f;
        std::string ip;
        {
            std::lock_guard<std::mutex> lock(s.shared->mutex);
            ip = s.shared->ip;
        }
        fact(t.tr("cards.net_ip", "IP address"), ip.empty() ? t.tr("cards.net_none", "None") : ip, y, white);
        y += 40.f;
        fact(t.tr("cards.ls_port", "Port"), "53317", y, white);
        y += 30.f;
        ren.drawRect({x0, y, x1 - x0, 1.f}, {1.f, 1.f, 1.f, 0.10f * a});
        y += 34.f;
        y = paragraph(t.tr("cards.ls_how", "Open LocalSend on a phone or computer on the same Wi-Fi and choose this console."), y,
                      white.withAlpha(0.85f), 3);
        y += 14.f;
        paragraph(t.tr("cards.ls_where", "Music, pictures and the rest go to the Prisma HOME folder of the micro SD card."), y,
                  soft.withAlpha(0.7f), 3);
        break;
    }
    case SubScreenKind::Nfc: {
        using N = SubScreen::Shared::Nfc;
        const auto phase = static_cast<N>(s.shared->nfc.load());
        SubScreen::Shared::Amiibo am;
        std::string why;
        Result rc = 0;
        {
            std::lock_guard<std::mutex> lock(s.shared->mutex);
            am = s.shared->amiibo;
            why = s.shared->nfcWhy;
            rc = s.shared->nfcRc;
        }
        const float mid = card.x + card.width * 0.5f;
        if (phase == N::Starting || phase == N::Waiting || phase == N::Reading) {
            // A ring that breathes where the amiibo goes.
            const float k = 0.5f + 0.5f * std::sin(m_time * 3.f);
            ren.drawCircle({mid, card.y + 150.f}, 52.f + 10.f * k, CardsChrome::accent((0.18f + 0.12f * k) * a), 48);
            ren.drawCircle({mid, card.y + 150.f}, 40.f, {1.f, 1.f, 1.f, 0.10f * a}, 48);
            m_chrome.icon(ren, "pad", mid, card.y + 150.f, 44.f, white.withAlpha(a));
            centred(lf, phase == N::Reading ? t.tr("cards.nfc_reading", "Reading...") : t.tr("cards.nfc_waiting", "Touch the amiibo"),
                    mid, card.y + 250.f, white.withAlpha(a));
            const auto lines = m_chrome.wrap(sf, t.tr("cards.nfc_where", "On the right Joy-Con's stick, or on the Pro Controller's NFC mark"),
                                             x1 - x0 - 20.f, 2);
            float ly = card.y + 292.f;
            for (const auto& l : lines) {
                centred(sf, l, mid, ly, soft.withAlpha(0.75f * a));
                ly += 28.f;
            }
            break;
        }
        if (phase == N::Failed) {
            m_chrome.icon(ren, "pad", mid, card.y + 150.f, 56.f, white.withAlpha(0.35f * a));
            std::string text = why == "no reader" ? t.tr("cards.nfc_no_reader", "No controller can read amiibo")
                             : why == "timeout" ? t.tr("cards.nfc_timeout", "No amiibo found")
                             : why == "not an amiibo" ? t.tr("cards.nfc_not_amiibo", "This is not an amiibo")
                             : why == "cancelled" ? t.tr("cards.nfc_stopped", "Stopped")
                                                  : t.tr("cards.nfc_failed", "NFC is not available now");
            centred(sf, text, mid, card.y + 240.f, white.withAlpha(0.8f * a));
            if (rc != 0) {
                char code[32];
                std::snprintf(code, sizeof(code), "%04d-%04d", 2000 + static_cast<int>(R_MODULE(rc)), static_cast<int>(R_DESCRIPTION(rc)));
                centred(sf, code, mid, card.y + 272.f, soft.withAlpha(0.5f * a));
            }
            break;
        }
        if (phase != N::Done) {
            m_chrome.icon(ren, "pad", mid, card.y + 150.f, 56.f, white.withAlpha(0.35f * a));
            break;
        }
        // What the amiibo says about itself.
        float y = card.y + 56.f;
        m_chrome.textMid(ren, tf, m_chrome.fit(tf, am.registered && !am.name.empty() ? am.name : std::string("amiibo"), x1 - x0), x0,
                         y, white.withAlpha(a));
        y += 36.f;
        const std::string kind = am.kind == 0 ? t.tr("cards.nfc_figure", "Figure") : am.kind == 1 ? t.tr("cards.nfc_card", "Card")
                               : am.kind == 2 ? t.tr("cards.nfc_yarn", "Yarn") : std::string("amiibo");
        m_chrome.textMid(ren, sf, kind, x0, y, soft.withAlpha(0.8f * a));
        y += 46.f;
        ren.drawRect({x0, y - 22.f, x1 - x0, 1.f}, {1.f, 1.f, 1.f, 0.10f * a});
        if (am.registered) {
            fact(t.tr("cards.nfc_owner", "Owner"), am.owner.empty() ? std::string("\u2014") : am.owner, y, white);
            y += 40.f;
            fact(t.tr("cards.nfc_made", "Set up"), am.made, y, white);
            y += 40.f;
        } else {
            fact(t.tr("cards.nfc_owner", "Owner"), t.tr("cards.nfc_unregistered", "Not set up"), y, kWarn);
            y += 40.f;
        }
        if (!am.written.empty()) {
            fact(t.tr("cards.nfc_written", "Last saved"), am.written, y, white);
            y += 40.f;
        }
        if (am.writes >= 0) {
            fact(t.tr("cards.nfc_writes", "Times saved"), std::to_string(am.writes), y, white);
            y += 40.f;
        }
        if (!am.id.empty())
            fact("ID", am.id, y, soft);
        break;
    }
    case SubScreenKind::TvSize:
        break;
    }

    std::vector<ui::glyph::ActionHint> hints;
    if (s.inCard) {
        hints.push_back({ui::glyph::dpad(), t.tr("hint.scroll", "Scroll")});
    } else if (n > 0) {
        const ScreenItem& it = items[static_cast<std::size_t>(std::clamp(s.focus, 0, n - 1))];
        if (it.type == ScreenItem::Type::Stepper)
            hints.push_back({ui::glyph::dpad(), t.tr("hint.change", "Change")});
        else if (it.enabled)
            hints.push_back({ui::glyph::button(nxui::Button::A),
                             it.type == ScreenItem::Type::Switch ? t.tr("hint.change", "Change")
                             : it.opens ? t.tr("hint.open", "Open") : t.tr("hint.select", "Select")});
        if (s.kind == SubScreenKind::Updates && !s.lines.empty())
            hints.push_back({ui::glyph::dpad(), t.tr("cards.sysupd_read_notes", "What's new")});
    }
    hints.push_back({ui::glyph::button(nxui::Button::B), t.tr("hint.back", "Back")});
    ui::glyph::drawHintBar(ren, m_fontIcons, sf, hints, 1240.f, 696.f, a);
}

} // namespace cards
