#pragma once
// A drawn glass sheet for the Cards HOME (HomeNX E3/E4/E5/E7/E11): a title,
// optional section tabs (L/R), and rows with a label, a live value, an
// optional progress bar and actions (A, Left/Right). Drawn without a backdrop
// capture or blur (those belong to E8), so it adds no offscreen GPU work.
// Owned and driven by CardsHomeActivity; no widget-tree or focus coupling.

#include "cards/TouchScroll.hpp"
#include <nxui/core/Types.hpp>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace nxui { class Input; class Renderer; class Font; class Texture; }

namespace cards {

class CardsChrome;

class CardsSheet {
public:
    struct Row {
        std::string label;
        std::function<std::string()> value;   // drawn right-aligned, re-read each frame
        std::function<std::string()> valueIcon; // CardsChrome picture left of the value; empty = none
        std::function<void()> onA;            // A on the row
        std::function<void(int)> onChange;    // Left/Right (-1 / +1)
        std::function<float()> progress;      // 0..1 bar under the label; empty = none
        std::string detail;                   // second line, dim
        bool enabled = true;
        std::function<bool()> toggle;         // set: drawn as an on/off switch (HomeNX), not a value
        std::function<float()> slider;        // set (0..1): drawn as a slider, Left/Right move it
        // Set: Y picks the row up, Up / Down carry it (dir -1 / +1, returns
        // false at an end), A / B / Y put it down (OmniLaunch-Mod).
        std::function<bool(int)> onMove;
        // Touch on a slider (OmniLaunch-Mod): set the value straight from the
        // finger (0..1) without saving; sliderDone saves once it lets go.
        std::function<void(float)> setSlider;
        std::function<void()> sliderDone;
        // A group title (OmniLaunch-Mod, Ronda 72): only `label` is used. It is
        // not a row one can stand on: focus, touch and Up / Down skip it.
        bool header = false;
        // Ronda 73: A opens another screen (drawn with a "›" at the end).
        bool opens = false;
        // Set and false: the row waits on another setting (the wave rows
        // while the wave is off). Drawn dim; A, Left / Right and touch do
        // nothing. Read each frame, so it follows that setting at once.
        std::function<bool()> active;
        // Ronda 75: a small square picture left of the label (a song's
        // cover). Set: the place is kept; null texture = `pictureIcon` on a
        // plain square while it loads (or when there is none).
        std::function<const nxui::Texture*()> picture;
        std::function<float()> pictureK; // 0..1, how far the picture has faded in
        std::string pictureIcon;
        // Ronda 75: a second line read each frame (a song's length once it
        // is known). Used when `detail` is empty.
        std::function<std::string()> subline;
        // 3.3: while the row is chosen, what it is about is seen behind Settings
        // (a background). Draws it with this alpha; false: nothing to show now.
        std::function<bool(nxui::Renderer&, float)> ground;
        std::function<bool()> busy; // 4.7: true: three dots that breathe, in the place of the value
        // 4.9: a tall row that draws itself (the person, in Settings > Home): in its
        // place, with this alpha, and whether it is the chosen one.
        std::function<void(nxui::Renderer&, const nxui::Rect&, float a, bool focus)> hero;
        std::string badge; // 4.7: a word in a small pill after the label ("Beta")
    };
    // Who and which console, beside the title of a two-column sheet
    // (Ronda 73). Read when drawn; empty name: not drawn.
    struct Profile {
        std::string name;
        std::string console;
        std::function<const nxui::Texture*()> avatar;
    };
    // A section with its own content instead of rows (version 1.1:
    // Controllers and Updates used to open a window over this one).
    struct Panel {
        // Draws in `area`; `focus`: the controller is in it, not in the
        // sections. It also draws the button bar while it has the focus.
        std::function<void(nxui::Renderer&, const nxui::Rect& area, float a, bool focus)> draw;
        // One frame's input. False: not for it (B, or left at its edge).
        std::function<bool(nxui::Input&)> input;
        // True: every button is for it (a question, an order half done).
        std::function<bool()> busy;
    };
    struct Section {
        std::string title;
        std::vector<Row> rows;
        std::string icon;                         // CardsChrome icon name (two-column settings)
        nxui::Color iconColor{1.f, 1.f, 1.f, 1.f};
        std::string key;                          // which one it is, for the owner
        Panel panel;                              // `draw` set: used instead of `rows`
        int category = 0;                         // its place, on the left (setCategories)
        // One step inside another section (its buttons, 2.6): not chosen by
        // itself, only with goInside(); B goes back to where it was opened.
        bool inside = false;
    };
    // Settings has its places always on the left (2.3). A place is one section,
    // its groups under titles (Row::header); only what has its own content
    // (Controllers, Buttons) may be several, chosen at the top.
    struct Category {
        std::string title;
        std::string icon;
    };

