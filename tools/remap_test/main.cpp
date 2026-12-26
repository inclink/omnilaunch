// The real CardsRemap.cpp and core/PadRemap.cpp on the PC, with a console that keeps the buttons its own way (test.sh).
#include "cards/CardsHomeActivity.hpp"
#include "core/PadRemap.hpp"
#define PADS_FONT "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL
#include "../pads_test/draw.hpp"
using namespace cards; using Btn = nxui::Button; using namespace padremap;
static int bad = 0;
#define CHECK(x) do { if (!(x)) { ++bad; std::printf("!! line %d: %s\n", __LINE__, #x); } } while (0)
struct Fake : Console { // 40 bytes a button: what it does in the middle of them
    struct Own { bool on = false; std::vector<std::uint8_t> bytes; }; static inline std::map<std::array<std::uint8_t, 6>, Own> own; static inline bool can = true, broken = false, flat = false, stale = false, off = false; static inline int writes = 0, late = 0, left = 0, removes = 0; static inline std::map<Kind, std::vector<std::uint8_t>> kept; static inline std::vector<std::uint8_t> old;
    static std::vector<std::uint8_t> factory(const Unit& u) { std::vector<std::uint8_t> b(bytesOf(u.kind), 0); std::size_t i = 0; for (int f : buttonsOf(u.kind)) { b[i * 40] = 1; b[i * 40 + 8] = flat ? 3 : std::uint8_t(f + 1); ++i; } b.back() = 9; return b; }
    bool supported(const Unit&) override { return can; } bool enabled(const Unit& u, bool& on) override { on = own[u.address].on && !off; return true; }
    bool read(const Unit& u, std::vector<std::uint8_t>& b) override { b = own[u.address].on ? own[u.address].bytes : (stale || left > 0) && old.size() == bytesOf(u.kind) ? old : factory(u); return true; }
    bool write(const Unit& u, const std::vector<std::uint8_t>& b) override { ++writes; if (broken && u.kind == Kind::Right) return false; own[u.address] = {true, b}; return true; }
    bool remove(const Unit& u) override { ++removes; if (own[u.address].on) { old = own[u.address].bytes; left = late; } own[u.address] = {}; return true; }
    bool known(Kind k, std::vector<std::uint8_t>& b) override { if (!kept.count(k)) return false; b = kept[k]; return true; } void remember(Kind k, const std::vector<std::uint8_t>& b) override { kept[k] = b; } void wait() override { if (left > 0) --left; } };
