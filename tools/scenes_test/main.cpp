// The backgrounds of the music player, on the PC: pictures and how many corners each frame takes.
#include "cards/CardsScenes.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
static std::vector<float> g_px(1280 * 720 * 3); static int g_corners = 0; static bool g_draw = true;
void nxui::Renderer::drawMesh(const Vec2* p, const Color* k, int n) {
    g_corners += n; if (!g_draw) return;
    for (int i = 0; i + 2 < n; i += 3) { const Vec2 &a = p[i], &b = p[i + 1], &c = p[i + 2]; const float area = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x); if (std::abs(area) < 1e-6f) continue;
        const int x0 = std::max(0, int(std::floor(std::min({a.x, b.x, c.x}))) ), x1 = std::min(1279, int(std::ceil(std::max({a.x, b.x, c.x})))), y0 = std::max(0, int(std::floor(std::min({a.y, b.y, c.y})))), y1 = std::min(719, int(std::ceil(std::max({a.y, b.y, c.y}))));
        for (int y = y0; y <= y1; ++y) for (int x = x0; x <= x1; ++x) { const float px = x + .5f, py = y + .5f; float u = ((b.x - px) * (c.y - py) - (b.y - py) * (c.x - px)) / area, v = ((c.x - px) * (a.y - py) - (c.y - py) * (a.x - px)) / area, w = 1 - u - v; if (u < 0 || v < 0 || w < 0) continue;
            const float al = std::clamp(u * k[i].a + v * k[i + 1].a + w * k[i + 2].a, 0.f, 1.f); float* o = &g_px[(y * 1280 + x) * 3]; const float q[3] = {u * k[i].r + v * k[i + 1].r + w * k[i + 2].r, u * k[i].g + v * k[i + 1].g + w * k[i + 2].g, u * k[i].b + v * k[i + 1].b + w * k[i + 2].b}; for (int j = 0; j < 3; ++j) o[j] += (std::clamp(q[j], 0.f, 1.f) - o[j]) * al; } } }
int main(int, char** v) { nxui::Renderer r; int bad = 0; static const char* names[] = {"", "atardecer", "ondas", "ciudad"};
    for (int s = 1; s <= 3; ++s) { int most = 0; g_draw = false; const auto t0 = std::chrono::steady_clock::now(); for (int f = 0; f < 3000; ++f) { g_corners = 0; const float t = f * .11f; cards::scene::draw(r, s, {t * .9f, t, .5f + .5f * std::sin(t * 9)}, 1); most = std::max(most, g_corners); }
        std::printf("%s: %d corners at most, %.2f ms here\n", names[s], most, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / 3000); if (most > 21000) ++bad; g_draw = true;
        for (int f = 0; f < 3; ++f) { std::fill(g_px.begin(), g_px.end(), 0.f); const float t = f * 2.47f + 21.3f; cards::scene::draw(r, s, {t * .9f, t, f == 1 ? .9f : .15f}, 1); const std::string n = std::string(v[1]) + "/" + names[s] + std::to_string(f) + ".ppm"; std::FILE* o = std::fopen(n.c_str(), "wb"); std::fprintf(o, "P6 1280 720 255\n"); std::vector<unsigned char> b(g_px.size()); for (std::size_t i = 0; i < b.size(); ++i) b[i] = (unsigned char)(std::clamp(g_px[i], 0.f, 1.f) * 255 + .5f); std::fwrite(b.data(), 1, b.size(), o); std::fclose(o); } }
    std::printf(bad ? "too many corners\n" : "all good\n"); return bad; }
