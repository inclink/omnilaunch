// The real CardsSheet.cpp on the PC (Ronda 72): sections with group titles.
// Up / Down never stand on a title, a title stays in sight above the first
// row of its group, and pictures of each step are written.
// Ronda 73: who and which console above the sections, rows that open a
// screen, the wave rows dim while the wave is off, and the button bar.
//   bash tools/settings_test/test.sh [folder]
#include "cards/CardsSheet.hpp"
#include "sheetfake.hpp"
#include <cassert>

#include "chrome.hpp"

using cards::CardsSheet;
static CardsSheet::Row title(const char* t) { CardsSheet::Row r; r.header = true; r.enabled = false; r.label = t; return r; }
static CardsSheet::Row row(const char* t, int kind = 0) {
    CardsSheet::Row r; r.label = t; static bool on = true; static float v = 0.6f;
    if (kind == 1) r.toggle = [] { return on; };
    if (kind == 2) { r.value = [] { return std::string("Barras"); }; r.onChange = [](int) {}; }
    if (kind == 3) { r.slider = [] { return v; }; r.value = [] { return std::string("60%"); }; r.onChange = [](int) {}; }
    if (kind == 4) r.onA = [] {};
    if (kind == 5) r.detail = "Aparece tras 30 segundos sin actividad";
    return r;
}

