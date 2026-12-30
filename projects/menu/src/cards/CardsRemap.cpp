// CardsHomeActivity, Settings > Controllers > Button layout (Prisma HOME 2.2): what
// each button of a controller does, changed here instead of in the console's
// own screen. The controller in the middle, its buttons at its sides; A on one
// opens what it can do. Saving asks to keep it, and without an answer it goes
// back by itself: nobody is left with a controller that does not answer.

#include "cards/CardsHomeActivity.hpp"
#include "core/ButtonGlyph.hpp"
#include "core/DebugLog.hpp"
#include "core/PadRemap.hpp"
#include "home/HomeCore.hpp"
#include "home/HomeFrontend.hpp"
#include <nxui/core/I18n.hpp>
#include <algorithm>
#include <cmath>
#include <vector>

namespace cards {

namespace {
using namespace padremap;
constexpr float kKeepFor = 15.f;
constexpr float kRowH = 40.f, kPitch = 45.f, kColW = 300.f, kTop = 58.f;
constexpr int kActions = 3; // Save, factory, swap
constexpr int kPickCols = 5;

const std::vector<int> kLeftSide{ZL, L, Minus, StickL, Up, Down, Left, Right, Capture};
const std::vector<int> kRightSide{ZR, R, Plus, StickR, X, B, Y, A};

std::string fnName(int fn) {
    auto& t = nxui::I18n::instance();
    switch (fn) {
    case A: return "A";
    case B: return "B";
    case X: return "X";
    case Y: return "Y";
    case L: return "L";
    case R: return "R";
    case ZL: return "ZL";
    case ZR: return "ZR";
    case Minus: return "\u2212";
    case Plus: return "+";
    case LeftSL: case RightSL: return "SL";
    case LeftSR: case RightSR: return "SR";
    case StickL: return t.tr("cards.map_stick_l", "Left stick");
    case StickR: return t.tr("cards.map_stick_r", "Right stick");
    case Left: return t.tr("cards.map_left", "Left");
    case Up: return t.tr("cards.map_up", "Up");
    case Right: return t.tr("cards.map_right", "Right");
    case Down: return t.tr("cards.map_down", "Down");
    case Capture: return t.tr("cards.map_capture", "Capture");
    default: return t.tr("cards.map_other", "Other");
    }
}

std::string fnGlyph(int fn) {
    using nxui::Button;
    switch (fn) {
    case A: return ui::glyph::button(Button::A);
    case B: return ui::glyph::button(Button::B);
    case X: return ui::glyph::button(Button::X);
    case Y: return ui::glyph::button(Button::Y);
    case L: return ui::glyph::button(Button::L);
    case R: return ui::glyph::button(Button::R);
    case ZL: return ui::glyph::button(Button::ZL);
    case ZR: return ui::glyph::button(Button::ZR);
    case Minus: return ui::glyph::button(Button::Minus);
    case Plus: return ui::glyph::button(Button::Plus);
    case StickL: return ui::glyph::button(Button::LStick);
    case StickR: return ui::glyph::button(Button::RStick);
    default: return {};
    }
}
} // namespace

struct CardsHomeActivity::Remap {
    enum class Mode { Browse, Pick, Leave, Keep };
    std::unique_ptr<Console> console;
    std::vector<Pad> pads;
    int pad = 0;
    Session session;
    std::map<int, int> saved, edit;
    Mode mode = Mode::Browse;
    int side = 0, row = 0;        // side 0 / 1: the lists; 2: the actions under them (row: which)
    int button = 0;               // the one whose function is being chosen
    int pick = 0;
    std::vector<int> choices;
    int answer = 0;
    float keepAt = 0.f, in = 1.f, popIn = 0.f, lookedAt = 0.f;
    bool leaving = false;         // after the answer, out of the page
    bool keeping = false;         // written, not kept yet
    nxui::Rect frame{353.f, 96.f, 876.f, 548.f};
    float wide[kActions]{180.f, 180.f, 240.f}; // the actions, as wide as their words
    std::vector<std::pair<int, nxui::Rect>> popRects;

