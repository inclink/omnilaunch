// The real play activity screen, on the PC (test.sh).
#include "cards/CardsHomeActivity.hpp"
#include "../pads_test/draw.hpp"
#include "core/PlayTimeEvents.hpp"
#include <ctime>
using namespace cards;
static int bad = 0;
#define CHECK(x) do { if (!(x)) { ++bad; std::printf("!! line %d: %s\n", __LINE__, #x); } } while (0)
static std::string out;
int main(int, char** v) {
    out = v[1];
    { // the console's log: days, midnight, another profile, the game still open
        using namespace switchu::menu::playtime; using K = PlayEvent::Kind; const std::uint64_t day = 86400; const Profile me{1, 2}, other{3, 4};
        const auto dayOf = [&](std::uint64_t at) { return std::pair<int, std::uint64_t>{int(at / day), at % day}; };
        EventTotals t(me, 2 * day); const auto play = [&](std::uint64_t id, Profile who, std::uint64_t from, std::uint64_t to, bool exit = true) {
            t.push({K::Launch, id}); t.push({K::Account, 0, who}); t.push({K::InFocus, id, {}, from + 500, from}); t.push({K::OutOfFocus, id, {}, to + 500, to}); if (exit) t.push({K::Exit, id, {}, to + 500, to}); };
        play(1, me, day, day + 100); play(1, me, 3 * day - 60, 3 * day + 40); play(2, other, 3 * day + 100, 3 * day + 900); play(2, me, 3 * day + 1000, 3 * day + 1300, false);
        const auto d = playedByDay(t.stretches(), dayOf); CHECK(d.size() == 2 && d.at(2) == 60 && d.at(3) == 340); CHECK(t.values().at(1).seconds == 200 && !t.values().contains(2));
    }
    CardsHomeActivity h;
    auto shot = [&](const std::string& n) {
        auto* s = cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1280, 720); nxui::Renderer r; r.c = cairo_create(s);
        r.drawGradientRect({0, 0, 1280, 720}, {.13f, .27f, .50f, 1}, {.05f, .09f, .20f, 1}); h.drawActivity(r);
        cairo_surface_write_to_png(s, (out + "/" + n + ".png").c_str()); cairo_destroy(r.c); cairo_surface_destroy(s); };
    auto run = [&] { for (int i = 0; i < 50; ++i) { h.m_time += 1 / 60.f; h.updateActivity(); shot("scratch"); } };
    auto press = [&](nxui::Button b) { nxui::Input none; h.handleActivityInput(none); nxui::Input in; in.down = static_cast<std::uint64_t>(b); h.handleActivityInput(in); };
    using B = nxui::Button;
    h.openActivity(); run(); shot("activity0-none"); press(B::DDown); press(B::A); CHECK(h.activityOpen()); press(B::B); run(); CHECK(!h.m_activity);
    const char* names[] = {"The Legend of the Long Mountain: Definitive Edition", "Metal Slug X", "Contra III", "Carreras 8", "Isla", "Un nombre muy largo que no cabe en su lugar de la lista de juegos", "Siete", "Ocho", "Nueve"};
    const std::uint64_t minute = 60ull * 1000000000ull;
    for (int i = 0; i < 9; ++i) { h.m_catalog.list.push_back({std::uint64_t(i + 1), names[i]}); h.m_core.c.playtime[std::uint64_t(i + 1)] = minute * (i == 0 ? 7543 : 2000 / (i * i + 1)); }
    h.m_core.c.playtime[99] = minute * 60; h.m_core.c.playtime[5] = 0; // gone from the console; never played
    for (int i = 6; i >= 0; --i) { const std::time_t at = std::time(nullptr) - i * 86400; const std::tm* t = std::localtime(&at); if (i != 3) h.m_core.c.playDays.emplace_back((t->tm_year + 1900) * 10000 + (t->tm_mon + 1) * 100 + t->tm_mday, minute * (20 + 37 * std::uint64_t(i))); }
    h.openActivity(); run(); shot("activity1"); press(B::DUp); for (int i = 0; i < 12; ++i) press(B::DDown); run(); shot("activity2-end");
    { // 4.8: with the finger, point by point, and it glides after it
        auto finger = [&](float from, float to, int n) { nxui::Input in; in.x = 700; for (int i = 0; i <= n; ++i) { in.y = from + (to - from) * i / n; in.touching = true; in.pressed = i == 0; h.m_time += 1 / 60.f; h.updateActivity(); h.handleActivityInput(in); } in.pressed = in.touching = false; in.up = in.slid = true; h.handleActivityInput(in); };
        nxui::Input none; h.handleActivityInput(none); finger(300, 340, 10); CHECK(h.activityOpen()); shot("activity3-finger"); run(); finger(300, 600, 12); run(); run(); run(); finger(500, 463, 40); shot("activity4-between"); finger(500, 480, 3); run(); run(); CHECK(h.activityOpen());
        finger(560, 200, 4); run(); run(); run(); for (int i = 0; i < 12; ++i) press(B::DDown); run(); }
    press(B::A); CHECK(!h.activityOpen() && h.m_page == 0 && h.m_selected == 9); run(); CHECK(!h.m_activity);
    std::puts(bad ? "ACTIVITY: errors" : "activity: all good"); return bad;
}