int main(int argc, char** argv) {
    const std::string out = argc > 1 ? argv[1] : "/tmp/settings_test";
    std::vector<CardsSheet::Section> secs;
    const char* icons[] = {"home", "grid", "palette", "monitor", "lock", "music", "speaker", "tag", "wifi", "pad", "gear", "update", "dots"};
    const char* names[] = {"Inicio", "Biblioteca", "Apariencia", "Pantalla", "Pantalla de bloqueo", "Música", "Sonido y avisos", "Imágenes",
                           "Internet", "Mandos y Bluetooth", "Sistema", "Actualizaciones", "Acerca de"};
    for (int i = 0; i < 13; ++i) secs.push_back({names[i], {}, icons[i], {0.5f, 0.5f, 0.5f, 1}});
    auto& m = secs[5].rows; // Music, as kLayout lays it out
    m = {title("Reproducción"), row("Música de fondo", 4), row("Aleatorio", 1), row("Repetir canción", 1),
         title("Visualizador"), row("Pantalla de música", 2), row("Ola de música", 1), row("Estilo de la ola", 2), row("Color de la ola", 2),
         row("Opacidad de la ola", 3), row("Altura de la ola", 3), row("30 FPS en la pantalla de música", 1)};
    m[5].detail = "Aparece tras 30 segundos sin actividad";
    m[1].opens = true;
    static bool wave = true; static int steps = 0;
    m[6].toggle = [] { return wave; }; m[6].onChange = [](int) { wave = !wave; };
    for (int k : {7, 8, 9, 10}) { m[k].active = [] { return wave; }; m[k].onChange = [](int) { ++steps; }; }
    m[7].value = [] { return std::string("Barras"); };
    auto& a = secs[12].rows; a = {row("Prisma HOME"), row("Programas instalados")}; // no titles at all
    a[0].value = [] { return std::string("b115"); }; a[0].enabled = false; // an info row
    auto& net = secs[8].rows; net = {title("Conexión"), row("Red", 4), row("Dirección IP"), row("Revisar la conexión", 4)};
    net[1].opens = true; net[1].value = [] { return std::string("Casa 5G"); };
    net[2].value = [] { return std::string("192.168.1.40"); }; net[2].enabled = false;

    CardsSheet sheet; cards::CardsChrome chrome; int shot = 0;
    auto press = [&](nxui::Button b) { nxui::Input in; in.down = static_cast<int>(b); sheet.handleInput(in, 0.016f); nxui::Input none; sheet.handleInput(none, 0.016f); };
    auto picture = [&](const char* what) {
        cairo_surface_t* s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1280, 720); nxui::Renderer r; r.c = cairo_create(s);
        cairo_set_source_rgb(r.c, 0.1, 0.12, 0.2); cairo_paint(r.c);
        for (int i = 0; i < 40; ++i) sheet.update(0.016f);
        for (int i = 0; i < 24; ++i) { cairo_set_source_rgb(r.c, 0.1, 0.12, 0.2); cairo_paint(r.c); sheet.render(r, chrome); } // the section's ease-in runs per frame
        char name[256]; std::snprintf(name, sizeof name, "%s/%02d-%s.png", out.c_str(), ++shot, what);
        cairo_surface_write_to_png(s, name); cairo_destroy(r.c); cairo_surface_destroy(s);
        std::printf("  %s: row %d\n", what, sheet.row()); };
    auto& rows = [&]() -> std::vector<CardsSheet::Row>& { return m; }();
    auto onTitle = [&] { return rows[static_cast<std::size_t>(sheet.row())].header; };

    sheet.open("Ajustes", secs, 5, 0);
    sheet.setProfile({"Martín", "Switch de Martín", {}});
    picture("musica-lista");
    std::printf("  bar: %s\n", ui::glyph::lastHints.c_str());
    assert(ui::glyph::lastHints == "A Abrir | L R Categoría | B Atrás");
    press(nxui::Button::A); // into the rows: the first title is skipped
    assert(sheet.row() == 1 && !onTitle());
    picture("musica-primera");
    assert(ui::glyph::lastHints == "A Abrir | ZL ZR Sección | L R Categoría | B Atrás"); // opens a screen
    for (int i = 0; i < 3; ++i) press(nxui::Button::DDown);
    assert(sheet.row() == 5); // past "VISUALIZADOR"
    for (int i = 0; i < 10; ++i) { press(nxui::Button::DDown); assert(!onTitle()); }
    assert(sheet.row() == 11);
    picture("musica-ultima");
    // The wave off: its rows dim and take no change; on again, they do.
    for (int i = 0; i < 5; ++i) press(nxui::Button::DUp);
    assert(sheet.row() == 6);
    press(nxui::Button::A); assert(!wave);
    press(nxui::Button::DDown); press(nxui::Button::DRight); press(nxui::Button::A);
    assert(steps == 0 && sheet.row() == 7);
    picture("ola-apagada");
    std::printf("  bar: %s\n", ui::glyph::lastHints.c_str());
    assert(ui::glyph::lastHints == "ZL ZR Sección | L R Categoría | B Atrás");
    press(nxui::Button::DUp); press(nxui::Button::A); assert(wave);
    press(nxui::Button::DDown); press(nxui::Button::DRight); assert(steps == 1);
    picture("ola-encendida");
    std::printf("  bar: %s\n", ui::glyph::lastHints.c_str());
    assert(ui::glyph::lastHints == "+ Cambiar | ZL ZR Sección | L R Categoría | B Atrás");
    for (int i = 0; i < 6; ++i) press(nxui::Button::DDown);
    for (int i = 0; i < 12; ++i) { press(nxui::Button::DUp); assert(!onTitle()); }
    assert(sheet.row() == 1);
    picture("musica-arriba"); // the first title is in sight again
    sheet.open("Ajustes", secs, 12, 0);
    press(nxui::Button::A);
    assert(sheet.row() == 0);
    picture("acerca-sin-titulos");
    std::printf("  bar: %s\n", ui::glyph::lastHints.c_str());
    assert(ui::glyph::lastHints == "L R Categoría | B Atrás"); // only shows something
    sheet.open("Ajustes", secs, 8, 0);
    press(nxui::Button::A);
    picture("internet");
    sheet.open("Imagen de fondo", {{"Imagen de fondo", {row("Elegir", 4)}, "", {1, 1, 1, 1}}});
    picture("hoja-simple"); // another title: no profile, one column
    std::printf("  bar: %s\n", ui::glyph::lastHints.c_str());
    assert(ui::glyph::lastHints == "A Seleccionar | B Atrás");
    // Ronda 75: the menu music, each song with its cover and its length (one
    // still loading: the note on a plain square, no second line yet).
    {
        static nxui::Texture cover;
        CardsSheet::Section mm{"Música del menú", {}, "music", {1, 1, 1, 1}};
        mm.rows.push_back(row("Predeterminada", 1));
        const char* songs[] = {"Atardecer en la playa", "Ciudad de noche (versión larga con un nombre muy largo)", "Sin portada"};
        for (int i = 0; i < 3; ++i) {
            auto r = row(songs[i], 1);
            r.pictureIcon = "music";
            r.picture = [i]() -> const nxui::Texture* { return i == 1 ? nullptr : &cover; };
            r.pictureK = [] { return 1.f; };
            r.subline = [i] { return i == 1 ? std::string() : std::string(i == 0 ? "3:25" : "1:02:07"); };
            mm.rows.push_back(std::move(r));
        }
        sheet.open("Música del menú", {mm});
        press(nxui::Button::DDown);
        picture("musica-del-menu");
        assert(sheet.row() == 1);
    }
    // Version 1.1: a section with its own content instead of rows.
    {
        static int got = 0; static bool busy = false, stays = true; static bool inIt = false;
        auto with = secs;
        with[9].rows.clear(); with[9].key = "pads";
        with[9].panel.draw = [](nxui::Renderer& r, const nxui::Rect& a, float k, bool focus) { inIt = focus; r.drawRoundedRect(a, {1, 1, 1, 0.1f * k}, 24); };
        with[9].panel.input = [](nxui::Input&) { ++got; return stays; };
        with[9].panel.busy = [] { return busy; };
        sheet.open("Ajustes", with, 9, 0);
        assert(sheet.sectionKey() == "pads");
        press(nxui::Button::DUp); assert(got == 0 && sheet.section() == 8); press(nxui::Button::DDown); // the sections first
        press(nxui::Button::A); got = 0; press(nxui::Button::DDown); picture("seccion-propia"); assert(got > 0 && inIt);
        stays = false; press(nxui::Button::DLeft); picture("seccion-propia-fuera"); assert(!inIt && sheet.section() == 9);
        press(nxui::Button::DRight); press(nxui::Button::B); picture("seccion-propia-b"); assert(!inIt && sheet.isOpen() && !sheet.isClosing());
        press(nxui::Button::A); busy = true; press(nxui::Button::L); press(nxui::Button::B); assert(sheet.section() == 9); busy = false; // an order half done
        press(nxui::Button::L); assert(sheet.section() == 8);
        sheet.open("otra", {{"x", {row("a", 4)}}}); sheet.open("Ajustes", with, 9, 0); sheet.enterPage(); picture("directo"); assert(inIt);
        press(nxui::Button::B); assert(!sheet.isClosing()); press(nxui::Button::B); assert(sheet.isClosing()); // opened straight on it: the list first (2.6)
    }
    // 2.0: a sheet that is only that section: a window, with nothing beside it.
    {
        static int got = 0; static bool stays = true;
        CardsSheet::Section s; s.title = "Mandos"; s.key = "pads";
        s.panel.draw = [](nxui::Renderer& r, const nxui::Rect& a, float k, bool focus) { assert(focus); r.drawRoundedRect(a, {1, 1, 1, 0.1f * k}, 24); };
        s.panel.input = [](nxui::Input&) { ++got; return stays; };
        sheet.close(); sheet.open("Mandos", {s});
        assert(sheet.sectionKey() == "pads"); assert(sheet.panelArea().x == 202.f && sheet.panelArea().width == 876.f);
        press(nxui::Button::DDown); assert(got > 0); picture("ventana");
        stays = false; press(nxui::Button::DLeft); press(nxui::Button::L); assert(sheet.isOpen() && !sheet.isClosing());
        press(nxui::Button::B); assert(sheet.isClosing());
    }
    // 2.3: the places always on the left, each with all it has in one list.
    {
        auto& t = nxui::I18n::instance(); auto tr = [&](const char* k) { return t.tr(std::string("cards.") + k); };
        const std::vector<CardsSheet::Category> places = {{tr("set_home"), "home"}, {tr("set_look"), "palette"}, {tr("set_display"), "monitor"}, {tr("set_sound"), "speaker"}, {tr("set_notices"), "bell"},
            {tr("set_connections"), "wifi"}, {tr("tile_controllers"), "pad"}, {tr("grp_storage"), "drive"}, {tr("set_system"), "gear"}, {tr("set_updates"), "update"}};
        std::vector<CardsSheet::Section> all; static int got = 0;
        const auto place = [&](const char* key, int cat, std::vector<CardsSheet::Row> rows) { CardsSheet::Section s{key, std::move(rows), "dots", {1, 1, 1, 1}}; s.key = key; s.category = cat; all.push_back(std::move(s)); };
        const auto T = [&](const char* k) { return title(tr(k).c_str()); };
        const auto R = [&](const char* k, int kind) { auto r = row(tr(k).c_str(), kind); r.detail = "Lo que hace esta opción"; return r; };
        { std::vector<CardsSheet::Row> v{T("grp_games"), R("ask_user", 1), R("set_user_icon", 2), R("sort_library", 2), R("set_reset_order", 4), R("set_run_color", 2), R("set_hb_close", 1), R("set_scan", 4), T("set_tabs")};
          for (int i = 0; i < 12; ++i) { auto r = row("Pestaña", 1); r.onMove = [](int) { return false; }; r.detail = tr("set_tabs_how"); v.push_back(r); } place("home", 0, v); }
        place("look", 1, {R("set_clock24", 2)});
        place("display", 2, {T("grp_tv"), R("tv_size", 4), R("tv_sound", 2), R("tv_cec", 1), R("tv_burn_in", 1), T("pg_handheld"), R("set_auto_brightness", 1), R("set_batt_number", 1), R("set_batt_color", 2), T("pg_lock"), R("set_pin", 1), R("set_pin_change", 4), R("set_lock_boot", 1), R("set_lock_dim", 3)});
        place("sound", 3, {T("pg_volume"), R("set_music", 1), R("set_music_volume", 3), R("set_sounds", 1), R("set_sfx_volume", 3), T("set_menu_music"), R("set_menu_music", 4), R("set_shuffle", 1), R("set_repeat", 1)});
        place("notices", 4, {R("set_notice_sound", 1), R("set_rumble", 1), R("set_notice_led", 1)}); place("connections", 5, {R("net_ip", 0)});
        for (const char* k : {"tile_controllers", "map_title"}) { place(k, 6, {}); all.back().inside = std::string(k) == "map_title"; all.back().title = tr(k); all.back().panel.draw = [](nxui::Renderer& r, const nxui::Rect& a, float k2, bool) { r.drawRoundedRect(a, {1, 1, 1, 0.1f * k2}, 24); }; all.back().panel.input = [](nxui::Input&) { ++got; return false; }; }
        place("storage", 7, {R("sto_title", 4)}); place("console", 8, {R("set_language", 2)}); place("updates", 9, {R("report", 4)});
        const auto finger = [&](float x, float y, bool down, bool up) { nxui::Input in; in.x = x; in.y = y; in.td = down; in.tt = !up; in.tu = up; sheet.handleInput(in, .016f); };
        const auto tap = [&](float x, float y) { finger(x, y, true, false); finger(x, y, false, true); };
        const auto open = [&](int s = 0, int r = 0) { sheet.close(); sheet.open("Ajustes", all, s, r); sheet.setProfile({"Martín", "Switch de Martín", {}}); sheet.setCategories(places); };
        open(); picture("inicio"); assert(sheet.covers() && sheet.sectionKey() == "home" && ui::glyph::lastHints == "A Abrir | L R Categoría | B Atrás");
        press(nxui::Button::DUp); assert(sheet.sectionKey() == "home"); press(nxui::Button::DDown); press(nxui::Button::DDown); assert(sheet.sectionKey() == "display"); picture("pantalla");
        press(nxui::Button::L); press(nxui::Button::L); press(nxui::Button::L); assert(sheet.sectionKey() == "updates"); press(nxui::Button::R); press(nxui::Button::R); press(nxui::Button::R); assert(sheet.sectionKey() == "display");
        press(nxui::Button::A); assert(sheet.row() == 1); picture("pantalla-fila"); press(nxui::Button::ZR); assert(sheet.row() == 6); picture("pantalla-zr"); press(nxui::Button::ZR); assert(sheet.row() == 10); press(nxui::Button::ZR); assert(sheet.row() == 10);
        for (int i = 0; i < 9; ++i) press(nxui::Button::DDown); assert(sheet.row() == 13); picture("pantalla-final"); press(nxui::Button::ZL); assert(sheet.row() == 10 || sheet.row() == 6); press(nxui::Button::ZL); press(nxui::Button::ZL); assert(sheet.row() == 1);
        press(nxui::Button::DLeft); picture("pantalla-fuera"); assert(ui::glyph::lastHints.rfind("A Abrir", 0) == 0); press(nxui::Button::B); assert(sheet.isClosing()); // left on a row with nothing to change: the places
        open(3); press(nxui::Button::DRight); press(nxui::Button::DDown); picture("sonido"); press(nxui::Button::DLeft); assert(sheet.row() == 2); press(nxui::Button::B); assert(!sheet.isClosing()); press(nxui::Button::B); assert(sheet.isClosing());
        open(0, 20); sheet.enterPage(); picture("pestanas"); assert(sheet.row() == 20); sheet.open("Ajustes", all, 0, 14); picture("pestanas-igual"); assert(sheet.row() == 14); // made again: it does not jump
        for (int i = 0; i < 30; ++i) { press(nxui::Button::DUp); assert(!all[0].rows[std::size_t(sheet.row())].header); } assert(sheet.row() == 1); picture("arriba");
        // By finger: a place, a switch, and nothing outside the list.
        open(); picture("inicio-2"); tap(100, 98 + 58 * 4 + 20); assert(sheet.sectionKey() == "notices"); picture("avisos"); tap(600, 640); assert(sheet.sectionKey() == "notices"); tap(600, 180); assert(sheet.row() == 1); tap(100, 98 + 58 * 6 + 20); assert(sheet.sectionKey() == "tile_controllers");
        picture("mandos"); tap(1190, 62); assert(sheet.sectionKey() == "tile_controllers"); press(nxui::Button::A); sheet.goInside("map_title"); assert(sheet.sectionKey() == "map_title"); picture("asignar"); press(nxui::Button::B); assert(sheet.sectionKey() == "tile_controllers" && !sheet.isClosing()); /* one step at a time (2.6) */ press(nxui::Button::B); assert(!sheet.isClosing()); press(nxui::Button::B); assert(sheet.isClosing());
        open(); picture("inicio-3"); finger(700, 500, true, false); finger(700, 100, false, false); finger(700, 100, false, true); picture("arrastrado"); assert(sheet.row() > 3 && sheet.isOpen());
        open(sheet.find("notices"), 0); sheet.enterPage(); press(nxui::Button::B); assert(!sheet.isClosing()); press(nxui::Button::B); assert(sheet.isClosing()); // straight on a page: to the list, then out
        // 3.3: the background is one row, and it is seen behind Settings while it is chosen.
        {
            static int ground = 0, which = 1; static const char* pic = std::getenv("PRISMA_WAVE");
            const char* names[] = {"wall_game_art", "bg_waves", "default_bg_blue", "bg_picture", "set_shuffle_wall"};
            auto bg = R("set_wallpaper", 2); bg.detail = tr("set_wallpaper_desc"); bg.value = [=] { return tr(names[which]); }; bg.onChange = [](int d) { which = (which + d + 5) % 5; }; bg.onA = [] {};
            bg.ground = [](nxui::Renderer& r, float a) { ++ground; r.wave(pic, a); return true; };
            auto shape = R("ps3_shape", 2), tone = R("ps3_colour", 2); shape.value = [=] { return tr("ps3_auto"); }; tone.value = [=] { return tr("ps3_month"); }; shape.active = [] { return which == 1; }; shape.ground = bg.ground;
            const auto before = all[1]; all[1].rows = {T("pg_images"), R("set_clock24", 2), T("grp_backgrounds"), bg, shape, tone, R("set_darken", 3), R("set_bg_motion", 1)};
            open(1); picture("fondo-lista"); assert(ground == 0); press(nxui::Button::A); picture("fondo-otra"); assert(ground == 0); press(nxui::Button::DDown); picture("fondo"); assert(ground > 0);
            press(nxui::Button::DRight); assert(which == 2 && sheet.isOpen()); picture("fondo-azul"); press(nxui::Button::DLeft); press(nxui::Button::DLeft); assert(which == 0);
            press(nxui::Button::DUp); picture("fondo-se-va"); ground = 0; picture("fondo-se-fue"); assert(ground == 0); all[1] = before;
        }
        // One opened over Settings: solid, and back without coming in again.
        open(); sheet.open("Amigos", {{"", {row("a", 4)}}}); assert(sheet.covers() && sheet.inSettings()); picture("encima"); sheet.open("Ajustes", all, 0, 0); assert(sheet.covers()); sheet.close(); sheet.open("Amigos", {{"", {row("a", 4)}}}); assert(!sheet.covers());
    }
    // "Play with friends" (2.4, 2.5: CardsOnlinePlay.cpp) and "Friends" (CardsFriends.cpp): a group title in a small
    // sheet, and the list made again while it is open.
    {
        auto& t = nxui::I18n::instance(); auto tr = [&](const char* k) { return t.tr(std::string("cards.") + k); };
        bool code = true;
        const auto one = [&](const char* label, const char* detail, int kind) { auto r = row(tr(label).c_str(), kind); r.detail = tr(detail); return r; };
        const auto rooms = [&](int n, int at) {
            auto ask = one("online_code", "online_code_desc", 1); ask.toggle = [&code] { return code; }; ask.onA = [&code] { code = !code; };
            auto pals = one("friends_title", "friends_desc", 4); pals.opens = true;
            std::vector<CardsSheet::Row> v{one("online_make", "online_make_desc", 4), ask, one("online_near", "online_near_desc", 4), pals, title(tr("online_rooms").c_str())};
            for (int i = 0; i < n; ++i) { auto r = row(i ? "Sala" : "Martín", 4); r.detail = i ? "Snes9x" : "Snes9x  ·  " + tr("online_here"); const auto w = tr(i ? "online_open" : "friend"); r.value = [w] { return w; }; r.opens = true; v.push_back(r); }
            if (!n) { CardsSheet::Row none; none.label = tr("online_looking"); none.enabled = false; v.push_back(none); }
            sheet.open(tr("online_title"), {{"", v}}, 0, at);
        };
        sheet.close(); rooms(0, 0); picture("linea-buscando"); assert(sheet.row() == 0);
        rooms(2, 0); picture("linea-salas"); press(nxui::Button::DDown); press(nxui::Button::A); assert(sheet.row() == 1 && !code);
        for (int i = 0; i < 3; ++i) press(nxui::Button::DDown);
        assert(sheet.row() == 5); picture("linea-sala");
        rooms(3, 6); assert(sheet.row() == 6); rooms(0, 0); assert(sheet.row() == 0);
        const auto friends = [&](int n, int at) {
            auto mine = one("friends_mine", "friends_mine_desc", 4); mine.value = [] { return std::string("K7Q2-M8XD"); };
            std::vector<CardsSheet::Row> v{mine, one("friends_notify", "friends_notify_desc", 1), one("friends_add", "friends_add_desc", 4), title(tr("friends_list").c_str())};
            for (int i = 0; i < n; ++i) { auto r = row(i ? "Ana" : "Martín", 4); r.value = [] { return std::string("ABCD-EFGH"); }; v.push_back(r); }
            if (!n) { CardsSheet::Row none; none.label = tr("friends_none"); none.enabled = false; v.push_back(none); }
            sheet.open(tr("friends_title"), {{"", v}}, 0, at);
        };
        friends(0, 0); picture("amigos-vacio"); friends(2, 5); assert(sheet.row() == 5); picture("amigos");
        press(nxui::Button::B); assert(sheet.isClosing());
    }
    // 4.8: the rows of a small sheet go with the finger, point by point, and glide after it.
    {
        std::vector<CardsSheet::Row> v; for (int i = 0; i < 20; ++i) { auto r = row(("Fila " + std::to_string(i + 1)).c_str(), 4); if (i % 3 == 1) r.detail = "Una descripción bastante larga que no cabe en una sola línea y que por eso ocupa dos, para que esta fila sea más alta que las demás de la lista"; r.onA = [&] { std::printf("!! pressed\n"); assert(false); }; v.push_back(r); }
        sheet.close(); sheet.open("Lista", {{"", v}}); picture("chica");
        const auto finger = [&](float y, bool down, bool up) { nxui::Input in; in.x = 640; in.y = y; in.td = down; in.tt = !up; in.tu = up; sheet.handleInput(in, .016f); sheet.update(1 / 60.f); };
        finger(500, true, false); for (int i = 1; i <= 10; ++i) finger(500 - 13.f * i, false, false); finger(370, false, true); // about two rows, and a push
        { cairo_surface_t* s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1280, 720); nxui::Renderer r; r.c = cairo_create(s); cairo_set_source_rgb(r.c, .1, .12, .2); cairo_paint(r.c); sheet.render(r, chrome); cairo_surface_write_to_png(s, (out + "/chica-dedo.png").c_str()); cairo_destroy(r.c); cairo_surface_destroy(s); }
        const int then = sheet.row(); assert(then >= 1); picture("chica-sigue"); assert(sheet.row() > then); const int there = sheet.row();
        finger(200, true, false); for (int i = 1; i <= 6; ++i) finger(200 + 70.f * i, false, false); finger(620, false, true); picture("chica-vuelve"); assert(sheet.row() < there); press(nxui::Button::DDown); picture("chica-botones");
        for (int i = 0; i < 25; ++i) press(nxui::Button::DDown); assert(sheet.row() == 19); picture("chica-final"); for (int i = 0; i < 25; ++i) press(nxui::Button::DUp); assert(sheet.row() == 0); picture("chica-arriba"); sheet.close();
    }
    // 4.7: the page keeps its place and size, also from inside; HOME takes all of
    // it out without opening anything; rows changed in place keep the chosen one.
    {
        auto one = secs; one[0].key = "a"; one[1].key = "b"; one[0].rows = {row("uno", 4), row("dos", 4), row("tres", 4)}; one[0].rows[0].badge = "Beta"; one[0].rows[1].busy = [] { return true; };
        int left = 0; sheet.close(); sheet.onClosed([&] { ++left; }); sheet.open("Ajustes", one, 0, 0);
        const auto was = sheet.panelArea(); assert(was.x == 353.f && was.width == 876.f); press(nxui::Button::A); picture("marcas"); assert(sheet.panelArea().x == was.x && sheet.panelArea().width == was.width);
        press(nxui::Button::DDown); press(nxui::Button::DDown); assert(sheet.row() == 2);
        assert(sheet.setRows("a", {row("nuevo", 4), row("uno", 4), row("dos", 4), row("tres", 4)}) && sheet.row() == 3); assert(sheet.setRows("a", {row("uno", 4)}) && sheet.row() == 0); assert(sheet.setRows("b", {row("x", 4)}) && sheet.setRows("nada", {}));
        assert(sheet.covers()); sheet.leaveHome(); assert(sheet.isClosing() && !sheet.covers() && left == 0 && !sheet.setRows("a", {})); for (int i = 0; i < 30; ++i) sheet.update(0.016f); assert(!sheet.isOpen());
        sheet.open("Ajustes", one, 0, 0); sheet.open("Encima", {{"", {row("a", 4)}}}); sheet.leaveHome(); for (int i = 0; i < 30; ++i) sheet.update(0.016f); assert(!sheet.isOpen() && left == 0);
    }
    std::printf("OK\n");
}
