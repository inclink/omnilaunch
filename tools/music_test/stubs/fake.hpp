#pragma once
// PC stand-ins for the Music app (Ronda 78): the real CardsMusicSheet.cpp,
// SongLibrary.cpp and SongInfo.cpp with a Renderer that draws with cairo,
// an audio player that only pretends, and a worker that really runs apart.
#include <cairo.h>
#include <nxui/core/Types.hpp>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

enum class Sfx { Navigate, Activate, ModalShow, ModalHide, ToggleOff, ThemeToggle, PageChange, ConfirmPositive };

namespace nxui {
struct Theme {};
struct GpuDevice {};
struct I18n {
    nlohmann::json j = nlohmann::json::parse(std::ifstream("romfs/i18n/es-ES.json"));
    static I18n& instance() { static I18n i; return i; }
    std::string tr(std::string_view key, std::string_view fb = "") const {
        const nlohmann::json* n = &j; std::string k(key);
        for (std::size_t p = 0; p != std::string::npos;) { const auto d = k.find('.', p); const auto part = k.substr(p, d == std::string::npos ? d : d - p);
            if (!n->is_object() || !n->contains(part)) { std::printf("!! missing text %s\n", k.c_str()); return std::string(fb); }
            n = &(*n)[part]; p = d == std::string::npos ? d : d + 1; }
        return n->get<std::string>();
    }
};
enum class DecodeStatus { Ok, NonPressureFailure, OutOfMemory };
struct DecodedImage {
    std::vector<std::uint8_t> rgba; int width = 0, height = 0; DecodeStatus status = DecodeStatus::NonPressureFailure;
    bool valid() const { return width > 0 && height > 0 && rgba.size() >= static_cast<std::size_t>(width) * height * 4; }
};
struct Renderer;
inline std::atomic<int> g_textures{0};
struct Texture {
    cairo_surface_t* s = nullptr; int w = 0, h = 0;
    ~Texture() { if (s) { cairo_surface_destroy(s); --g_textures; } }
    bool valid() const { return s; }
    int width() const { return w; } int height() const { return h; }
    bool loadFromDecoded(GpuDevice&, Renderer&, const DecodedImage& d) {
        if (!d.valid()) return false;
        w = d.width; h = d.height; s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
        unsigned char* px = cairo_image_surface_get_data(s); const int st = cairo_image_surface_get_stride(s);
        for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
            const std::uint8_t* p = &d.rgba[(static_cast<std::size_t>(y) * w + x) * 4]; unsigned char* o = px + y * st + x * 4;
            const int a = p[3]; o[0] = p[2] * a / 255; o[1] = p[1] * a / 255; o[2] = p[0] * a / 255; o[3] = a; }
        cairo_surface_mark_dirty(s); ++g_textures; return true;
    }
    // PNG only (the test's covers are PNG), scaled to fit maxSide.
    static DecodedImage decodeMemory(const std::uint8_t* data, std::size_t size, int maxSide = 0) {
        struct R { const std::uint8_t* p; std::size_t n, at; } r{data, size, 0};
        cairo_surface_t* src = cairo_image_surface_create_from_png_stream([](void* c, unsigned char* out, unsigned len) {
            auto* q = static_cast<R*>(c); if (q->at + len > q->n) return CAIRO_STATUS_READ_ERROR;
            std::memcpy(out, q->p + q->at, len); q->at += len; return CAIRO_STATUS_SUCCESS; }, &r);
        DecodedImage d;
        if (cairo_surface_status(src)) { cairo_surface_destroy(src); return d; }
        int w = cairo_image_surface_get_width(src), h = cairo_image_surface_get_height(src);
        const double z = maxSide > 0 ? std::min(1.0, maxSide / static_cast<double>(std::max(w, h))) : 1.0;
        const int W = std::max(1, static_cast<int>(w * z)), H = std::max(1, static_cast<int>(h * z));
        cairo_surface_t* dst = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, W, H); cairo_t* c = cairo_create(dst);
        cairo_scale(c, z, z); cairo_set_source_surface(c, src, 0, 0); cairo_paint(c); cairo_destroy(c); cairo_surface_flush(dst);
        d.width = W; d.height = H; d.rgba.resize(static_cast<std::size_t>(W) * H * 4); d.status = DecodeStatus::Ok;
        const unsigned char* px = cairo_image_surface_get_data(dst); const int st = cairo_image_surface_get_stride(dst);
        for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) { const unsigned char* p = px + y * st + x * 4; std::uint8_t* o = &d.rgba[(static_cast<std::size_t>(y) * W + x) * 4];
            o[0] = p[2]; o[1] = p[1]; o[2] = p[0]; o[3] = p[3]; }
        cairo_surface_destroy(dst); cairo_surface_destroy(src); return d;
    }
};
struct Font { float size; Vec2 measure(const std::string& s) const; };
struct Renderer {
    cairo_t* c = nullptr; GpuDevice g;
    GpuDevice& gpu() { return g; }
    void rr(const Rect& r, float rad) { rad = std::max(0.f, std::min({rad, r.width / 2, r.height / 2})); cairo_new_sub_path(c);
        cairo_arc(c, r.right() - rad, r.y + rad, rad, -M_PI / 2, 0); cairo_arc(c, r.right() - rad, r.bottom() - rad, rad, 0, M_PI / 2);
        cairo_arc(c, r.x + rad, r.bottom() - rad, rad, M_PI / 2, M_PI); cairo_arc(c, r.x + rad, r.y + rad, rad, M_PI, 1.5 * M_PI); cairo_close_path(c); }
    // As the GPU: each pixel whose centre is inside, colours blended between the corners.
    void drawMesh(const Vec2* p, const Color* k, int n) {
        vertices += n;
        if (skipMesh) return; // a frame nobody looks at
        cairo_surface_t* t = cairo_get_target(c); cairo_surface_flush(t);
        unsigned char* px = cairo_image_surface_get_data(t); const int st = cairo_image_surface_get_stride(t), W = cairo_image_surface_get_width(t), H = cairo_image_surface_get_height(t);
        for (int i = 0; i + 2 < n; i += 3) {
            const Vec2 &a = p[i], &b = p[i + 1], &d = p[i + 2]; const float area = (b.x - a.x) * (d.y - a.y) - (b.y - a.y) * (d.x - a.x);
            if (std::fabs(area) < 1e-6f) continue;
            const int y0 = std::max(0, (int)std::floor(std::min({a.y, b.y, d.y}))), y1 = std::min(H - 1, (int)std::ceil(std::max({a.y, b.y, d.y})));
            const int x0 = std::max(0, (int)std::floor(std::min({a.x, b.x, d.x}))), x1 = std::min(W - 1, (int)std::ceil(std::max({a.x, b.x, d.x})));
            const float inv = 1.f / area, stepV = (d.y - a.y) * inv, stepW = -(b.y - a.y) * inv;
            for (int y = y0; y <= y1; ++y) {
                const float fy = y + 0.5f - a.y, fx = x0 + 0.5f - a.x;
                float v = (fx * (d.y - a.y) - fy * (d.x - a.x)) * inv, w = (fy * (b.x - a.x) - fx * (b.y - a.y)) * inv; bool in = false;
                for (int x = x0; x <= x1; ++x, v += stepV, w += stepW) {
                    const float u = 1.f - v - w;
                    if (u < 0 || v < 0 || w < 0) { if (in) break; continue; }
                    in = true;
                    const float al = k[i].a * u + k[i + 1].a * v + k[i + 2].a * w; unsigned char* o = px + y * st + x * 4;
                    const float ch[3] = {k[i].b * u + k[i + 1].b * v + k[i + 2].b * w, k[i].g * u + k[i + 1].g * v + k[i + 2].g * w, k[i].r * u + k[i + 1].r * v + k[i + 2].r * w};
                    for (int q = 0; q < 3; ++q) o[q] = (unsigned char)std::clamp(ch[q] * al * 255.f + o[q] * (1.f - al) + 0.5f, 0.f, 255.f);
                    o[3] = 255;
                }
            }
        }
        cairo_surface_mark_dirty(t); }
    int vertices = 0; bool skipMesh = false;
    void ink(const Color& k) { cairo_set_source_rgba(c, k.r, k.g, k.b, k.a); }
    void drawRect(const Rect& r, const Color& k) { cairo_rectangle(c, r.x, r.y, r.width, r.height); ink(k); cairo_fill(c); }
    void drawRoundedRect(const Rect& r, const Color& k, float rad) { rr(r, rad); ink(k); cairo_fill(c); }
    void drawRoundedRectOutline(const Rect& r, const Color& k, float rad, float t = 1.f) { rr(r, rad); ink(k); cairo_set_line_width(c, t); cairo_stroke(c); }
    void pushClipRect(const Rect& r) { cairo_save(c); cairo_rectangle(c, r.x, r.y, r.width, r.height); cairo_clip(c); } void popClipRect() { cairo_restore(c); }
    void drawCircle(const Vec2& p, float rad, const Color& k, int = 32) { cairo_new_path(c); cairo_arc(c, p.x, p.y, rad, 0, 2 * M_PI); ink(k); cairo_fill(c); }
    void drawTriangle(const Vec2& a, const Vec2& b, const Vec2& d, const Color& k) { cairo_move_to(c, a.x, a.y); cairo_line_to(c, b.x, b.y); cairo_line_to(c, d.x, d.y); cairo_close_path(c); ink(k); cairo_fill(c); }
    void drawGradientRect(const Rect& r, const Color& top, const Color& bottom) {
        cairo_pattern_t* p = cairo_pattern_create_linear(0, r.y, 0, r.bottom());
        cairo_pattern_add_color_stop_rgba(p, 0, top.r, top.g, top.b, top.a); cairo_pattern_add_color_stop_rgba(p, 1, bottom.r, bottom.g, bottom.b, bottom.a);
        cairo_rectangle(c, r.x, r.y, r.width, r.height); cairo_set_source(c, p); cairo_fill(c); cairo_pattern_destroy(p); }
    // Texels: as the GPU, bilinear, the src rect in pixels.
    void drawTextureSub(const Texture* t, const Rect& src, const Rect& dst, const Color& tint) {
        if (!t || !t->s) return; cairo_save(c); cairo_rectangle(c, dst.x, dst.y, dst.width, dst.height); cairo_clip(c);
        cairo_translate(c, dst.x, dst.y); cairo_scale(c, dst.width / src.width, dst.height / src.height); cairo_translate(c, -src.x, -src.y);
        cairo_set_source_surface(c, t->s, 0, 0); cairo_pattern_set_filter(cairo_get_source(c), CAIRO_FILTER_BILINEAR);
        cairo_pattern_set_extend(cairo_get_source(c), CAIRO_EXTEND_PAD); cairo_paint_with_alpha(c, tint.a); cairo_restore(c); }
    void drawText(const std::string& s, const Vec2& pos, Font* f, const Color& k, float = 1.f);
};
enum class Button : std::uint64_t { A = 1, B = 2, X = 4, Y = 8, L = 16, R = 32, ZL = 64, ZR = 128, Plus = 256, Minus = 512,
    DLeft = 1024, DRight = 2048, DUp = 4096, DDown = 8192, LStickL = 1 << 14, LStickR = 1 << 15, LStickU = 1 << 16, LStickD = 1 << 17 };
