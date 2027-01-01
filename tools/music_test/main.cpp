// The real Music app of Ronda 78 on the PC: reads the tags of the test songs
// (make_songs.sh), then drives CardsMusicSheet with a fake player and draws
// each screen with cairo.
//   bash tools/music_test/test.sh [folder for the pictures]
#include "cards/CardsMusicSheet.hpp"
#include "cards/SongLibrary.hpp"
#include "core/SongInfo.hpp"
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <thread>

static cairo_t* scratch() { static cairo_t* c = cairo_create(cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 8, 8)); return c; }
static void font(cairo_t* c, float s) { cairo_select_font_face(c, "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL); cairo_set_font_size(c, s); }
nxui::Vec2 nxui::Font::measure(const std::string& s) const { font(scratch(), size); cairo_text_extents_t e; cairo_text_extents(scratch(), s.c_str(), &e); return {static_cast<float>(e.x_advance), size * 1.2f}; }
void nxui::Renderer::drawText(const std::string& s, const Vec2& p, Font* f, const Color& k, float) {
    font(c, f->size); ink(k); cairo_move_to(c, p.x, p.y + f->size * 0.96f); cairo_show_text(c, s.c_str()); cairo_new_path(c); }
void cards::CardsChrome::textMid(nxui::Renderer& r, nxui::Font& f, const std::string& s, float x, float y, const nxui::Color& k) {
    font(r.c, f.size); r.ink(k); cairo_move_to(r.c, x, y + f.size * 0.36f); cairo_show_text(r.c, s.c_str()); cairo_new_path(r.c); }
std::string cards::CardsChrome::fit(nxui::Font& f, const std::string& s, float w) {
    if (f.measure(s).x <= w) return s;
    std::string t = s;
    while (!t.empty() && f.measure(t + "...").x > w) { t.pop_back(); while (!t.empty() && (static_cast<unsigned char>(t.back()) & 0xC0) == 0x80) t.pop_back(); }
    return t + "..."; }
std::vector<std::string> cards::CardsChrome::wrap(nxui::Font& f, const std::string& s2, float w, int) {
    std::vector<std::string> o{""}; std::string word;
    for (char ch : s2 + " ") { if (ch != ' ') { word += ch; continue; } const std::string t2 = o.back().empty() ? word : o.back() + " " + word;
        if (f.measure(t2).x > w) o.push_back(word); else o.back() = t2; word.clear(); }
    return o; }
void cards::CardsChrome::icon(nxui::Renderer& r, const char* n, float cx, float cy, float h, const nxui::Color& k) {
    static std::map<std::string, cairo_surface_t*> all; auto& s2 = all[n];
    if (!s2) { s2 = cairo_image_surface_create_from_png(("romfs/icons/cards/" + std::string(n) + ".png").c_str());
        if (cairo_surface_status(s2)) { std::printf("!! no picture %s\n", n); std::exit(1); } }
    const int w = cairo_image_surface_get_width(s2), hh = cairo_image_surface_get_height(s2);
    cairo_save(r.c); const double z = h / hh; cairo_translate(r.c, cx - w * z / 2, cy - h / 2); cairo_scale(r.c, z, z);
    cairo_set_source_rgba(r.c, k.r, k.g, k.b, k.a); cairo_mask_surface(r.c, s2, 0, 0); cairo_restore(r.c); }
void cards::CardsChrome::drawCover(nxui::Renderer& r, const nxui::Texture* t, const nxui::Rect& d, float radius, const nxui::Color& k, float, float, float) {
    if (!t || !t->s) return; cairo_save(r.c); r.rr(d, radius); cairo_clip(r.c);
    const double z = std::max(d.width / t->w, d.height / t->h);
    cairo_translate(r.c, d.x + (d.width - t->w * z) / 2, d.y + (d.height - t->h * z) / 2); cairo_scale(r.c, z, z);
    cairo_set_source_surface(r.c, t->s, 0, 0); cairo_pattern_set_filter(cairo_get_source(r.c), CAIRO_FILTER_GOOD); cairo_paint_with_alpha(r.c, k.a); cairo_restore(r.c); }

using B = nxui::Button;
static int fails = 0;
#define CHECK(x) do { if (!(x)) { std::printf("!! FAIL %s (line %d)\n", #x, __LINE__); ++fails; } } while (0)

namespace cards::ps3bg { bool draw(nxui::Renderer& r, float a, bool) { r.drawRect({0, 0, 1280, 720}, {.10f, .30f, .62f, a}); return true; } }

int main(int argc, char** argv) {
    const std::string out = argc > 1 ? argv[1] : "/tmp/music_test";
    const std::string sd = out + "/sd/Musica";
    // 1. Tags.
    struct Want { const char* file; const char* title; const char* artist; const char* album; };
    const Want wants[] = {
        {"/Viaje/01 primera.mp3", "Luces de la ciudad", "Aurora Boreal", "Viaje al norte"},
        {"/Viaje/03 tercera.mp3", "Un título muy largo para ver cómo se desliza en la fila", "Aurora Boreal", "Viaje al norte"},
        {"/Noche/a.mp3", "Medianoche", "Los Faros", "Ciudad dormida"},
        {"/Noche/b.mp3", "Neón", "Los Faros", "Ciudad dormida"},
        {"/Sueltas/vieja.mp3", "Vieja escuela", "Cinta", "Casete"},
        {"/Sueltas/brisa.ogg", "Brisa", "Marea Alta", "Costa"},
        {"/Sueltas/ola.opus", "Ola", "Marea Alta", "Costa"},
        {"/sin etiquetas.mp3", "", "", ""},
    };
    for (const auto& w : wants) {
        songinfo::Tags t;
        songinfo::tags(sd + w.file, t);
        std::printf("tags %-22s title=[%s] artist=[%s] album=[%s] %.1fs\n", w.file, t.title.c_str(), t.artist.c_str(), t.album.c_str(),
                    songinfo::seconds(sd + w.file));
        CHECK(t.title == w.title); CHECK(t.artist == w.artist); CHECK(t.album == w.album);
    }

    // 2. The app.
    home::HomeAudio svc;
    const char* files[] = {"/Viaje/01 primera.mp3", "/Viaje/02 segunda.mp3", "/Viaje/03 tercera.mp3", "/Noche/a.mp3", "/Noche/b.mp3",
                           "/Noche/c.mp3", "/Sueltas/vieja.mp3", "/Sueltas/brisa.ogg", "/Sueltas/ola.opus", "/sin etiquetas.mp3"};
    for (const char* f : files) {
        std::string stem = f; stem = stem.substr(stem.rfind('/') + 1); stem = stem.substr(0, stem.rfind('.'));
        svc.homeTracks.push_back({sd + f, stem});
    }
    AppConfig cfg;
    cfg.musicFavorites = {"a.mp3", "brisa.ogg"};
    cfg.musicPlays = {{"a.mp3", 7}, {"01 primera.mp3", 3}, {"ola.opus", 1}};
    cfg.menuTracks = {sd + "/Noche/b.mp3"};
    nxui::ThreadPool pool;
    cards::SongLibrary lib;
    cards::CardsMusicSheet sheet;
    sheet.setLibrary(&lib);
    cards::CardsChrome chrome;
    sheet.open(svc, cfg, &pool);

    cairo_surface_t* surf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1280, 720);
    nxui::Renderer ren; ren.c = cairo_create(surf);
    float t = 300.f; // the menu has been on for a while: its clock is not the one of the Music app
    auto frame = [&](nxui::Input in = {}) {
        lib.pump(ren, *reinterpret_cast<nxui::ThreadPool*>(&pool), t);
        sheet.handleInput(in, svc, cfg);
        sheet.update(1.f / 60.f, svc);
        cairo_set_source_rgb(ren.c, 0, 0, 0); cairo_paint(ren.c);
        sheet.render(ren, chrome, svc);
        t += 1.f / 60.f;
    };
    auto settle = [&](int n = 50) { for (int i = 0; i < n; ++i) { ren.skipMesh = i + 1 < n; frame(); std::this_thread::sleep_for(std::chrono::milliseconds(4)); } ren.skipMesh = false; };
    auto press = [&](B b) { nxui::Input in; in.down = static_cast<std::uint64_t>(b); frame(in); settle(12); };
    auto shot = [&](const char* name) { settle(40); cairo_surface_write_to_png(surf, (out + "/" + name + ".png").c_str()); std::printf("  -> %s.png\n", name); };

    settle(120);
    shot("01-nada-sonando");
    // Play the first song: down to the Library button, open it (Songs), A on the first.
    press(B::DDown); press(B::DDown);
    { nxui::Input in; in.down = static_cast<std::uint64_t>(B::A); frame(in); }
    settle(9);
    cairo_surface_write_to_png(surf, (out + "/01b-biblioteca-entrando.png").c_str());
    std::printf("  -> 01b-biblioteca-entrando.png\n");
    press(B::R); // Albums are first
    shot("02-canciones");
    press(B::DDown); press(B::A); // play the second
    CHECK(svc.queue == home::HomeAudio::Queue::User && svc.audio.cur == 1);
    svc.audio.pos = 72;
    press(B::DDown); press(B::DDown); press(B::DDown); press(B::DDown); press(B::DDown); press(B::DDown); press(B::DDown); press(B::DDown);
    shot("03-canciones-barra-abajo");
    press(B::B); // back to now playing
    settle(60);
    shot("04-reproduciendo");
    std::printf("  triangles of the background: %d corners in a frame\n", (ren.vertices = 0, frame({}), ren.vertices));
    // The button beside Library: the waves of the menu (4.5), and back.
    CHECK(cfg.cards.musicScene == 1);
    press(B::DRight); press(B::A); settle(60); CHECK(cfg.cards.musicScene == 2); shot("04a-waves");
    { nxui::Input d; d.pressed = d.touching = true; d.x = 331; d.y = 653; frame(d); nxui::Input u; u.up = true; u.x = d.x; u.y = d.y; frame(u); }
    settle(60);
    CHECK(cfg.cards.musicScene == 1);
    // The cover goes with the finger: to the left the next song, to the right the one before; a bit, and it comes back.
    {
        settle(40); const auto swipe = [&](float dx, const char* mid, int steps = 8) { nxui::Input d; d.pressed = d.touching = true; d.x = 240; d.y = 320; frame(d); for (int i = 1; i <= steps; ++i) { nxui::Input m; m.touching = true; m.x = 240 + dx * i / steps; m.y = 322; frame(m); }
            if (mid) cairo_surface_write_to_png(surf, (out + "/" + mid + "-dedo.png").c_str()); nxui::Input u; u.up = true; u.x = 240 + dx; u.y = 322; frame(u); settle(7); if (mid) cairo_surface_write_to_png(surf, (out + "/" + mid + "-llega.png").c_str()); settle(60); };
        svc.audio.cur = 1; settle(60); const int was = svc.audio.cur; swipe(-170, "05c-siguiente"); CHECK(svc.audio.cur == was + 1 && !svc.audio.paused); swipe(170, nullptr); CHECK(svc.audio.cur == was);
        swipe(-40, nullptr, 40); CHECK(svc.audio.cur == was && !svc.audio.paused); swipe(-60, nullptr, 3); CHECK(svc.audio.cur == was + 1); svc.audio.cur = was; settle(60);
    }
    press(B::DLeft); settle(60);
    svc.audio.paused = true;
    settle(60);
    shot("05-en-pausa");
    svc.audio.paused = false;
    // The heart, at the end of the title: up from the Library button
    // (volume, controls, progress, heart), A fills it.
    press(B::DUp); press(B::DUp); press(B::DUp); press(B::DUp);
    { nxui::Input in; in.down = static_cast<std::uint64_t>(B::A); frame(in); }
    settle(10);
    shot("05b-corazon");
    CHECK(cfg.musicFavorites.size() == 3);
    press(B::DDown); press(B::DDown); press(B::DDown); press(B::DDown); // back to the Library button
    // The progress bar: up from the controls, right twice; it jumps after a rest.
    press(B::DUp); // controls -> volume? (zone 3 -> 1 -> 0 ...)
    press(B::DUp); press(B::DUp);
    { nxui::Input in; in.down = static_cast<std::uint64_t>(B::DRight); frame(in); }
    { nxui::Input in; in.down = static_cast<std::uint64_t>(B::DRight); frame(in); }
    settle(5);
    shot("06-barra-de-progreso");
    settle(60);
    std::printf("  position after seek: %.1f\n", svc.audio.pos);
    CHECK(std::abs(svc.audio.pos - 82.0) < 0.5);
    // Library: Albums (grid), open one, Artists, Favourites, Most played.
    press(B::DDown); press(B::DDown); press(B::DDown);
    press(B::A); press(B::L); // the library, from Songs to Albums
    settle(80);
    shot("07-albumes");
    CHECK(nxui::g_textures.load() >= 3); // the covers are there
    std::vector<std::string> sent;
    sheet.onShare([&](const std::vector<std::string>& p) { sent = p; });
    press(B::DRight); press(B::Y);
    shot("07b-enviar-album");
    press(B::DDown); press(B::A);
    std::printf("  album sent: %zu songs\n", sent.size());
    CHECK(sent.size() == 2);
    settle(40);
    press(B::DLeft);
    press(B::A);
    shot("08-album-abierto");
    press(B::B); press(B::R); press(B::R);
    shot("12-mas-escuchadas");
    press(B::R);
    shot("11-favoritas");
    press(B::R);
    shot("09-artistas");
    sent.clear(); press(B::Y); shot("09b-enviar-artista"); press(B::A); CHECK(!sent.empty()); settle(40);
    press(B::A);
    shot("10-artista-abierto");
    press(B::B); press(B::R); press(B::R); press(B::DDown); press(B::DDown); press(B::Y);
    shot("13-opciones");
    sent.clear(); press(B::DDown); press(B::A); CHECK(sent.size() == 1); settle(40);
    // A flick of the finger up the Songs list: it keeps going, then rests
    // inside the list (no gap past the end).
    settle(40); // the options menu is gone
    {
        nxui::Input d; d.pressed = true; d.touching = true; d.x = 600; d.y = 520; frame(d);
        for (int i = 1; i <= 6; ++i) { nxui::Input m; m.touching = true; m.x = 600; m.y = 520.f - i * 40.f; frame(m); }
        nxui::Input u; u.up = true; u.x = 600; u.y = 280; frame(u);
        settle(4);
        cairo_surface_write_to_png(surf, (out + "/14-lista-lanzada.png").c_str());
        std::printf("  -> 14-lista-lanzada.png\n");
        shot("15-lista-quieta");
    }
    // The bar at the bottom: previous by touch.
    {
        const int before = svc.audio.cur;
        nxui::Input d; d.pressed = true; d.touching = true; d.x = 940.f - 172.f; d.y = 662; frame(d);
        nxui::Input u; u.up = true; u.x = d.x; u.y = d.y; frame(u);
        settle(10);
        std::printf("  bar previous: %d -> %d\n", before, svc.audio.cur);
        CHECK(svc.audio.cur == before - 1 || before == 0);
    }
    // Prisma HOME 2.2: the next time the menu runs, songs.txt and covers/ have it all.
    settle(400);
    {
        cards::SongLibrary next; float n = 0.f; const std::string song = sd + "/Viaje/01 primera.mp3", none = sd + "/Sueltas/vieja.mp3";
        auto run = [&](int k) { for (int i = 0; i < k; ++i) { next.pump(ren, *reinterpret_cast<nxui::ThreadPool*>(&pool), n); n += 1 / 60.f; std::this_thread::sleep_for(std::chrono::milliseconds(4)); } };
        const auto e = next.get(song); run(6); CHECK(e->ready.load() && e->album == "Viaje al norte" && e->coverId > 1 && next.tagsGen() == 1);
        CHECK(!next.cover(none) && next.coverSettled(none)); // known to have none: not looked for
        next.cover(song, nullptr, true); int took = 0; while (!next.cover(song, nullptr, true) && took < 100) { run(1); ++took; } std::printf("  cover from the card: %d frames\n", took); CHECK(took <= 4);
        // Another file under the same name: read again, cover too.
        std::filesystem::copy_file(sd + "/Noche/a.mp3", song, std::filesystem::copy_options::overwrite_existing);
        cards::SongLibrary third; const auto f = third.get(song); float m = 0; auto run3 = [&](int k) { for (int i = 0; i < k; ++i) { third.cover(song); third.pump(ren, *reinterpret_cast<nxui::ThreadPool*>(&pool), m); m += 1 / 60.f; std::this_thread::sleep_for(std::chrono::milliseconds(4)); } };
        run3(60); CHECK(f->title == "Medianoche" && f->coverId != e->coverId && third.cover(song));
        // A cut file is not used.
        std::filesystem::resize_file(out + "/cache/songs.txt", 40); for (const auto& c : std::filesystem::directory_iterator(out + "/cache/covers")) std::filesystem::resize_file(c.path(), 100);
        cards::SongLibrary fourth; const auto g = fourth.get(song); m = 0; for (int i = 0; i < 100; ++i) { fourth.cover(song); fourth.pump(ren, *reinterpret_cast<nxui::ThreadPool*>(&pool), m); m += 1 / 60.f; std::this_thread::sleep_for(std::chrono::milliseconds(4)); } CHECK(g->title == "Medianoche" && fourth.cover(song));
    }
    cfg.cards.bgMotion = true;
    std::printf("textures alive: %d\n", nxui::g_textures.load());
    std::printf(fails ? "FAILED: %d\n" : "all good\n", fails);
    return fails ? 1 : 0;
}