static bool on1(const Unit& u) { return Fake::own[u.address].on; }
static std::vector<Pad> g_pads;
std::unique_ptr<Console> padremap::openConsole() { return std::make_unique<Fake>(); }
std::vector<Pad> padremap::padsInUse() { return g_pads; }
int main(int, char** v) {
    const std::string out = v[1]; CardsHomeActivity h; const Unit pro{Kind::Full, {1}}, jl{Kind::Left, {2}}, jr{Kind::Right, {3}};
    { // what the console keeps
      Fake c; Session s; CHECK(s.load(c, {pro}) && s.current() == s.factory() && s.functions().size() == 17); auto m = s.current(); std::swap(m[A], m[B]); m[ZL] = R;
      CHECK(s.apply(m) && s.current() == m && Fake::own[pro.address].on && Fake::own[pro.address].bytes.back() == 9); Session again; CHECK(again.load(c, {pro}) && again.current() == m && Fake::own[pro.address].on); // changed before: read as it is, left as it was
      auto plain = again.factory(); CHECK(again.apply(plain) && !Fake::own[pro.address].on); CHECK(again.undo() && again.current() == m); CHECK(again.apply(plain));
      CHECK(s.load(c, {jl, jr}) && s.functions().size() == 21); m = s.current(); m[ZL] = A; m[A] = ZL; Fake::broken = true; CHECK(!s.apply(m) && s.current() == s.factory() && !Fake::own[jl.address].on); // one of the two refuses: both as they were
      Fake::broken = false; CHECK(s.apply(m) && s.current()[A] == ZL); CHECK(s.undo() && !Fake::own[jl.address].on && !Fake::own[jr.address].on);
      Fake::kept.clear(); Fake::flat = true; CHECK(!s.load(c, {pro}) && !s.usable()); const int before = Fake::writes; CHECK(!s.apply(m) && Fake::writes == before); Fake::flat = false; Fake::own.clear();
      // 2.2: ZR does +, and on coming back it could not be read as it came. Seen before: nothing is taken off to read it.
      Fake::kept.clear(); CHECK(s.load(c, {jl, jr})); m = s.current(); m[ZR] = Plus; CHECK(s.apply(m)); int r = Fake::removes; Session later; CHECK(later.load(c, {jl, jr}) && later.current()[ZR] == Plus && Fake::removes == r && later.apply(later.factory()) && !on1(jr));
      // Not seen before, and the console takes a moment to say it.
      CHECK(s.load(c, {jl, jr}) && s.apply(m)); Fake::kept.clear(); Fake::late = 4; CHECK(later.load(c, {jl, jr}) && later.current()[ZR] == Plus && on1(jr) && Fake::kept.size() == 2);
      // It never says it: his own stays, and it can go back to how it came.
      Fake::kept.clear(); Fake::late = 0; Fake::stale = true; CHECK(!later.load(c, {jl, jr}) && later.restorable() && on1(jr)); Fake::stale = false; CHECK(later.restore() && later.usable() && later.current() == later.factory() && !on1(jr));
      // Kept by the console but turned off: it does nothing, it is as it came.
      CHECK(later.apply(m)); Fake::off = true; CHECK(s.load(c, {jl, jr}) && s.current() == s.factory()); Fake::kept.clear(); CHECK(s.load(c, {jl, jr}) && s.current() == s.factory()); Fake::off = false;
      Fake::own.clear(); Fake::kept.clear(); Fake::old.clear(); }
    const auto shot = [&](const std::string& name) { auto* s = cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1280, 720); nxui::Renderer r; r.c = cairo_create(s); r.drawGradientRect({0, 0, 1280, 720}, {.088f, .102f, .145f, 1}, {.05f, .058f, .088f, 1}); h.drawRemap(r, {368, 96, 876, 548}, 1, true); if (!name.empty()) cairo_surface_write_to_png(s, (out + "/" + name + ".png").c_str()); cairo_destroy(r.c); cairo_surface_destroy(s); };
    const auto run = [&](float t) { for (int i = 0; i < t * 60; ++i) { h.m_time += 1 / 60.f; h.updateRemap(1 / 60.f); } };
    const auto press = [&](Btn b) { nxui::Input none; h.handleRemapInput(none); nxui::Input in; in.down = static_cast<std::uint64_t>(b); const bool mine = h.handleRemapInput(in); run(.05f); return mine; };
    const auto on = [&](const Unit& u) { return Fake::own[u.address].on; };
    g_pads = {{1, {pro}}, {0, {jl, jr}}}; run(.5f); shot("map0"); CHECK(!press(Btn::B)); CHECK(!press(Btn::DLeft));
    press(Btn::DRight); for (int i = 0; i < 7; ++i) press(Btn::DDown); press(Btn::A); run(.3f); shot("map1-pick"); press(Btn::DRight); press(Btn::A); shot("map2-changed"); CHECK(!on(pro));
    CHECK(press(Btn::B)); run(.3f); shot("map3-leave"); press(Btn::DRight); press(Btn::A); CHECK(h.m_sheet.left == 1 && !on(pro)); // discarded
    press(Btn::DDown); shot("map4-actions"); press(Btn::A); press(Btn::DLeft); press(Btn::DLeft); press(Btn::A); CHECK(on(pro)); run(3); shot("map5-keep"); run(13); CHECK(!on(pro) && !h.toasts.empty()); // no answer: back
    press(Btn::DRight); press(Btn::DRight); press(Btn::A); press(Btn::DLeft); press(Btn::DLeft); press(Btn::A); CHECK(on(pro)); press(Btn::A); CHECK(on(pro)); run(20); CHECK(on(pro)); shot("map6-saved"); // kept
    press(Btn::DRight); press(Btn::A); press(Btn::DLeft); press(Btn::A); CHECK(!on(pro)); // as it came, without asking
    press(Btn::X); run(.5f); shot("map7-joycon"); press(Btn::DUp); press(Btn::DUp); press(Btn::A); press(Btn::DDown); press(Btn::A); for (int i = 0; i < 9; ++i) press(Btn::DDown); press(Btn::A); CHECK(on(jl) && !on(jr)); h.m_sheet.key = "home"; run(.1f); CHECK(!on(jl) && !h.m_remap); // left without answering
    h.m_sheet.key = "buttons"; Fake::can = false; run(.5f); shot("map8-cannot"); press(Btn::A); CHECK(h.nintendo == 1 && !h.m_sheet.key.empty()); h.m_sheet.key = "buttons"; Fake::can = true;
    { Fake c; Session s; CHECK(s.load(c, {jl, jr})); auto m = s.current(); m[ZR] = Plus; CHECK(s.apply(m)); } Fake::kept.clear(); Fake::stale = true; g_pads = {{0, {jl, jr}}}; h.m_sheet.key = "home"; run(.1f); h.m_sheet.key = "buttons"; run(.5f); shot("map10-changed"); CHECK(on(jr));
    press(Btn::DRight); shot("map11-changed-b"); press(Btn::DLeft); CHECK(!press(Btn::DLeft)); Fake::stale = false; press(Btn::A); CHECK(!on(jr) && h.nintendo == 1 && h.m_sheet.key == "buttons"); run(.5f); shot("map12-back");
    g_pads.clear(); run(2); shot("map9-none"); CHECK(!press(Btn::B));
    std::printf(bad ? "%d wrong\n" : "all good\n", bad); return bad ? 1 : 0; }