    /// Opens (or replaces) the sheet. `section`/`row` choose the start focus.
    /// Opening with another title forgets the Profile; a refresh keeps it.
    void open(std::string title, std::vector<Section> sections, int section = 0, int row = 0);
    void setProfile(Profile p) { m_profile = std::move(p); }
    void setCategories(std::vector<Category> c) { m_categories = std::move(c); }
    /// Straight into the page it opened on, on its row (back from a screen of
    /// that row), not in the list of places.
    void enterPage();
    /// All of the screen is this sheet: nothing under it needs drawing.
    bool covers() const { return m_open && !m_closing && (m_onGround || (m_in >= 1.f && twoColumns())); }
    /// Settings, or one opened from it.
    bool inSettings() const { return m_open && (m_onGround || twoColumns()); }
    /// Coming in or going out right now.
    bool moving() const { return m_open && (m_closing || m_in < 1.f); }
    void close();
    /// HOME pressed: out to it from wherever this is, softly (4.7). Nothing is
    /// opened in its place, unlike B.
    void leaveHome();
    bool isOpen() const { return m_open; }
    /// True while the close animation plays (still drawn, takes no input).
    bool isSettings() const { return m_open && !m_onGround && twoColumns(); } ///< itself, no sheet of its own over it
    bool isClosing() const { return m_closing; }
    /// Called when B closes the sheet.
    void onClosed(std::function<void()> cb) { m_onClosed = std::move(cb); }
    /// Sfx hooks.
    void onNavigate(std::function<void()> cb) { m_nav = std::move(cb); }
    void onActivate(std::function<void()> cb) { m_act = std::move(cb); }
    /// A switch row changed (true = now on), and a value row stepped (-1 / +1).
    void onToggle(std::function<void(bool)> cb) { m_toggled = std::move(cb); }
    void onStep(std::function<void(int)> cb) { m_stepped = std::move(cb); }

    /// Other rows for a section, in place: the chosen one stays the same if it is
    /// still there. False: not now (a finger is on them).
    bool setRows(const std::string& key, std::vector<Row> rows);
    /// To a section with `inside`, in the place of the one on screen.
    void goInside(const std::string& key);
    /// On screen at once, without coming in (back from a full screen).
    void showNow() { m_in = 1.f; }
    /// Out of a page's own content, as B on it.
    void leaveContent();
    /// The key of the section on screen (empty if the sheet is closed).
    std::string sectionKey() const {
        return m_open && !m_sections.empty() ? m_sections[static_cast<std::size_t>(m_section)].key : std::string();
    }
    /// Where the section with that key is, -1 without one.
    int find(const std::string& key) const {
        for (std::size_t i = 0; i < m_sections.size(); ++i)
            if (m_sections[i].key == key) return static_cast<int>(i);
        return -1;
    }
    int section() const { return m_section; }
    int row() const { return m_row; }
    const std::string& title() const { return m_title; }
    /// Where a section's own content goes: beside the sections, or in the
    /// window of a sheet that is only that.
    nxui::Rect panelArea() const;

