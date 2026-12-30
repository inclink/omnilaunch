#include "cards/CardsHomeActivity.hpp"
#define PADS_FONT "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL
#define CardsChrome PadsChrome
#include "../pads_test/draw.hpp"
#undef CardsChrome
#include "core/ConsoleFaces.hpp"
#include "core/Yaz0.hpp"
using namespace cards; using B = nxui::Button;
static int bad = 0, opened = 0, closes = 0, count = 40;
#define CHECK(x) do { if (!(x)) { ++bad; std::printf("!! line %d: %s\n", __LINE__, #x); } } while (0)
namespace console_faces { // invented ones: a face of circles, see-through around; the seventh is damaged
int open(std::vector<std::string>& n) { n.clear(); for (int i = 0; i < count; ++i) { char b[16]; std::snprintf(b, 16, "%02d.szs", i); n.push_back(b); } return count ? ++opened : 0; }
face::Pixels read(int, const std::string& name) { const int i = std::stoi(name); if (i == 6) return {}; face::Pixels p(face::kBytes, 0); for (int y = 0; y < 256; ++y) for (int x = 0; x < 256; ++x) { const bool in = std::hypot(x - 128, y - 150) < 80, eye = std::hypot(x - 100, y - 140) < 10 || std::hypot(x - 156, y - 140) < 10; auto* q = &p[(y * 256 + x) * 4]; if (in) { q[0] = eye ? 20 : 120 + i * 3; q[1] = eye ? 20 : 220 - i * 4; q[2] = eye ? 20 : 90 + (i * 37) % 160; q[3] = 255; } } return p; }
void close(int o) { if (o) ++closes; } }
int main(int, char** v) {
    const std::string out = v[1]; CardsHomeActivity h; int shot = 0;
    { // Yaz0: plain bytes, a run behind itself, and what is damaged
        const std::vector<std::uint8_t> z{'Y', 'a', 'z', '0', 0, 0, 0, 8, 0, 0, 0, 0, 0, 0, 0, 0, 0xC0, 'a', 'b', 0x40, 0x01}; std::vector<std::uint8_t> o; CHECK(yaz0::unpack(z, o, 8) && std::string(o.begin(), o.end()) == "abababab"); CHECK(!yaz0::unpack(z, o, 7)); auto cut = z; cut.pop_back(); CHECK(!yaz0::unpack(cut, o, 8)); auto far = z; far[20] = 9; CHECK(!yaz0::unpack(far, o, 8)); }
    { // the middle of a wide picture, and over a colour
        std::vector<std::uint8_t> wide(400 * 100 * 4, 255); for (int y = 0; y < 100; ++y) for (int x = 0; x < 400; ++x) wide[(y * 400 + x) * 4] = x < 150 || x >= 250 ? 9 : 200; const auto s = face::square(wide.data(), 400, 100, 256); CHECK(s.size() == face::kBytes); bool all = true; for (std::size_t i = 0; i < s.size(); i += 4) all = all && s[i] == 200; CHECK(all);
        face::Pixels p{10, 20, 30, 0, 10, 20, 30, 255}; face::over(p, {1, 2, 3}); CHECK((p == face::Pixels{1, 2, 3, 255, 10, 20, 30, 255})); CHECK(face::square(nullptr, 1, 1, 4).empty());
        const std::string f = out + "/face.bin"; CHECK(face::save(s, f.c_str()) && face::load(false, f.c_str()) == s && face::load(true, f.c_str()).size() == face::kSmallBytes); CHECK(!face::save(p, f.c_str())); CHECK(face::load(true, "/nowhere").empty()); }
    constexpr std::uint64_t hour = 3600ULL * 1000000000ULL; const std::time_t now = std::time(nullptr); const std::tm d = *std::localtime(&now);
    h.m_core.c.playtime = {{1, 312 * hour}, {2, 84 * hour}, {3, 900 * hour}, {4, 0}}; h.m_core.c.playDays = {{(d.tm_year + 1900) * 10000 + (d.tm_mon + 1) * 100 + d.tm_mday, 5 * hour + hour / 3}, {20200101, 99 * hour}};
    h.m_catalog.a = {{1, "The Legend of Zelda: Tears of the Kingdom"}, {2, "Kirby"}}; h.loadAvatar();
    const auto head = [](const char* t) { CardsSheet::Row r; r.label = t; r.header = true; r.enabled = false; return r; }; const auto row = [](const char* t) { CardsSheet::Row r; r.label = t; r.onA = [] {}; return r; };
    CardsSheet::Section home{"Inicio", {head("Perfil"), h.profileRow(), head("Juegos"), row("Preguntar quién juega"), row("Orden de la biblioteca"), row("Cerrar homebrew al volver al inicio"), row("Buscar programas nuevos"), head("Pestañas"), row("Juegos"), row("Homebrew"), row("Sistema"), row("Multimedia")}, "home"}; home.key = "home"; CardsSheet::Section other{"Apariencia", {row("Fondo")}, "palette"}; other.category = 1;
    h.m_sheet.open("Ajustes", {home, other}, 0, 0); h.m_sheet.setCategories({{"Inicio", "home"}, {"Apariencia", "palette"}}); h.m_sheet.enterPage();
    float a = 0; const auto run = [&](int n) { for (int i = 0; i < n; ++i) { h.m_time += 1 / 60.f; h.m_sheet.update(1 / 60.f); h.updateFaces(); h.pumpFace(); std::this_thread::sleep_for(std::chrono::microseconds(300)); } };
    const auto picture = [&](const char* n) { auto* s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1280, 720); nxui::Renderer r; r.c = cairo_create(s); for (int i = 0; i < 24; ++i) { cairo_set_source_rgb(r.c, .043, .071, .125); cairo_paint(r.c); h.m_sheet.render(r, h.m_chrome); if (a > 0) h.drawFaces(r, a); run(2); } char f[256]; std::snprintf(f, sizeof f, "%s/%02d-%s.png", out.c_str(), ++shot, n); cairo_surface_write_to_png(s, f); cairo_destroy(r.c); cairo_surface_destroy(s); };
    const auto press = [&](B b) { nxui::Input in; in.down = static_cast<std::uint64_t>(b); h.m_sheet.handleInput(in, .016f); nxui::Input no; h.m_sheet.handleInput(no, .016f); run(20); };
    run(20); picture("perfil"); picture("perfil"); CHECK(h.m_face && h.m_sheet.row() == 1);
    press(B::DDown); CHECK(h.m_sheet.row() == 3); for (int i = 0; i < 9; ++i) press(B::DDown); CHECK(h.m_sheet.row() == 11); picture("abajo"); for (int i = 0; i < 9; ++i) press(B::DUp); CHECK(h.m_sheet.row() == 1); picture("arriba");
    press(B::A); CHECK(h.m_userSelect->title == "Imagen de perfil" && h.m_userSelect->b.size() == 3); CHECK(h.m_userSelect->press("Elegir de la Galería") && h.gallery == 3);
    CHECK(h.m_userSelect->press("Elegir de la consola")); a = 1; run(600); picture("consola"); CHECK(h.m_faces); // 39: one could not be read
    const auto face = [&](B b, int n = 4) { nxui::Input in; in.down = static_cast<std::uint64_t>(b); h.handleFacesInput(in); run(n); };
    face(B::DRight); face(B::DDown); face(B::R); face(B::R); picture("consola-color"); for (int i = 0; i < 9; ++i) face(B::DDown); run(60); picture("consola-final");
    nxui::Input in; const auto finger = [&](float x, float y, int what) { in.x = x; in.y = y; if (what == 0) { in.startX = x; in.startY = y; } in.pressed = what == 0; in.touching = what < 2; in.up = what == 2; in.slid = std::abs(x - in.startX) + std::abs(y - in.startY) > 22; h.handleFacesInput(in); run(1); };
    finger(700, 300, 0); for (int i = 1; i < 40; ++i) finger(700, 300 + i * 12, 1); finger(700, 780, 2); run(120); picture("consola-dedo"); CHECK(h.closed == 0); // sliding neither chooses nor closes
    std::system(("mkdir -p '" + out + "/sdmc:/config/OmniLaunch'").c_str()); (void)!chdir(out.c_str());
    face(B::A, 0); run(300); CHECK(h.m_core.c.cards.topUser == 101 && h.closed == 1 && h.loads == 2); (void)!chdir(v[2] ? v[2] : "/"); run(60);
    h.m_faces.reset(); std::this_thread::sleep_for(std::chrono::milliseconds(50)); CHECK(closes == 1); a = 0; picture("nueva"); h.askFace(); CHECK(h.m_userSelect->b.size() == 4 && h.m_userSelect->press("Usar la del usuario") && h.m_core.c.cards.topUser == -1);
    count = 0; h.openFaces(); a = 1; run(60); picture("sin-imagenes"); { nxui::Input no; no.down = static_cast<std::uint64_t>(B::A); h.handleFacesInput(no); }
    std::printf(bad ? "%d wrong\n" : "all good\n", bad); return bad ? 1 : 0; }
