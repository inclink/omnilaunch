#include "cards/CardsHomeActivity.hpp"
#include "bluetooth/BluetoothManager.hpp"
#include "chrome.hpp"
using namespace cards; using B = nxui::Button;
void nxui::Renderer::drawMesh(const Vec2* p, const Color* k, int n) { for (int i = 0; i + 2 < n; i += 3) { auto* g = cairo_pattern_create_radial(p[i].x, p[i].y, 0, p[i].x, p[i].y, std::max(1.f, std::hypot(p[i + 1].x - p[i].x, p[i + 1].y - p[i].y))); cairo_pattern_add_color_stop_rgba(g, 0, k[i].r, k[i].g, k[i].b, k[i].a); cairo_pattern_add_color_stop_rgba(g, 1, k[i].r, k[i].g, k[i].b, 0); cairo_new_path(c); cairo_move_to(c, p[i].x, p[i].y); cairo_line_to(c, p[i + 1].x, p[i + 1].y); cairo_line_to(c, p[i + 2].x, p[i + 2].y); cairo_close_path(c); cairo_set_source(c, g); cairo_fill(c); cairo_pattern_destroy(g); } }
static int bad = 0;
#define CHECK(x) do { if (!(x)) { ++bad; std::printf("!! line %d: %s\n", __LINE__, #x); } } while (0)
static BtmAudioDevice device(int n, const char* name) { BtmAudioDevice d{}; d.addr.address[5] = std::uint8_t(n); std::strcpy(d.name, name); return d; }
int main(int, char** v) {
    const std::string out = v[1]; CardsHomeActivity h; int shot = 0;
    CardsHomeActivity::SettingsMap all; h.addBluetoothSettings(all); h.addAboutSettings(all);
    std::vector<CardsSheet::Section> secs{all["about"], all["bluetooth"]}; secs[0].key = "about"; secs[0].icon = "gear"; secs[1].key = "bluetooth"; secs[1].icon = "bluetooth"; secs[1].category = 1;
    const auto run = [&](int n) { for (int i = 0; i < n; ++i) { h.m_time += 1 / 60.f; h.m_sheet.update(1 / 60.f); h.pumpBluetoothPage(); } };
    const auto press = [&](B b) { nxui::Input in; in.down = int(b); h.m_sheet.handleInput(in, .016f); nxui::Input no; h.m_sheet.handleInput(no, .016f); run(20); };
    const auto picture = [&](const char* n) { run(30); auto* s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1280, 720); nxui::Renderer r; r.c = cairo_create(s); for (int i = 0; i < 24; ++i) { cairo_set_source_rgb(r.c, .05, .07, .12); cairo_paint(r.c); h.m_sheet.render(r, h.m_chrome); h.drawEgg(r); } char f[256]; std::snprintf(f, sizeof f, "%s/%02d-%s.png", out.c_str(), ++shot, n); cairo_surface_write_to_png(s, f); cairo_destroy(r.c); cairo_surface_destroy(s); };
    const auto labels = [&] { std::string s; for (const auto& r : h.bluetoothRows()) s += r.label + "|"; return s; };
    h.m_sheet.open("Ajustes", secs, 1, 0); h.m_sheet.setCategories({{"Acerca de", "gear"}, {"Bluetooth", "bluetooth"}});
    h.m_sheet.enterPage(); picture("apagado"); CHECK(h.bluetoothRows().size() == 1);
    press(B::A); CHECK(bluetooth::radio && h.m_bt.on); run(60); picture("encendido"); CHECK(labels() == "Bluetooth|Buscar dispositivos|Dispositivos vinculados|Ningún dispositivo vinculado|"); CHECK(h.m_sheet.row() == 0);
    press(B::DDown); press(B::A); CHECK(bluetooth::looking); picture("buscando"); CHECK(labels() == "Bluetooth|Buscar dispositivos|Dispositivos cercanos|Buscando|Dispositivos vinculados|Ningún dispositivo vinculado|"); CHECK(h.m_sheet.row() == 1);
    bluetooth::near = {device(1, "WH-1000XM4"), device(2, "JBL Flip 6")}; picture("encontrados"); CHECK(h.m_sheet.row() == 1);
    press(B::DDown); CHECK(h.m_sheet.row() == 3); press(B::A); CHECK(bluetooth::asked.addr.address[5] == 1); picture("conectando");
    bluetooth::paired = {device(3, "Bocina de la sala"), device(1, "WH-1000XM4")}; bluetooth::connected = device(1, "WH-1000XM4"); picture("conectado"); CHECK(h.toast == "WH-1000XM4: conectado" && h.m_bt.paired[0].name == "WH-1000XM4" && h.m_bt.found.size() == 1);
    const auto at = [&](const char* name) { const auto rows = h.bluetoothRows(); for (std::size_t i = 0; i < rows.size(); ++i) if (rows[i].label == name) { rows[i].onA(); return true; } return false; };
    CHECK(at("Bocina de la sala") && h.m_userSelect->press("Conectar")); run(60); CHECK(h.m_bt.joining[5] == 3); run(16 * 60); CHECK(h.m_bt.joining[5] == 0 && h.toast.find("no responde") != std::string::npos);
    CHECK(at("WH-1000XM4") && h.m_userSelect->press("Desconectar")); run(30); CHECK(!h.m_bt.paired[1].connected); CHECK(at("WH-1000XM4") && h.m_userSelect->press("Eliminar dispositivo")); run(30); CHECK(h.m_bt.paired.size() == 1);
    CHECK(at("Buscar dispositivos") && bluetooth::looking); press(B::B); press(B::DUp); CHECK(h.m_sheet.sectionKey() == "about" && !bluetooth::looking); // left: it stops
    bluetooth::failed = true; h.m_sheet.open("Ajustes", secs, 0, 0); h.m_sheet.enterPage(); picture("acerca");
    for (int i = 0; i < 7; ++i) { nxui::Input in; in.down = int(B::A); h.m_sheet.handleInput(in, .016f); nxui::Input no; h.m_sheet.handleInput(no, .016f); run(12); CHECK(h.m_egg.open == (i == 6)); }
    h.m_egg.in = 0; run(20); picture("sorpresa"); run(50); picture("sorpresa"); nxui::Input in; in.down = int(B::B); h.handleEggInput(in); CHECK(!h.m_egg.open);
    std::printf(bad ? "%d wrong\n" : "all good\n", bad); return bad ? 1 : 0; }