    ~Remap() { giveBack(); }
    void giveBack() {
        if (keeping) session.undo();
        keeping = false;
    }
    bool dirty() const { return edit != saved; }
    std::vector<int> list(int s) const { // the ones this controller has
        std::vector<int> out;
        for (const int b : s == 0 ? kLeftSide : kRightSide)
            if (saved.count(b)) out.push_back(b);
        return out;
    }
    nxui::Rect rowRect(int s, int i) const {
        return {s == 0 ? frame.x : frame.right() - kColW, frame.y + kTop + kPitch * static_cast<float>(i), kColW, kRowH};
    }
    nxui::Rect actionRect(int i) const {
        float all = 16.f * static_cast<float>(kActions - 1), before = 0.f;
        for (int k = 0; k < kActions; ++k) {
            if (k < i) before += wide[k] + 16.f;
            all += wide[k];
        }
        return {frame.x + (frame.width - all) * 0.5f + before, frame.bottom() - 54.f, wide[i], 48.f};
    }
    // The two ways out of a controller that cannot be read (one alone: the middle).
    nxui::Rect stuckRect(int i, bool two) const {
        const float w = 300.f, mid = frame.x + frame.width * 0.5f;
        return {two ? mid - w - 8.f + (w + 16.f) * static_cast<float>(i) : mid - w * 0.5f, frame.y + 290.f, w, 54.f};
    }
    nxui::Rect padRect() const { return {frame.x + frame.width * 0.5f - 190.f, frame.y, 380.f, 44.f}; }
    void load() {
        session = {};
        saved.clear();
        if (console && pad < static_cast<int>(pads.size()))
            session.load(*console, pads[static_cast<std::size_t>(pad)].units);
        show();
    }
    void show() { // what was read
        saved.clear();
        if (session.usable()) saved = session.current();
        answer = 0;
        edit = saved;
        side = list(0).empty() ? 1 : 0;
        row = 0;
        in = 0.f;
    }
    void find() {
        pads = padsInUse();
        pad = std::clamp(pad, 0, std::max(0, static_cast<int>(pads.size()) - 1));
        load();
    }
    std::string name() const {
        auto& t = nxui::I18n::instance();
        const Pad& p = pads[static_cast<std::size_t>(pad)];
        const std::string what = p.units.size() > 1 ? t.tr("cards.pads_pair", "Joy-Con (pair)")
            : p.units.front().kind == Kind::Full  ? t.tr("cards.pads_pro", "Pro Controller")
            : p.units.front().kind == Kind::Left  ? t.tr("cards.pads_left", "Joy-Con (left)") : t.tr("cards.pads_right", "Joy-Con (right)");
        return (p.player > 0 ? t.tr("cards.pads_player", "Player") + " " + std::to_string(p.player) + "  \u00B7  " : std::string()) + what;
    }
};

CardsSheet::Section CardsHomeActivity::remapSection() {
    CardsSheet::Section s{nxui::I18n::instance().tr("cards.map_title", "Buttons"), {}, "pad", nxui::Color(0.5f, 0.5f, 0.5f)};
    s.key = "buttons";
    s.inside = true;
    s.panel.draw = [this](nxui::Renderer& r, const nxui::Rect& area, float a, bool focus) { drawRemap(r, area, a, focus); };
    s.panel.input = [this](nxui::Input& in) { return handleRemapInput(in); };
    s.panel.busy = [this]() { return m_remap && m_remap->mode != Remap::Mode::Browse; };
    return s;
}

bool CardsHomeActivity::remapShown() const { return m_sheet.sectionKey() == "buttons"; }

void CardsHomeActivity::updateRemap(float dt) {
    if (!remapShown() || m_sheet.isClosing()) {
        m_remap.reset(); // not kept: as it was
        return;
    }
    if (!m_remap) {
        m_remap = std::make_shared<Remap>();
        m_remap->console = openConsole();
        m_remap->find();
        m_remap->lookedAt = m_time;
    }
    Remap& p = *m_remap;
    using Mode = Remap::Mode;
    p.in = std::min(1.f, p.in + dt / 0.22f);
    p.popIn = p.mode != Mode::Browse ? std::min(1.f, p.popIn + dt / 0.18f) : std::max(0.f, p.popIn - dt / 0.14f);
    if (p.mode == Mode::Keep && m_time - p.keepAt >= kKeepFor) {
        p.giveBack();
        p.saved = p.session.current();
        p.edit = p.saved;
        p.mode = Mode::Browse;
        m_audio.playSfx(Sfx::ToggleOff);
        showToast(nxui::I18n::instance().tr("cards.map_back", "The buttons are as they were"), "pad");
    }
    // One comes or goes while nothing is half done.
    if (p.mode == Mode::Browse && !p.dirty() && m_time - p.lookedAt > 1.f) {
        p.lookedAt = m_time;
        const auto now = padsInUse();
        const auto same = [](const Pad& a, const Pad& b) {
            return a.player == b.player && a.units.size() == b.units.size() &&
                   std::equal(a.units.begin(), a.units.end(), b.units.begin(), [](const Unit& x, const Unit& y) { return x.address == y.address; });
        };
        if (now.size() != p.pads.size() || !std::equal(now.begin(), now.end(), p.pads.begin(), same))
            p.find();
    }
}

// False: not for it (B, or left at its edge).
bool CardsHomeActivity::handleRemapInput(nxui::Input& in) {
    using B_ = nxui::Button;
    using Mode = Remap::Mode;
    const auto keep = m_remap;
    if (!keep) return false;
    Remap& p = *keep;
    if (m_waitRelease) { // the press that saved: the button may be another one now
        if (!home::anyInputHeld(in)) m_waitRelease = false;
        return true;
    }
    auto& t = nxui::I18n::instance();
    const int dy = in.isStep(B_::DUp) || in.isStep(B_::LStickU) ? -1 : in.isStep(B_::DDown) || in.isStep(B_::LStickD) ? 1 : 0;
    const int dx = in.isStep(B_::DLeft) || in.isStep(B_::LStickL) ? -1 : in.isStep(B_::DRight) || in.isStep(B_::LStickR) ? 1 : 0;
    const bool tap = in.tapped(); // a finger that slid is not a press
    const float tx = in.touchX(), ty = in.touchY();

    if (!p.session.usable()) {
        // Changed before and not understood: as it came, from here (2.2.1).
        // The console's own screen is the second choice, or the only one.
        const bool can = p.session.restorable();
        int run = in.isDown(B_::A) ? (can ? p.answer : 1) : -1;
        for (int i = can ? 0 : 1; i < 2 && tap; ++i)
            if (p.stuckRect(i, can).contains(tx, ty)) run = i;
        if (!p.pads.empty() && run == 0) {
            const bool ok = p.session.restore();
            p.show();
            m_audio.playSfx(ok ? Sfx::ConfirmPositive : Sfx::ToggleOff);
            showToast(ok ? t.tr("cards.map_factory_done", "Buttons restored") : t.tr("cards.map_failed", "The buttons could not be changed"), "pad");
            m_waitRelease = true;
            return true;
        }
        if (!p.pads.empty() && run == 1) {
            m_audio.playSfx(Sfx::Activate);
            m_core.launcher().launchControllerRemapping();
            return true;
        }
        if (in.isDown(B_::X) && p.pads.size() > 1) {
            p.pad = (p.pad + 1) % static_cast<int>(p.pads.size());
            p.load();
            m_audio.playSfx(Sfx::PageChange);
            return true;
        }
        if (can && dx && p.answer + dx >= 0 && p.answer + dx < 2) {
            p.answer += dx;
            m_audio.playSfx(Sfx::Navigate);
            return true;
        }
        return tap || dy != 0 || dx > 0;
    }

    const auto save = [&](bool leave) {
        p.leaving = leave;
        const bool factory = p.edit == p.session.factory();
        if (!p.session.apply(p.edit)) {
            m_audio.playSfx(Sfx::ToggleOff);
            showToast(t.tr("cards.map_failed", "The buttons could not be changed"), "pad");
            p.saved = p.session.current();
            p.edit = p.saved;
            p.mode = Mode::Browse;
            return;
        }
        m_audio.playSfx(Sfx::ConfirmPositive);
        p.saved = p.session.current();
        p.edit = p.saved;
        m_waitRelease = true;
        if (factory) { // as it came: nothing to be afraid of
            p.mode = Mode::Browse;
            showToast(t.tr("cards.map_factory_done", "Buttons restored"), "pad");
            if (leave) m_sheet.leaveContent();
            return;
        }
        p.keeping = true;
        p.keepAt = m_time;
        p.answer = 0;
        p.mode = Mode::Keep;
    };

    int hit = -1; // in what is over the page
    if (tap && p.mode != Mode::Browse)
        for (const auto& [i, r] : p.popRects)
            if (r.contains(tx, ty)) hit = i;

    if (p.mode == Mode::Pick) {
        const int n = static_cast<int>(p.choices.size());
        const int to = p.pick + dx + dy * kPickCols;
        if ((dx || dy) && to >= 0 && to < n) {
            p.pick = to;
            m_audio.playSfx(Sfx::Navigate);
        }
        if (hit >= 0) p.pick = hit;
        if (in.isDown(B_::A) || hit >= 0) {
            p.edit[p.button] = p.choices[static_cast<std::size_t>(p.pick)];
            p.mode = Mode::Browse;
            m_audio.playSfx(Sfx::Activate);
        } else if (in.isDown(B_::B) || tap) {
            p.mode = Mode::Browse;
            m_audio.playSfx(Sfx::ModalHide);
        }
        return true;
    }
    if (p.mode == Mode::Leave || p.mode == Mode::Keep) {
        if (dx && p.answer + dx >= 0 && p.answer + dx < 2) {
            p.answer += dx;
            m_audio.playSfx(Sfx::Navigate);
        }
        if (hit >= 0) p.answer = hit;
        const bool yes = in.isDown(B_::A) || hit >= 0;
        if (p.mode == Mode::Leave) {
            if (yes && p.answer == 0) {
                save(true);
            } else if (yes) {
                p.edit = p.saved;
                p.mode = Mode::Browse;
                m_sheet.leaveContent();
            } else if (in.isDown(B_::B)) {
                p.mode = Mode::Browse;
            }
            return true;
        }
        if (yes) {
            const bool stays = p.answer == 0;
            if (stays) {
                p.keeping = false;
                m_audio.playSfx(Sfx::ConfirmPositive);
                showToast(t.tr("cards.map_saved", "Buttons saved"), "pad");
            } else {
                p.giveBack();
                m_audio.playSfx(Sfx::ToggleOff);
            }
            p.saved = p.session.current();
            p.edit = p.saved;
            p.mode = Mode::Browse;
            m_waitRelease = true;
            if (stays && p.leaving) m_sheet.leaveContent();
        }
        return true;
    }

    const auto left = p.list(0), right = p.list(1);
    const auto openPick = [&](int button) {
        p.button = button;
        static const std::vector<int> kOrder{A, B, X, Y, Plus, L, R, ZL, ZR, Minus, Up, Down, Left, Right, Capture, StickL, StickR, LeftSL, LeftSR, RightSL, RightSR};
        const auto can = p.session.functions();
        p.choices.clear();
        for (const int f : kOrder)
            if (f < LeftSL || f > RightSR)
                if (std::find(can.begin(), can.end(), f) != can.end()) p.choices.push_back(f);
        const auto at = std::find(p.choices.begin(), p.choices.end(), p.edit[button]);
        p.pick = at == p.choices.end() ? 0 : static_cast<int>(at - p.choices.begin());
        p.mode = Mode::Pick;
        m_audio.playSfx(Sfx::ModalShow);
    };
    const auto action = [&](int i) {
        if (i == 0) {
            if (p.dirty()) save(false);
            else m_audio.playSfx(Sfx::ToggleOff);
        } else if (i == 1) {
            for (auto& [b, f] : p.edit) f = b;
            m_audio.playSfx(Sfx::Navigate);
        } else {
            const auto swap = [&](int a, int b) { if (p.edit.count(a) && p.edit.count(b)) std::swap(p.edit[a], p.edit[b]); };
            swap(A, B);
            swap(X, Y);
            m_audio.playSfx(Sfx::Navigate);
        }
    };
    const auto turnPad = [&](int d) {
        const int n = static_cast<int>(p.pads.size());
        if (n < 2) return;
        if (p.dirty()) { // what is half done belongs to the other one
            m_audio.playSfx(Sfx::ToggleOff);
            return;
        }
        p.pad = (p.pad + d + n) % n;
        p.load();
        m_audio.playSfx(Sfx::PageChange);
    };
    if (tap) {
        for (int s = 0; s < 2; ++s) {
            const auto& l = s == 0 ? left : right;
            for (int i = 0; i < static_cast<int>(l.size()); ++i)
                if (p.rowRect(s, i).contains(tx, ty)) {
                    p.side = s;
                    p.row = i;
                    openPick(l[static_cast<std::size_t>(i)]);
                    return true;
                }
        }
        for (int i = 0; i < kActions; ++i)
            if (p.actionRect(i).contains(tx, ty)) {
                p.side = 2;
                p.row = i;
                action(i);
                return true;
            }
        if (p.padRect().contains(tx, ty)) turnPad(tx < p.padRect().x + p.padRect().width * 0.5f ? -1 : 1);
        return true;
    }
    const int rows = static_cast<int>((p.side == 0 ? left : right).size());
    if (p.side == 2) {
        if (dy < 0) {
            p.side = p.row == 0 && !left.empty() ? 0 : right.empty() ? 0 : 1;
            p.row = static_cast<int>((p.side == 0 ? left : right).size()) - 1;
            m_audio.playSfx(Sfx::Navigate);
        } else if (dx) {
            if (p.row + dx < 0) return false; // to the pages beside it
            if (p.row + dx < kActions) {
                p.row += dx;
                m_audio.playSfx(Sfx::Navigate);
            }
        } else if (in.isDown(B_::A)) {
            action(p.row);
        }
    } else {
        if (dy) {
            const int to = p.row + dy;
            if (to >= rows) {
                p.row = p.side == 0 ? 0 : kActions - 1;
                p.side = 2;
                m_audio.playSfx(Sfx::Navigate);
            } else if (to >= 0) {
                p.row = to;
                m_audio.playSfx(Sfx::Navigate);
            }
        } else if (dx) {
            const auto& other = p.side == 0 ? right : left;
            if (dx < 0 && (p.side == 0 || other.empty())) return false;
            if (!other.empty() && (dx > 0) == (p.side == 0)) {
                p.side = 1 - p.side;
                p.row = std::min(p.row, static_cast<int>(other.size()) - 1);
                m_audio.playSfx(Sfx::Navigate);
            }
        } else if (in.isDown(B_::A)) {
            const auto& l = p.side == 0 ? left : right;
            openPick(l[static_cast<std::size_t>(p.row)]);
        } else if (in.isDown(B_::Y)) {
            const auto& l = p.side == 0 ? left : right;
            const int b = l[static_cast<std::size_t>(p.row)];
            p.edit[b] = b;
            m_audio.playSfx(Sfx::Navigate);
        }
    }
    if (in.isDown(B_::X)) turnPad(1);
    if (in.isDown(B_::B)) {
        if (!p.dirty()) return false;
        p.answer = 0;
        p.mode = Mode::Leave;
        m_audio.playSfx(Sfx::ModalShow);
    }
    return true;
}

void CardsHomeActivity::drawRemap(nxui::Renderer& ren, const nxui::Rect& area, float a, bool inIt) {
    if (!m_remap) return;
    Remap& p = *m_remap;
    using Mode = Remap::Mode;
    p.frame = area;
    auto& t = nxui::I18n::instance();
    auto& lf = m_chrome.labelFont();
    auto& sf = m_chrome.smallFont();
    const float mid = area.x + area.width * 0.5f;
    const auto centred = [&](nxui::Font& f, const std::string& text, float cx, float cy, float maxW, const nxui::Color& c) {
        const float w = std::min(maxW, f.measure(text).x);
        m_chrome.textMarquee(ren, f, text, cx - w * 0.5f, cy, maxW, c);
    };
    const auto hints = [&](std::vector<ui::glyph::ActionHint> list) {
        if (inIt) ui::glyph::drawHintBar(ren, m_fontIcons, sf, list, 1280.f - 48.f, 700.f, a);
    };
    const auto hint = [&](nxui::Button b, const char* key, const char* text) { return ui::glyph::ActionHint{ui::glyph::button(b), t.tr(key, text)}; };

    if (!p.session.usable()) {
        const float y = area.y + 150.f;
        const bool can = p.session.restorable();
        m_chrome.icon(ren, "pad", mid, y - 50.f, 64.f, CardsChrome::kWhite.withAlpha(0.5f * a));
        centred(lf, p.pads.empty() ? t.tr("cards.map_none", "No controllers with buttons to change")
                    : can          ? t.tr("cards.map_changed", "The buttons of this controller were changed")
                                   : t.tr("cards.map_unusable", "The buttons of this controller are changed in the console's settings"),
                mid, y + 30.f, area.width - 40.f, CardsChrome::kWhite.withAlpha(a));
        if (p.pads.empty()) {
            hints({hint(nxui::Button::B, "hint.back", "Back")});
            return;
        }
        centred(sf, can ? t.tr("cards.map_changed_body", "Reset them to change them from here again") : p.name(), mid, y + 68.f, area.width - 40.f,
                CardsChrome::kWhite.withAlpha(0.65f * a));
        if (can) centred(sf, p.name(), mid, y + 98.f, area.width - 40.f, CardsChrome::kWhite.withAlpha(0.65f * a));
        for (int i = can ? 0 : 1; i < 2; ++i) {
            const nxui::Rect r = p.stuckRect(i, can);
            const bool focus = inIt && (!can || p.answer == i);
            ren.drawRoundedRect(r, focus ? CardsChrome::accent(0.92f * a) : nxui::Color(1.f, 1.f, 1.f, 0.10f * a), 16.f);
            centred(lf, i == 0 ? t.tr("cards.map_factory", "As they came") : t.tr("cards.map_console", "Console settings"),
                    r.x + r.width * 0.5f, r.y + r.height * 0.5f, r.width - 20.f, CardsChrome::kWhite.withAlpha(a));
        }
        std::vector<ui::glyph::ActionHint> list{hint(nxui::Button::A, "hint.select", "Select")};
        if (p.pads.size() > 1) list.push_back(hint(nxui::Button::X, "cards.map_next_pad", "Another controller"));
        list.push_back(hint(nxui::Button::B, "hint.back", "Back"));
        hints(std::move(list));
        return;
    }
    const float ease = 1.f - (1.f - p.in) * (1.f - p.in), la = a * ease;
    const auto white = [&](float k) { return CardsChrome::kWhite.withAlpha(k * la); };

    // A button as it is printed on the controller.
    const auto glyph = [&](int fn, float cx, float cy, const nxui::Color& c) {
        if (const std::string g = fnGlyph(fn); !g.empty()) {
            const nxui::Vec2 size = m_fontIcons.measure(g);
            ren.drawText(g, {cx - size.x * 0.65f, cy - size.y * 0.65f}, &m_fontIcons, c, 1.3f);
            return;
        }
        const nxui::Rect box{cx - 12.f, cy - 12.f, 24.f, 24.f};
        ren.drawRoundedRectOutline(box, c, fn == Capture ? 6.f : 12.f, 2.f);
        const auto arrow = [&](float dx, float dy) {
            const nxui::Vec2 tip{cx + dx * 6.f, cy + dy * 6.f}, back{cx - dx * 4.f, cy - dy * 4.f};
            ren.drawTriangle(tip, {back.x - dy * 6.f, back.y + dx * 6.f}, {back.x + dy * 6.f, back.y - dx * 6.f}, c);
        };
        switch (fn) {
        case Up: arrow(0.f, -1.f); break;
        case Down: arrow(0.f, 1.f); break;
        case Left: arrow(-1.f, 0.f); break;
        case Right: arrow(1.f, 0.f); break;
        case Capture: ren.drawCircle({cx, cy}, 4.5f, c, 16); break;
        default: ren.drawCircle({cx, cy}, 2.5f, c, 12); break;
        }
    };

    // Which controller.
    {
        const nxui::Rect r = p.padRect();
        centred(lf, p.name(), mid, r.y + 22.f, r.width - 70.f, white(1.f));
        if (p.pads.size() > 1)
            for (int s = -1; s <= 1; s += 2) {
                const float x = mid + static_cast<float>(s) * 176.f, cy = r.y + 22.f, d = 6.f * static_cast<float>(s);
                ren.drawLine({x - d * 0.5f, cy - 9.f}, {x + d, cy}, white(0.7f), 3.f);
                ren.drawLine({x + d, cy}, {x - d * 0.5f, cy + 9.f}, white(0.7f), 3.f);
            }
    }

    // The controller, and in words what the chosen button does.
    const auto& units = p.pads[static_cast<std::size_t>(p.pad)].units;
    const auto picture = [&](const char* name, float cx, float cy, float h, const nxui::Color& body) {
        m_chrome.iconWide(ren, (std::string("pads/") + name + "_body").c_str(), cx, cy, h, body.withAlpha(la));
        m_chrome.iconWide(ren, (std::string("pads/") + name + "_top").c_str(), cx, cy, h, white(1.f));
    };
    const float py = area.y + 176.f;
    if (units.size() == 1 && units.front().kind == Kind::Full) {
        picture("pro", mid, py, 176.f, {0.40f, 0.42f, 0.48f, 1.f});
    } else {
        const bool both = units.size() > 1;
        if (both || units.front().kind == Kind::Left) picture("joy_left", mid - (both ? 46.f : 0.f), py, 190.f, {0.04f, 0.72f, 0.90f, 1.f});
        if (both || units.front().kind == Kind::Right) picture("joy_right", mid + (both ? 46.f : 0.f), py, 190.f, {1.f, 0.24f, 0.16f, 1.f});
    }
    const auto lists = std::array<std::vector<int>, 2>{p.list(0), p.list(1)};
    if (p.side < 2 && p.row < static_cast<int>(lists[static_cast<std::size_t>(p.side)].size())) {
        const int b = lists[static_cast<std::size_t>(p.side)][static_cast<std::size_t>(p.row)], f = p.edit[b];
        const float y = area.y + 330.f;
        glyph(b, mid - 44.f, y, white(1.f));
        ren.drawLine({mid - 14.f, y}, {mid + 12.f, y}, white(0.6f), 2.5f);
        ren.drawLine({mid + 5.f, y - 7.f}, {mid + 12.f, y}, white(0.6f), 2.5f);
        ren.drawLine({mid + 12.f, y}, {mid + 5.f, y + 7.f}, white(0.6f), 2.5f);
        glyph(f, mid + 44.f, y, f == b ? white(1.f) : CardsChrome::accent(la));
        centred(sf, f == b ? t.tr("cards.map_same", "As it came") : t.tr("cards.map_does", "Does") + " " + fnName(f), mid, y + 38.f, 250.f, white(0.7f));
    }

    // Its buttons.
    for (int s = 0; s < 2; ++s)
        for (int i = 0; i < static_cast<int>(lists[static_cast<std::size_t>(s)].size()); ++i) {
            const int b = lists[static_cast<std::size_t>(s)][static_cast<std::size_t>(i)], f = p.edit[b];
            const nxui::Rect r = p.rowRect(s, i);
            const bool focus = inIt && p.side == s && p.row == i, changed = f != b;
            const float cy = r.y + r.height * 0.5f;
            ren.drawRoundedRect(r, white(focus ? 0.16f : 0.055f), 14.f);
            if (focus) ren.drawRoundedRectOutline(r, CardsChrome::accent(la), 14.f, 2.f);
            glyph(b, r.x + 28.f, cy, white(0.95f));
            m_chrome.textMarquee(ren, sf, fnName(b), r.x + 52.f, cy, 92.f, white(0.95f));
            ren.drawRect({r.x + 150.f, cy - 9.f, 1.f, 18.f}, white(0.14f));
            const nxui::Color ink = changed ? CardsChrome::accent(la) : white(0.5f);
            glyph(f, r.x + 174.f, cy, ink);
            m_chrome.textMarquee(ren, sf, fnName(f), r.x + 198.f, cy, 92.f, ink);
        }

    // What can be done with all of them.
    const bool dirty = p.dirty();
    const std::string names[kActions] = {t.tr("cards.map_save", "Save"), t.tr("cards.map_factory", "As they came"), t.tr("cards.map_swap", "Swap A/B and X/Y")};
    for (int i = 0; i < kActions; ++i) p.wide[i] = std::clamp(lf.measure(names[i]).x + 56.f, 130.f, 290.f);
    for (int i = 0; i < kActions; ++i) {
        const nxui::Rect r = p.actionRect(i);
        const bool focus = inIt && p.side == 2 && p.row == i, on = i != 0 || dirty;
        ren.drawRoundedRect(r, i == 0 && dirty ? CardsChrome::accent((focus ? 0.95f : 0.65f) * la) : white(focus ? 0.18f : 0.08f), 16.f);
        if (focus) ren.drawRoundedRectOutline(r.expanded(2.f), white(0.9f), 18.f, 2.f);
        centred(lf, names[i], r.x + r.width * 0.5f, r.y + r.height * 0.5f, r.width - 24.f, white(on ? 1.f : 0.4f));
    }

    // Over it: what a button can do, or a question.
    if (p.popIn > 0.f) {
        const float k = 1.f - (1.f - p.popIn) * (1.f - p.popIn), pa = a * k;
        const auto ink = [&](float v) { return CardsChrome::kWhite.withAlpha(v * pa); };
        ren.drawRect({0.f, 0.f, 1280.f, 720.f}, {0.02f, 0.025f, 0.04f, 0.62f * pa});
        static Mode shown = Mode::Pick; // kept while it fades out
        if (p.mode != Mode::Browse) shown = p.mode;
        const float up = 16.f * (1.f - k);
        p.popRects.clear();
        if (shown == Mode::Pick) {
            const int n = static_cast<int>(p.choices.size()), lines = (n + kPickCols - 1) / kPickCols;
            constexpr float w = 118.f, h = 78.f, gap = 10.f;
            const float wide = w * kPickCols + gap * (kPickCols - 1), tall = (h + gap) * static_cast<float>(lines) - gap;
            const nxui::Rect card{640.f - wide * 0.5f - 32.f, 360.f - (tall + 116.f) * 0.5f + up, wide + 64.f, tall + 116.f};
            ren.drawRoundedRect(card, {0.105f, 0.118f, 0.160f, pa}, 28.f);
            ren.drawRoundedRectOutline(card, ink(0.12f), 28.f, 1.5f);
            const std::string head = t.tr("cards.map_what", "What should this button do?");
            m_chrome.textMarquee(ren, lf, head, card.x + 32.f, card.y + 42.f, wide - 60.f, ink(1.f));
            glyph(p.button, card.right() - 52.f, card.y + 42.f, ink(1.f));
            for (int i = 0; i < n; ++i) {
                const nxui::Rect r{card.x + 32.f + (w + gap) * static_cast<float>(i % kPickCols), card.y + 84.f + (h + gap) * static_cast<float>(i / kPickCols), w, h};
                p.popRects.emplace_back(i, r);
                const int f = p.choices[static_cast<std::size_t>(i)];
                const bool focus = i == p.pick;
                ren.drawRoundedRect(r, ink(focus ? 0.18f : 0.06f), 16.f);
                if (focus) ren.drawRoundedRectOutline(r.expanded(2.f), CardsChrome::accent(pa), 18.f, 2.5f);
                glyph(f, r.x + w * 0.5f, r.y + 28.f, ink(1.f));
                centred(sf, fnName(f), r.x + w * 0.5f, r.y + 58.f, w - 12.f, ink(0.7f));
            }
        } else {
            const bool keep = shown == Mode::Keep;
            const nxui::Rect card{640.f - 270.f, 360.f - 120.f + up, 540.f, 240.f};
            ren.drawRoundedRect(card, {0.105f, 0.118f, 0.160f, pa}, 28.f);
            ren.drawRoundedRectOutline(card, ink(0.12f), 28.f, 1.5f);
            centred(lf, keep ? t.tr("cards.map_keep", "Keep these buttons?") : t.tr("cards.map_unsaved", "Save the changes?"), 640.f, card.y + 52.f, 480.f, ink(1.f));
            if (keep) {
                const float left = std::max(0.f, kKeepFor - (m_time - p.keepAt));
                centred(sf, t.tr("cards.map_keep_body", "They go back by themselves if you do not answer"), 640.f, card.y + 88.f, 480.f, ink(0.65f));
                const nxui::Rect bar{card.x + 60.f, card.y + 118.f, card.width - 120.f, 6.f};
                ren.drawRoundedRect(bar, ink(0.12f), 3.f);
                ren.drawRoundedRect({bar.x, bar.y, std::max(6.f, bar.width * left / kKeepFor), 6.f}, CardsChrome::accent(pa), 3.f);
            }
            const std::string says[2] = {keep ? t.tr("cards.map_keep_yes", "Keep") : t.tr("cards.map_save", "Save"),
                                         keep ? t.tr("cards.map_keep_no", "Go back") : t.tr("cards.map_discard", "Discard")};
            for (int i = 0; i < 2; ++i) {
                const nxui::Rect r{card.x + 36.f + 242.f * static_cast<float>(i), card.bottom() - 82.f, 226.f, 52.f};
                p.popRects.emplace_back(i, r);
                const bool focus = i == p.answer;
                ren.drawRoundedRect(r, focus ? CardsChrome::accent(0.92f * pa) : ink(0.09f), 26.f);
                centred(lf, says[i], r.x + r.width * 0.5f, r.y + 26.f, r.width - 24.f, ink(1.f));
            }
        }
    }
    if (p.mode == Mode::Browse) {
        std::vector<ui::glyph::ActionHint> list{hint(nxui::Button::A, p.side == 2 ? "hint.select" : "hint.change", "Change")};
        if (p.side < 2) list.push_back(hint(nxui::Button::Y, "cards.map_reset_one", "Reset"));
        if (p.pads.size() > 1) list.push_back(hint(nxui::Button::X, "cards.map_next_pad", "Another controller"));
        list.push_back(hint(nxui::Button::B, "hint.back", "Back"));
        hints(std::move(list));
    } else {
        hints({hint(nxui::Button::A, "hint.select", "Select")});
    }
}

} // namespace cards