struct Input { std::uint64_t down = 0, held = 0; bool pressed = false, touching = false, up = false; float x = 0, y = 0;
    bool isDown(Button b) const { return down & static_cast<std::uint64_t>(b); }
    bool isHeld(Button b) const { return (held | down) & static_cast<std::uint64_t>(b); }
    bool isStep(Button b) const { return isDown(b); }
    bool touchDown() const { return pressed; } bool isTouching() const { return touching; } bool touchUp() const { return up; }
    float touchX() const { return x; } float touchY() const { return y; } };
struct ThreadPool {
    std::future<void> submit(std::function<void()> f) { return std::async(std::launch::async, std::move(f)); }
};
} // namespace nxui
namespace ui::glyph { inline std::string button(nxui::Button) { return "[b]"; } }

struct TrackInfo { std::string path, title; };
class AudioManager {
public:
    static constexpr int kBands = 48;
    std::vector<TrackInfo> list; int cur = -1; bool playing = false, paused = false, shuffle = false, rep = false, repAll = false;
    double pos = 0, len = 0; float vol = 0.8f;
    bool isPlaying() const { return playing; } bool isPaused() const { return paused; }
    bool isShuffle() const { return shuffle; } bool isRepeat() const { return rep; } bool isRepeatAll() const { return repAll; }
    void setShuffle(bool v) { shuffle = v; } void setRepeat(bool v) { rep = v; } void setRepeatAll(bool v) { repAll = v; }
    void previousTrack() { if (cur > 0) --cur; } void nextTrack() { if (cur + 1 < (int)list.size()) ++cur; }
    void resume() { paused = false; } void pause() { paused = true; }
    std::string currentTrackPath() const { return cur >= 0 ? list[cur].path : ""; }
    std::string currentTrackTitle() const { return cur >= 0 ? list[cur].title : ""; }
    int currentTrackIndex() const { return cur; } std::vector<TrackInfo> tracks() const { return list; }
    double trackPositionSeconds() const { return pos; } double trackDurationSeconds() const { return len; }
    bool seekTo(double s) { if (s <= 0 || s >= len - 1) return false; pos = s; return true; }
    float volume() const { return vol; } void setVolume(float v) { vol = v; }
    void spectrum(float* out) const { for (int i = 0; i < kBands; ++i) out[i] = playing && !paused ? 0.35f + 0.3f * std::sin(i * 0.7f) : 0.f; }
};
struct AppConfig {
    std::vector<std::string> musicFavorites, menuTracks; std::map<std::string, int> musicPlays;
    float playerVolume = 0.7f; bool customBgmShuffle = false, bgmRepeat = false, playerRepeatAll = false, musicEnabled = true;
    struct { bool bgMotion = true, unused = true; int musicScene = 1; } cards;
};
struct ThemePreset {};
namespace home {
class HomeAudio {
public:
    enum class Queue { Home, User, Themes };
    Queue queue = Queue::Home; AudioManager audio;
    std::vector<std::string> themeMusicTracks; std::vector<TrackInfo> homeTracks; unsigned libraryGen = 0;
    struct Song { bool any = false, paused = false; std::string path, title; double position = 0, duration = 0; };
    Song song() const { Song s; if (queue == Queue::Home || audio.cur < 0) return s; s.any = true; s.paused = audio.paused;
        s.path = audio.currentTrackPath(); s.title = audio.currentTrackTitle(); s.position = audio.pos; s.duration = audio.len; return s; }
    bool playHomeTrack(int i, const AppConfig&) { queue = Queue::User; audio.list = homeTracks; audio.cur = i; audio.playing = true; audio.paused = false; audio.pos = 0; audio.len = 200; return true; }
    void playHomeTrackSoon(int i) { playHomeTrack(i, {}); audio.setVolume(1.f); }
    void finishUserSession(const AppConfig&, const std::vector<ThemePreset>&) { queue = Queue::Home; audio.playing = false; }
    static bool isCustomTrack(const std::string&) { return true; }
    static bool deleteCustomTrack(const std::string&) { return false; }
};
} // namespace home