    /// Main thread. Returns true when the sheet consumed the frame's input.
    bool handleInput(nxui::Input& in, float dt);
    void update(float dt);
    void render(nxui::Renderer& ren, CardsChrome& chrome) const;

private:
    int visibleRows() const;
    bool twoColumns() const;
    bool window() const; // a single section with its own content
    int sections() const; // the ones chosen by themselves
    bool isInside() const { return !m_sections.empty() && m_sections[static_cast<std::size_t>(m_section)].inside; }
    void leaveInside();
    int m_insideFrom = 0;
    bool m_onGround = false; // opened from Settings: its background stays, not HOME
    // Row heights: a detail that does not fit one line wraps to a second, and
    // that row is taller. Line counts are measured while drawing (fonts live
    // there) and cached; until then every row counts as one line.
    float rowHeight(int i) const;
    float rowsAreaHeight() const;
    int lastVisibleFrom(int first) const; // one past the last row that fits
    void clampFocus();
    bool isHeader(int i) const;          // a group title (Row::header)
    int standable(int i, int dir) const; // nearest row that is not a title
    void moveRow(int dir);
    static bool usable(const Row& r) { return r.enabled && (!r.active || r.active()); }
    // The button bar for what is in focus (Ronda 73).
    void drawHints(nxui::Renderer& ren, CardsChrome& chrome, float right, float bottom, float a) const;
    Profile m_profile;
    std::vector<Category> m_categories;
    int placeOf(int section) const;        // which place a section is in
    int places() const;                    // how many there are
    std::vector<int> pages() const;        // the sections of the place one is in
    void showPlace(int place);
    void showPage(int section);
    void jumpGroup(int dir);               // to the title before or after
    void renderSide(nxui::Renderer& ren, CardsChrome& chrome, float a) const;
    void renderPage(nxui::Renderer& ren, CardsChrome& chrome, float a) const;
    mutable float m_scrollY = -1.f;        // px: follows m_scroll, or the finger; -1: at once
    float followRows(float& all) const;    // m_scrollY of this frame; returns how far it goes
    void clipHits(float top, float bottom) const; // a finger only reaches what is in sight
    // One row, the same in Settings and in a small sheet.
    void drawRow(nxui::Renderer& ren, CardsChrome& chrome, int i, float x, float y, float w, bool settings, float a) const;

    std::string m_title;
    std::vector<Section> m_sections;
    int m_section = 0;
    int m_row = 0;
    int m_scroll = 0;
    bool m_open = false;
    bool m_focusInContent = false;
    bool m_panelTouch = false; // a finger that began in a section's own content
    bool handlePanel(nxui::Input& in);
    float m_in = 0.f;          // 0 -> 1 open animation
    // Settings waits this long at most for its words to be ready before it comes
    // in (2.9): just after a game they popped up while it was moving.
    float m_holdLeft = 0.f;
    mutable bool m_fresh = false; // the last frame drew something for the first time
    mutable int m_secShown = -1;  // the section whose content is easing in
    mutable float m_secK = 1.f;
    nxui::Color overGround(float a) const;
    mutable float m_groundK = 0.f; // how much of a row's `ground` shows
    mutable std::function<bool(nxui::Renderer&, float)> m_ground; // the last one, also while it leaves
    mutable bool m_backdropCacheValid = false; // C-PF-3 cached backdrop
    mutable std::vector<int> m_detailLines;    // per row of the current section
    float m_repeatTimer = 0.f;
    int m_repeatDir = 0;
    std::function<void()> m_onClosed, m_nav, m_act;
    std::function<void(bool)> m_toggled;
    std::function<void(int)> m_stepped;
    bool m_closing = false;
    bool m_goHome = false; // closing because of HOME: all of it leaves, also the ground
    void beginClose();
    void changeRow(const Row& row, int dir);
    // Touch, as on a phone (OmniLaunch-Mod): a tap acts at once, a drag
    // scrolls the rows, a slider follows the finger. Hit areas come from the
    // last frame drawn.
    bool handleTouch(nxui::Input& in);
    void dragSlider(int row, float x);
    struct Hit { int row; nxui::Rect rect; nxui::Rect slider; nxui::Rect value; };
    mutable std::vector<Hit> m_hits;
    mutable std::vector<std::pair<int, nxui::Rect>> m_secHits;
    mutable std::vector<std::pair<int, nxui::Rect>> m_placeHits;
    bool m_touching = false, m_dragged = false;
    float m_touchX0 = 0.f, m_touchY0 = 0.f;
    TouchScroll m_finger;      // m_scrollY goes with it, and glides after it
    bool m_free = false;       // it has the scroll, until a button or another page
    float m_clock = 0.f;
    float rowsMost() const;
    void followFinger();
    int m_touchSlider = -1;
    bool m_grab = false; // a row picked up to move (Row::onMove)
};

} // namespace cards
