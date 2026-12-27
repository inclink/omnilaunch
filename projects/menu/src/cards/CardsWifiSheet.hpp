#pragma once
// The Wi-Fi window: its places and its state, shared by CardsWifi.cpp (the
// list, connecting) and CardsWifiDetails.cpp (details and settings). Only for them.
#include "cards/CardsHomeActivity.hpp"
#include "cards/TouchScroll.hpp"
#include "core/WifiControl.hpp"
#include <algorithm>
#include <string>
#include <vector>

namespace cards {

inline constexpr float kNoteFor = 3.f;
inline constexpr float kRowStep = 66.f, kRowTall = 58.f;
// Ronda 76: the window is only as wide as the list (it had 1160 px with
// empty sides). Search again lives at the top right, next to the title.
inline constexpr float kListW = 640.f, kSide = 36.f;
inline const nxui::Rect kPanel{640.f - kListW * 0.5f - kSide, 62.f, kListW + 2.f * kSide, 550.f};
inline const nxui::Rect kList{640.f - kListW * 0.5f, 178.f, kListW, 6.f * kRowStep};

/// The window over the list: connecting (count 0, with the waves) or why it
/// did not, as tall as its buttons need.
inline nxui::Rect askBox(int count) {
    const float h = count <= 0 ? 300.f : 128.f + 58.f * static_cast<float>(count);
    return {390.f, kPanel.y + kPanel.height * 0.5f - h * 0.5f, 500.f, h};
}

/// The search button: a pill at the top right of the window; with Wi-Fi off,
/// "Turn on Wi-Fi" under the message in the middle.
inline nxui::Rect buttonRect(nxui::Font& f, const std::string& label, bool radioOff) {
    const float w = f.measure(label).x + (radioOff ? 56.f : 76.f);
    if (radioOff)
        return {640.f - w * 0.5f, kPanel.y + 330.f, w, 54.f};
    return {kList.right() - w, kPanel.y + 26.f, w, 46.f};
}

inline nxui::Rect askButton(int i, int count, bool connecting = false) {
    const nxui::Rect box = askBox(connecting ? 0 : count);
    return {box.x + 24.f, box.bottom() - 20.f - 58.f * static_cast<float>(count - i), box.width - 48.f, 50.f};
}

struct CardsHomeActivity::Wifi {
    enum class Mode { Browse, Connecting, Failed };
    enum Action { ActPassword, ActClose, ActConnect, ActRemove, ActDetails, ActSettings, ActKeep, ActDrop, ActAutomatic, ActBackToSettings };
    struct Item { std::string label; int act; };

    explicit Wifi(::wifi::Control::Run run) : control(std::move(run)) {}
    ~Wifi() { forget(); }

    ::wifi::Control control;
    ::wifi::Snapshot snap;
    bool open = false, back = false;
    float in = 0.f;
    Mode mode = Mode::Browse, askShows = Mode::Connecting;
    float askIn = 0.f;
    int focus = 0;                // the networks, and after them the buttons
    int focusCount = 0;           // how many there were when it was set
    std::string focusSsid;
    bool freeScroll = false;      // moved by a finger: the focus does not pull it back
    float scroll = 0.f;           // pixels, glides to show the focus
    float listAt = -100.f;        // when the list came
    int listId = 0, endedId = 0;
    ::wifi::Network target;       // the one being connected
    std::string typed;            // its password, to correct it if it was wrong
    std::string title, why;       // what the window over the list says
    int removedId = 0;
    std::vector<Item> items;
    int item = 0;
    bool typing = false;
    std::string note;
    float noteAt = -100.f;
    TouchScroll finger;           // on the list, or on the page that covers it
    nxui::Rect button;            // where the search button was drawn (for the finger)

    int count() const { return static_cast<int>(snap.networks.size()); }
    float maxScroll() const { return std::max(0.f, static_cast<float>(count()) * kRowStep - kList.height); }
    nxui::Rect rowRect(int i) const {
        return {kList.x, kList.y + static_cast<float>(i) * kRowStep - scroll, kList.width, kRowTall};
    }

    // The network in use, and how a saved one is set (CardsWifiDetails.cpp): a
    // page over the list, that comes in from the right.
    enum class Page { List, Details, Settings };
    struct Line {
        enum Kind { Pair, Head, Row } kind;
        std::string label, value, label2, value2; // a Pair has two of each
        int act = 0;                              // of a Row
        bool danger = false, strong = false, opens = false;
        float y = 0.f, tall = 0.f;
        std::string note;                         // under the label
    };
    Page page = Page::List, shown = Page::List;   // `shown` stays while it leaves
    float pageIn = 0.f;
    std::vector<Line> lines;
    int line = 0;
    float pageScroll = 0.f;
    ::wifi::Settings settings, settingsWere;
    int settingsId = 0;
    bool wantSettings = false, saving = false, fromDetails = false;
    void say(const std::string& s, float now) { note = s; noteAt = now; }
    void forget() {
        std::fill(typed.begin(), typed.end(), '\0');
        typed.clear();
    }
};

} // namespace cards