namespace cards {
struct CardsChrome { void setNewPerFrame(int) {} int newLeft() const { return 5; }
    static inline const nxui::Color kWhite{1, 1, 1, 1};
    nxui::Font p{20}, t{30}, l{22}, s{17};
    nxui::Font& pillFont() { return p; } nxui::Font& titleFont() { return t; } nxui::Font& labelFont() { return l; } nxui::Font& smallFont() { return s; }
    static nxui::Color accent(float a = 1) { return {0.35f, 0.62f, 1, a}; }
    static void drawCover(nxui::Renderer& r, const nxui::Texture* tex, const nxui::Rect& d, float radius, const nxui::Color& tint, float = 1.f, float = 0.f, float = 0.f);
    void textMid(nxui::Renderer&, nxui::Font&, const std::string&, float, float, const nxui::Color&);
    void textMarquee(nxui::Renderer& r, nxui::Font& f, const std::string& s2, float x, float y, float w, const nxui::Color& c, bool = false) {
        if (f.measure(s2).x > w) std::printf("   (scrolls) %s\n", s2.c_str()); textMid(r, f, fit(f, s2, w), x, y, c); }
    std::string fit(nxui::Font& f, const std::string& s2, float w);
    std::vector<std::string> wrap(nxui::Font& f, const std::string&, float, int);
    void icon(nxui::Renderer&, const char*, float, float, float, const nxui::Color&);
};
} // namespace cards
