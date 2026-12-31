// A scene of the DS made by hand (3D with textures, a transparent sheet, borders,
// smooth edges and fog; text over it, a sprite, and a picture on the other screen),
// drawn by the two real renderers of Prisma DS at 1, 2 and 3 times. At 1 it has to
// be what the plain renderer of melonDS draws; at 2 and 3, the same picture finer.
namespace Config { inline bool JIT_Enable = false; }
#define main other_main
#include "../core.cpp"
#undef main
#include "ARM.h"
#include "GPU2D_Deko.h"
#include "GPU3D_Deko.h"
#include "GPU3D_Soft.h"
#include <cmath>
#include <vector>
namespace NDS { extern bool Running; extern ARMv5* ARM9; extern ARMv4* ARM7; }
void openGpu(const char* shaders);
std::vector<u32> readImage(const dk::Image& i);
namespace Prisma::Tv { int Begin(int&) { return -1; } void Submitted(int, const void*, std::function<bool()>) {} }
static int g_bad = 0;
#define EXPECT(x, ...) do { const bool good = (x); printf("%s  ", good ? "ok  " : "FAIL"); printf(__VA_ARGS__); puts(""); g_bad += !good; } while (0)
static void w32(u32 a, u32 v)
{
    NDS::ARM9Write32(a, v);
    if (a >= 0x04000400 && a < 0x04000600) { NDS::ARM9Timestamp += 100 << NDS::ARM9ClockShift; GPU3D::Run(); } // the 3D takes its time
}
static void w16(u32 a, u16 v) { NDS::ARM9Write16(a, v); }
static void w8(u32 a, u8 v) { NDS::ARM9Write8(a, v); }
static s32 f12(double x) { return (s32)lrint(x * 4096); }
static void matrix(const double m[16]) { for (int i = 0; i < 16; i++) w32(0x04000458, f12(m[i])); }
static u16 rgb(int r, int g, int b) { return r | g << 5 | b << 10; }
struct Look { bool fog, edge, aa, toon, wbuffer; int xscroll; bool capture; int swap; };
static void vertex(double x, double y, double z) { w32(0x0400048C, (u16)f12(x) | (u32)(u16)f12(y) << 16); w32(0x0400048C, (u16)f12(z)); }
static void uv(int u, int v) { w32(0x04000488, (u16)(u * 16) | (u32)(u16)(v * 16) << 16); }
static void cube(double angle, double tx, double ty, double tz, double size, u32 attr, bool texture)
{
    const double c = cos(angle), s = sin(angle), a = cos(angle * 0.6 + 0.5), b = sin(angle * 0.6 + 0.5);
    const double m[16] = {c * size, s * b * size, s * a * size, 0, 0, a * size, -b * size, 0, -s * size, c * b * size, c * a * size, 0, tx, ty, tz, 1};
    w32(0x04000440, 1); matrix(m);
    w32(0x040004A8, texture ? (7u << 26 | 3 << 20 | 3 << 23 | 3 << 16) : 0); // 64 x 64, direct colours, repeated
    static const int face[6][4][3] = {{{-1,-1,1},{1,-1,1},{1,1,1},{-1,1,1}}, {{1,-1,-1},{-1,-1,-1},{-1,1,-1},{1,1,-1}}, {{1,-1,1},{1,-1,-1},{1,1,-1},{1,1,1}},
                                      {{-1,-1,-1},{-1,-1,1},{-1,1,1},{-1,1,-1}}, {{-1,1,1},{1,1,1},{1,1,-1},{-1,1,-1}}, {{-1,-1,-1},{1,-1,-1},{1,-1,1},{-1,-1,1}}};
    for (int f = 0; f < 6; f++)
    {
        w32(0x040004A4, attr | (8 + f * 3) << 24); w32(0x04000500, 1);
        for (int k = 0; k < 4; k++) { w32(0x04000480, texture ? 0x7FFF : rgb(31 - f * 4, 8 + k * 6, f * 5)); uv(k == 1 || k == 2 ? 64 : 0, k >= 2 ? 64 : 0); vertex(face[f][k][0], face[f][k][1], face[f][k][2]); }
        w32(0x04000504, 0);
    }
}
static void draw3D(double t, const Look& k)
{
    w32(0x04000440, 0); const double n = 0.5, far = 20, h = 0.27, w = 0.36;
    const double p[16] = {n / w, 0, 0, 0, 0, n / h, 0, 0, 0, 0, -(far + n) / (far - n), -1, 0, 0, -2 * far * n / (far - n), 0}; matrix(p);
    w32(0x04000580, 0 | 0 << 8 | 255 << 16 | 191u << 24);
    const u32 solid = 31 << 16 | 0xC0 | (k.fog ? 1 << 15 : 0);
    cube(t, -1.2, 0.2, -5, 1, solid, true);
    cube(t * 1.3 + 1, 1.6, -0.3, -6, 1.1, solid | (k.toon ? 2 << 4 : 0), false);
    cube(t * 0.4, 0, 1.4, -14, 1.4, solid, false);
    const double one[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}; w32(0x04000440, 1); matrix(one);
    w32(0x040004A8, 0); // the floor, long: where the interpolation is hardest
    w32(0x040004A8, 7u << 26 | 3 << 20 | 3 << 23 | 3 << 16); w32(0x040004A4, solid | 1 << 24); w32(0x04000500, 1);
    const double fl[4][3] = {{-7, -1.6, -2}, {7, -1.6, -2}, {7, -1.6, -7.9}, {-7, -1.6, -7.9}}; const int fu[4][2] = {{0, 0}, {150, 0}, {150, 90}, {0, 90}};
    for (int i = 0; i < 4; i++) { w32(0x04000480, 0x56B5); uv(fu[i][0], fu[i][1]); vertex(fl[i][0], fl[i][1], fl[i][2]); } w32(0x04000504, 0);
    w32(0x040004A8, 0); w32(0x040004A4, 14 << 16 | 0xC0 | 40 << 24); w32(0x04000500, 0); // a transparent sheet
    w32(0x04000480, rgb(0, 20, 31)); vertex(-2, -1, -3.5); w32(0x04000480, rgb(31, 31, 0)); vertex(1.4, -0.4, -3.5); vertex(0.2, 1.3, -3.5); w32(0x04000504, 0);
    w32(0x04000540, k.wbuffer ? 2 : 0);
}
static void setUp(const Look& k)
{
    NDS::Reset(); NDS::Running = true;
    // both processors wait for ever
    w32(0x02000000, 0xEAFFFFFE); NDS::ARM7Write32(0x0380F000, 0xEAFFFFFE); NDS::ARM9->JumpTo(0x02000000); NDS::ARM7->JumpTo(0x0380F000);
    w16(0x04000304, 0x820F); // both screens, 2D and 3D, A on top
    w8(0x04000240, 0x83); w8(0x04000244, 0x81); w8(0x04000242, 0x84); // A: textures, E: A's backgrounds, C: B's
    w8(0x04000240, 0x80); for (int y = 0; y < 64; y++) for (int x = 0; x < 64; x++) { const bool b = (x >> 3 ^ y >> 3) & 1, e = x < 2 || y < 2; w16(0x06800000 + (x + y * 64) * 2, 0x8000 | (e ? rgb(31, 4, 4) : b ? rgb(28, 28, 24) : rgb(6, 10 + x / 4, 26 - y / 4))); }
    w8(0x04000240, 0x83);
    w32(0x04000000, 0x10000 | 1 << 3 | 1 << 8 | 1 << 9 | 1 << 12 | 1 << 4); w16(0x04000008, 1); w16(0x0400000A, 0 | 1 << 2 | 0 << 8); // 3D under text and a sprite
    for (int i = 0; i < 8; i++) w32(0x06004020 + i * 4, i == 0 || i == 7 ? 0x11111111 : 0x10000001); // a tile: a frame
    for (int i = 0; i < 1024; i++) w16(0x06000000 + i * 2, i / 32 >= 21 || (i % 32 < 6 && i / 32 < 3) ? 1 : 0);
    w16(0x05000000, rgb(0, 0, 0)); w16(0x05000002, rgb(31, 31, 31));
    w32(0x04001000, 0x10000 | 5 | 1 << 11); w16(0x0400100E, 1 << 14 | 1 << 7 | 1 << 2); // B: a bitmap
    w16(0x04001030, 256); w16(0x04001036, 256);
    for (int y = 0; y < 192; y++) for (int x = 0; x < 256; x++) w16(0x06200000 + (x + y * 256) * 2, 0x8000 | rgb(x / 8, y / 6, (x ^ y) & 31));
    w16(0x04000060, 1 | (k.toon ? 0 : 2) | 1 << 3 | (k.aa ? 1 << 4 : 0) | (k.edge ? 1 << 5 : 0) | (k.fog ? 1 << 7 | 5 << 8 : 0));
    w32(0x04000350, rgb(4, 6, 14) | 31 << 16 | 63 << 24); w16(0x04000354, 0x7FFF); w32(0x04000358, rgb(20, 20, 26) | 31 << 16); w16(0x0400035C, 0x6000);
    for (int i = 0; i < 32; i++) { w8(0x04000360 + i, i * 4); w16(0x04000380 + i * 2, rgb(i & 24, i & 24, 31)); } for (int i = 0; i < 8; i++) w16(0x04000330 + i * 2, rgb(0, 31 - i, 0));
    w16(0x04000010, k.xscroll);
}
static void toFile(const std::string& name, const std::vector<u32>& a, const std::vector<u32>& b, int s)
{
    FILE* f = fopen(name.c_str(), "wb"); fprintf(f, "P6 %d %d 255\n", 256 * s, 384 * s);
    for (auto* v : {&a, &b}) for (u32 p : *v) { const u8 c[3] = {u8(p), u8(p >> 8), u8(p >> 16)}; fwrite(c, 1, 3, f); } fclose(f);
}
static double apart(const std::vector<u32>& a, const std::vector<u32>& b) { double d = 0; for (size_t i = 0; i < a.size(); i++) for (int c = 0; c < 24; c += 8) d += std::abs(int(a[i] >> c & 255) - int(b[i] >> c & 255)); return d / a.size() / 3; }
static std::vector<u32> small(const std::vector<u32>& a, int s)
{
    std::vector<u32> o(256 * 192); for (int y = 0; y < 192; y++) for (int x = 0; x < 256; x++) { int c[3] = {}; for (int j = 0; j < s; j++) for (int i = 0; i < s; i++) { const u32 p = a[(y * s + j) * 256 * s + x * s + i]; for (int k = 0; k < 3; k++) c[k] += p >> k * 8 & 255; } o[y * 256 + x] = c[0] / s / s | c[1] / s / s << 8 | c[2] / s / s << 16; } return o;
}
int main(int argc, char** argv)
{
    setvbuf(stdout, nullptr, _IONBF, 0);
    const std::string out = argv[2]; openGpu(argv[1]);
    Config::Load(); strcpy(Config::BIOS9Path, "no9"); strcpy(Config::BIOS7Path, "no7"); strcpy(Config::FirmwarePath, "nofw"); strcpy(Config::DLDISDPath, "");
    Frontend::Init_ROM(); NDS::Init(); GPU::InitRenderer(0); GPU::RenderSettings rs{false, 1, false}; GPU::SetRenderSettings(0, rs);
    auto& two = *(GPU2D::DekoRenderer*)GPU::GPU2D_Renderer.get(); auto& three = *(GPU3D::DekoRenderer*)GPU3D::CurrentRenderer.get();
    GPU3D::SoftRenderer plain; plain.Init();
    const std::pair<const char*, Look> looks[] = {{"plain", {}}, {"all", {true, true, true, true, false, 0, false, 0}}, {"wbuffer", {true, false, true, false, true, 0, false, 0}}, {"moved", {false, true, false, false, false, 37, false, 0}}};
    for (auto& [name, k] : looks)
    {
        std::vector<u32> one[2];
        for (int s = 1; s <= 3; s++)
        {
            setUp(k); two.SetScale(s); three.SetScale(s);
            for (int f = 0; f < 5; f++) { draw3D(0.7, k); NDS::RunFrame(); }
            EXPECT(three.GetScale() == s && two.FramebufferScale[GPU::FrontBuffer] == s, "%s x%d taken", name, s);
            std::vector<u32> low[2], high[2];
            for (int i = 0; i < 2; i++) { low[i] = readImage(two.GetFramebuffer(GPU::FrontBuffer, i)); if (s > 1) high[i] = readImage(two.GetHiresFramebuffer(s, GPU::FrontBuffer, i)); }
            if (s == 1)
            {
                one[0] = low[0]; one[1] = low[1]; toFile(out + "/" + name + "-x1.ppm", low[0], low[1], 1);
                plain.RenderFrame(); const auto g = readImage(two.Get3DFramebuffer()); int wrong = 0, seen = 0;
                for (int y = 0; y < 192; y++) { u32* l = plain.GetLine(y); for (int x = 0; x < 256; x++) { const int sx = x + k.xscroll; if (sx > 255) continue; u32 a = g[y * 256 + x] & 0x1F3F3F3F, b = l[sx] & 0x1F3F3F3F; if (!(b >> 24)) b = 0; seen += b != 0; int d = 0; for (int c = 0; c < 24; c += 8) d = std::max(d, std::abs(int(a >> c & 63) - int(b >> c & 63))); wrong += d > 2; } }
                EXPECT(seen > 20000 && wrong < 600, "%s x1: %d of 49152 differ from the plain renderer", name, wrong);
            }
            else
            {
                toFile(out + "/" + name + "-x" + char('0' + s) + ".ppm", high[0], high[1], s);
                const double t = apart(small(high[0], s), one[0]), b = apart(small(high[1], s), one[1]), l = apart(low[0], one[0]);
                EXPECT(t < 6 && b == 0 && l < 8, "%s x%d: made small it is %.2f of 255 from x1 (the other screen %.2f); the small one it also makes, %.2f", name, s, t, b, l);
            }
        }
    }
    { // many polygons, one over the other, on the whole screen: more than there is room for
        Look k{}; setUp(k); two.SetScale(3); three.SetScale(3); const double one[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        for (int f = 0; f < 4; f++) { w32(0x04000440, 0); matrix(one); w32(0x04000440, 1); matrix(one); w32(0x04000580, 255 << 16 | 191u << 24); w32(0x040004A8, 0);
            for (int i = 0; i < 300; i++) { w32(0x040004A4, 31 << 16 | 0xC0); w32(0x04000500, 1); w32(0x04000480, rgb(i & 31, i >> 4 & 31, 9)); const double z = 0.9 - i * 0.005; vertex(-1, -1, z); vertex(1, -1, z); vertex(1, 1, z); vertex(-1, 1, z); w32(0x04000504, 0); if (i % 40 == 0) NDS::ARM9Read32(0x04000600); }
            w32(0x04000540, 0); NDS::RunFrame(); }
        puts("ok    300 whole screens one over the other did not stop it");
        setUp(k); for (int f = 0; f < 4; f++) { draw3D(0.7, k); NDS::RunFrame(); } const auto h = readImage(two.GetHiresFramebuffer(3, GPU::FrontBuffer, 0)); toFile(out + "/after.ppm", h, h, 3);
    }
    { // 3D on both screens: one each frame, the other as it was kept
        Look k{}; setUp(k); two.SetScale(2); three.SetScale(2); w8(0x04000243, 0x80);
        double worst = 0; std::vector<u32> before;
        for (int f = 0; f < 12; f++) {
            w16(0x04000304, 0x020F | (f & 1) << 15); w32(0x04000064, 1u << 31 | 3 << 20 | 3 << 16 | 16); w32(0x04000000, 0x10000 | 1 << 3 | 1 << 8);
            draw3D(0.7, k); NDS::RunFrame(); const auto h = readImage(two.GetHiresFramebuffer(2, GPU::FrontBuffer, f & 1 ? 1 : 1)); (void)h; before = h; }
        const auto h = readImage(two.GetHiresFramebuffer(2, GPU::FrontBuffer, 0)), g = readImage(two.GetHiresFramebuffer(2, GPU::FrontBuffer, 1)); int fine[2] = {}; int n = 0;
        for (auto* v : {&h, &g}) { for (int y = 0; y < 384; y += 2) for (int x = 0; x < 512; x += 2) fine[n] += (*v)[y * 512 + x] != (*v)[y * 512 + x + 1]; n++; }
        EXPECT(!fine[0] && !fine[1] && worst == 0, "3D on both screens: both with the same detail (%d %d)", fine[0], fine[1]);
    }
    puts(g_bad ? "FAILED" : "resolution: all well"); _exit(g_bad != 0);
}
