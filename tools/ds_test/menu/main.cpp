// The menu of Prisma DS drawn on the PC, walked with its buttons and with a finger.
#include "PrismaMenu.h"
#include "Prisma.h"
#include "PrismaTv.h"
#include "Gfx.h"
#include "InputConfig.h"
#include "PlatformConfig.h"
#include "RetroAchievements.h"
#include "main.h"
#include "../FrontendUtil.h"
#include <cairo.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>
PadState Pad; static u64 g_down = 0; static int g_fx = -1, g_fy = -1; static bool g_continued = false, g_reset = false; static int g_bad = 0; static std::string g_loaded, g_saved;
#define EXPECT(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); g_bad++; } } while (0)
static cairo_t* cr; static cairo_surface_t* surface; static std::map<u32, cairo_surface_t*> g_tex; static u32 g_next = 1; static int W = 1280, H = 720;
size_t hidGetTouchScreenStates(HidTouchScreenState* s, size_t) { s->count = g_fx >= 0; s->touches[0] = {(u32)g_fx, (u32)g_fy}; return 1; }
namespace Gfx
{
u32 SystemFontStandard = 1, SystemFontNintendoExt = 2, WhiteTexture = 0; double AnimationTimestamp = 100, AnimationTimestep = 1 / 60.;
static void font(float size) { cairo_select_font_face(cr, getenv("DS_FONT") ? getenv("DS_FONT") : "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL); cairo_set_font_size(cr, size * 0.78); }
static std::string plain(u32 f, const char* t) { if (f != 2) return t; const std::string s = t; return s == "\uE0E0" ? "Ⓐ" : s == "\uE0E1" ? "Ⓑ" : s == "\uE0E2" ? "Ⓧ" : s == "\uE0E3" ? "Ⓨ" : s; }
Vector2f MeasureText(u32 f, float size, const char* text) { font(size); cairo_text_extents_t e; cairo_text_extents(cr, plain(f, text).c_str(), &e); return {(float)e.x_advance, size}; }
Vector2f DrawText(u32 f, Vector2f p, float size, Color c, int h, int v, const char* text)
{
    const Vector2f s = MeasureText(f, size, text); if (h == align_Center) p.X -= s.X / 2; else if (h == align_Right) p.X -= s.X; if (v == align_Center) p.Y -= size / 2;
    cairo_set_source_rgba(cr, c.R, c.G, c.B, c.A); cairo_move_to(cr, p.X, p.Y + size * 0.79); cairo_show_text(cr, plain(f, text).c_str()); return s;
}
void DrawRectangle(Vector2f p, Vector2f s, Color c, bool) { cairo_set_source_rgba(cr, c.R, c.G, c.B, c.A); cairo_rectangle(cr, p.X, p.Y, s.X, s.Y); cairo_fill(cr); }
void DrawRectangle(u32 t, Vector2f p, Vector2f s, Vector2f sp, Vector2f ss, Color c, bool)
{
    cairo_save(cr); cairo_rectangle(cr, p.X, p.Y, s.X, s.Y); cairo_clip(cr); cairo_translate(cr, p.X, p.Y); cairo_scale(cr, s.X / ss.X, s.Y / ss.Y); cairo_translate(cr, -sp.X, -sp.Y);
    if (c.R > .99 && c.G > .99 && c.B > .99 && cairo_image_surface_get_width(g_tex[t]) != 64) { cairo_set_source_surface(cr, g_tex[t], 0, 0); cairo_paint_with_alpha(cr, c.A); }
    else { cairo_set_source_rgba(cr, c.R, c.G, c.B, c.A); cairo_mask_surface(cr, g_tex[t], 0, 0); }
    cairo_restore(cr);
}
u32 TextureCreate(u32 w, u32 h, DkImageFormat) { g_tex[g_next] = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h); return g_next++; }
void TextureUpload(u32 t, u32, u32, u32 w, u32 h, void* d, u32)
{
    auto* s = g_tex[t]; cairo_surface_flush(s); u8* o = cairo_image_surface_get_data(s); const int st = cairo_image_surface_get_stride(s);
    for (u32 y = 0; y < h; y++) for (u32 x = 0; x < w; x++) { const u32 p = ((u32*)d)[y * w + x], a = p >> 24; auto m = [&](u32 v) { return v * a / 255; }; ((u32*)(o + y * st))[x] = a << 24 | m(p & 255) << 16 | m(p >> 8 & 255) << 8 | m(p >> 16 & 255); } cairo_surface_mark_dirty(s);
}
static int g_wait = -1; static std::vector<u32> g_pixels(256 * 192 * 2);
const u32* ReadPixels() { return g_wait == 0 ? g_pixels.data() : nullptr; }
void SetSampler(u32) {} void PushScissor(u32 x, u32 y, u32 w, u32 h) { cairo_save(cr); cairo_rectangle(cr, x, y, w, h); cairo_clip(cr); } void PopScissor() { cairo_restore(cr); }
void Rotate90Deg(u32& x, u32& y, u32 a, u32 b, int) { x = a; y = b; }
}
namespace BoxGui { Frame::Frame(Gfx::Vector2f s) { Area.Size = s; Parent = nullptr; } bool Pressed(u64 k) { return g_down & k; } bool CancelPressed() { return g_down & HidNpadButton_B; } }
namespace Config { int GlobalRotation, AutoRotate = 1, StartMode, TvScreen = 1, TvQuality, TvShows, PhoneShows, TouchscreenMode, TouchscreenClickMode, LeftHandedMode, FastForward = 1, ScreenRotation, ScreenGap, ScreenLayout = 2, ScreenSwap, ScreenSizing, Filtering = 1, Resolution3D, StickViews = 0x3D, IntegerScaling, ScreenAspectTop, ScreenAspectBot, SwitchOverclock = 3, ConsoleType, LimitFramerate = 1, ShowPerformanceMetrics, hardcoreMode, notification; char RetroAchievementsUsername[64] = "martin"; }
namespace InputConfig { void saveMappingToFile(const char*) {} }
namespace Emulation { int State = emuState_Paused; bool LidClosed; void SetPause(bool p) { State = p ? emuState_Paused : emuState_Running; if (!p) g_continued = true; } void Stop() { State = emuState_Nothing; } void Reset() { g_reset = true; } void UpdateScreenLayout() {} int Resolution() { return Config::Resolution3D ? Config::Resolution3D : 2; }
void ReadScreens() { Gfx::g_wait = 3; for (int k = 0; k < 2; k++) for (int y = 0; y < 192; y++) for (int x = 0; x < 256; x++) Gfx::g_pixels[k * 49152 + y * 256 + x] = 0xFF000000 | (k ? 0x309060 : 0xA05020) + (x / 32 + y / 32) % 2 * 0x202020; } }
bool Done; bool g_loadAchievements; std::vector<Achievement> g_achievements; bool isConnected() { return true; } void InitRetroAchievements(const char*, const char*, bool) {}
std::vector<Achievement> achievements_list() { return {{"Primeros pasos", "Terminar el primer nivel", "Listo"}, {"Coleccionista de estrellas", "Juntar 100 estrellas en una sola partida sin perder ninguna vida en el camino", "37 / 100"}}; }
namespace Frontend { bool SavestateLoaded = true; void GetSavestateName(int s, char* o, int n) { snprintf(o, n, "/tmp/ds_menu/Juego.ml%d", s); }
bool SaveState(const char* f) { g_saved = f; FILE* o = fopen(f, "w"); fputs("x", o); fclose(o); return true; } bool LoadState(const char* f) { g_loaded = f; return true; } void UndoStateLoad() {} }
namespace Prisma { bool FromHome = true, Attached; int Leaves, PhoneInDock = 1; Settings Next{0, 1, 1, 32, 1, 1, 1, 0}; void TakeNext(bool) {} bool InSpanish() { return !getenv("DS_ENGLISH"); } bool CanContinue() { return true; } void Continue() {} std::string GameTitle() { return "Mario & Luigi - Viaje al centro de Bowser"; } u64 TurnKeys(u64 k) { return k; }
namespace Tv { std::string Address() { return "192.168.1.45:8080"; } } }
static void frame() {
    // What is behind: the two screens of a game.
    cairo_set_source_rgb(cr, 0, 0, 0); cairo_paint(cr); for (int k = 0; k < 2; k++) for (int y = 0; y < 8; y++) for (int x = 0; x < 10; x++) { cairo_set_source_rgb(cr, k ? .2 : .7, .4 + (x + y) % 2 * .15, k ? .6 : .2); cairo_rectangle(cr, k * W / 2 + x * W / 20., H / 2 - W * .1875 + y * W * .0469, W / 20., W * .0469); cairo_fill(cr); }
    BoxGui::Frame root{{(float)W, (float)H}}; Prisma::Menu::DoGui(root); Prisma::Menu::DrawSaid(W, H); if (Gfx::g_wait > 0) Gfx::g_wait--; Gfx::AnimationTimestamp += 1 / 60.; g_down = 0; }
static void key(u64 k) { g_down = k; Pad.held = k; frame(); Pad.held = 0; frame(); }
static void rest(int n = 30) { for (int i = 0; i < n; i++) frame(); }
static void tap(int x, int y) { g_fx = x; g_fy = y; frame(); frame(); g_fx = -1; frame(); frame(); }
static void picture(const char* n) { frame(); const std::string p = std::string("/tmp/ds_menu/") + n + ".png"; cairo_surface_write_to_png(surface, p.c_str()); }
static void paper(int w, int h) { W = w; H = h; surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h); cr = cairo_create(surface); }
int main() {
    if (system("rm -f /tmp/ds_menu/*.ml* /config/OmniLaunch/ds/states/Juego*; mkdir -p /tmp/ds_menu /config/OmniLaunch/ds")) return 1;
    paper(1280, 720); Prisma::Menu::Init(); Prisma::Menu::Paused(); rest(); picture("1-continue");
    key(HidNpadButton_Down); key(HidNpadButton_Down); rest(); picture("2-saves-seen");
    key(HidNpadButton_A); key(HidNpadButton_A); EXPECT(g_saved == "/tmp/ds_menu/Juego.ml1"); key(HidNpadButton_Right); key(HidNpadButton_Right); key(HidNpadButton_A); EXPECT(g_saved == "/tmp/ds_menu/Juego.ml3"); rest(); picture("3-saves");
    key(HidNpadButton_X); g_saved = ""; key(HidNpadButton_X); EXPECT(g_saved == "/tmp/ds_menu/Juego.ml3"); key(HidNpadButton_Y); key(HidNpadButton_Y); EXPECT(!fopen("/tmp/ds_menu/Juego.ml3", "r"));
    key(HidNpadButton_Left); key(HidNpadButton_Left); key(HidNpadButton_A); EXPECT(g_loaded == "/tmp/ds_menu/Juego.ml1" && g_continued);
    Emulation::State = Emulation::emuState_Paused; g_continued = false; Prisma::Menu::Paused(); rest();
    for (int i = 0; i < 3; i++) key(HidNpadButton_Down); key(HidNpadButton_A); EXPECT(Prisma::Menu::CurrentView() == 0); key(HidNpadButton_Down); rest(); picture("4-screens"); key(HidNpadButton_A); EXPECT(Prisma::Menu::CurrentView() == 4); key(HidNpadButton_X); EXPECT(Config::StickViews == 0x2D); key(HidNpadButton_X); rest(); picture("4-screens-only-top");
    Prisma::Menu::NextView(); EXPECT(Prisma::Menu::CurrentView() == 5); Prisma::Menu::NextView(); EXPECT(Prisma::Menu::CurrentView() == 0); Prisma::Menu::NextView(); EXPECT(Prisma::Menu::CurrentView() == 2); for (int v = 0; v < 8; v++) {}
    key(HidNpadButton_Down); key(HidNpadButton_Right); EXPECT(Config::ScreenGap == 1); key(HidNpadButton_B); key(HidNpadButton_Down); rest(); key(HidNpadButton_A); rest(); picture("5-picture"); key(HidNpadButton_Right); key(HidNpadButton_Right); EXPECT(Config::Resolution3D == 2);
    key(HidNpadButton_B); key(HidNpadButton_Down); key(HidNpadButton_A); rest(); picture("6-controls"); for (int i = 0; i < 4; i++) key(HidNpadButton_Down); key(HidNpadButton_A); rest(); picture("7-buttons");
    key(HidNpadButton_Down); key(HidNpadButton_A); rest(3); Pad.held = HidNpadButton_StickL | HidNpadButton_R; rest(5); picture("8-press"); Pad.held = 0; rest(2); EXPECT(InputConfig::changeScreen == (HidNpadButton_StickL | HidNpadButton_R)); InputConfig::ResetToDefault();
    key(HidNpadButton_B); key(HidNpadButton_B); key(HidNpadButton_Down); key(HidNpadButton_A); rest(); picture("9-second"); key(HidNpadButton_B); key(HidNpadButton_Down); key(HidNpadButton_A); rest(); picture("10-achievements");
    key(HidNpadButton_B); key(HidNpadButton_Down); key(HidNpadButton_A); rest(); for (int i = 0; i < 4; i++) key(HidNpadButton_Down); rest(); picture("11-emulator"); key(HidNpadButton_B); key(HidNpadButton_Down); rest(); key(HidNpadButton_A); EXPECT(!g_reset); picture("12-reset"); key(HidNpadButton_A); EXPECT(g_reset);
    key(HidNpadButton_Down); key(HidNpadButton_A); EXPECT(Done); Done = false; key(HidNpadButton_B); EXPECT(g_continued);
    // With a finger.
    Emulation::State = Emulation::emuState_Paused; g_continued = false; Config::ScreenLayout = 2; Config::ScreenSizing = 0; Prisma::Menu::Paused(); rest(); tap(150, 128 + 46 * 3 + 20); rest(); tap(560, 330); rest(); EXPECT(Prisma::Menu::CurrentView() == 4); tap(150, 145); EXPECT(g_continued);
    // Upright.
    Emulation::State = Emulation::emuState_Paused; paper(720, 1280); Prisma::Menu::Paused(); rest(); picture("20-upright"); for (int i = 0; i < 3; i++) key(HidNpadButton_Down); key(HidNpadButton_A); rest(); picture("21-upright-screens"); key(HidNpadButton_B); for (int i = 0; i < 3; i++) key(HidNpadButton_Down); key(HidNpadButton_A); rest(); picture("22-upright-second");
    puts(g_bad ? "FAILED" : "menu of Prisma DS: all well"); return g_bad != 0;
}
namespace Prisma { int FinestThatWorks() { return 3; } }
