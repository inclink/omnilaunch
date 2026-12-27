// The 3D drawing that is being prepared has to survive going back to where the
// game was left: each polygon with its own corners. Up to Prisma HOME 3.5.1 they
// came back as others, and the console's GPU stopped.
#define main other_main
#include "core.cpp"
#undef main
#include "GPU3D.h"
#include "Savestate.h"
namespace GPU3D { extern Vertex VertexRAM[6144 * 2]; extern Polygon PolygonRAM[2048 * 2]; extern Polygon* LastStripPolygon; extern u32 NumPolygons; }
int main()
{
    Config::Load(); Config::JIT_Enable = false;
    Frontend::Init_ROM(); NDS::Init(); GPU::InitRenderer(0); GPU::RenderSettings rs{false, 1, false}; GPU::SetRenderSettings(0, rs); GPU::Reset();
    auto corner = [](int p, int c) { return (p * 7 + c * 3) % (6144 * 2); };
    auto fill = [&]() {
        for (int i = 0; i < 6144 * 2; i++) { GPU3D::VertexRAM[i] = {}; GPU3D::VertexRAM[i].Position[3] = 0x1000; GPU3D::VertexRAM[i].FinalPosition[0] = i; }
        for (int p = 0; p < 2048 * 2; p++) { auto& poly = GPU3D::PolygonRAM[p]; poly = {}; poly.NumVertices = 4; for (int c = 0; c < 4; c++) poly.Vertices[c] = &GPU3D::VertexRAM[corner(p, c)]; }
        GPU3D::LastStripPolygon = &GPU3D::PolygonRAM[1234]; GPU3D::NumPolygons = 500;
    };
    auto trip = [&](int minor) {
        fill();
        { Savestate s("geometry.mla", true); GPU3D::DoSavestate(&s); }
        if (minor >= 0) { FILE* f = fopen("geometry.mla", "r+b"); fseek(f, 6, SEEK_SET); u16 v = minor; fwrite(&v, 2, 1, f); fclose(f); }
        memset((void*)GPU3D::PolygonRAM, 0, sizeof(GPU3D::PolygonRAM)); GPU3D::NumPolygons = 7;
        Savestate s("geometry.mla", false); if (s.Error) { puts("not read"); exit(1); }
        GPU3D::DoSavestate(&s);
    };
    trip(-1);
    int wrong = 0;
    for (int p = 0; p < 2048 * 2; p++) for (int c = 0; c < 10; c++) wrong += GPU3D::PolygonRAM[p].Vertices[c] != (c < 4 ? &GPU3D::VertexRAM[corner(p, c)] : nullptr);
    const bool strip = GPU3D::LastStripPolygon == &GPU3D::PolygonRAM[1234], kept = GPU3D::NumPolygons == 500;
    trip(0);
    const bool old = GPU3D::NumPolygons == 0 && !GPU3D::LastStripPolygon;
    printf("geometry: %d corners wrong, strip %d, kept %d, old states without it %d: %s\n", wrong, strip, kept, old, !wrong && strip && kept && old ? "OK" : "FAIL");
    return 0;
}
