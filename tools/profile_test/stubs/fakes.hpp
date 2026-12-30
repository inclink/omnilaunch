#pragma once
// PC stand-ins for CardsProfile.cpp: the cairo renderer of tools/pads_test, textures
// made from pixels, a pool that really works apart, and a console with 40 pictures.
#include <cairo.h>
#include <cstdint>
#include <string>
#include "core/FacePicture.hpp"
#include <nxui/core/DecodedImage.hpp>
#include <chrono>
#include <thread>
namespace nxui { struct GpuDevice {}; }
#define FAKE_TEXTURE { cairo_surface_t* s = nullptr; ~Texture() { if (s) cairo_surface_destroy(s); } int width() const { return cairo_image_surface_get_width(s); } int height() const { return cairo_image_surface_get_height(s); } bool valid() const { return s; } \
    template <class R> bool loadFromPixels(GpuDevice&, R&, const std::uint8_t* p, int w, int h) { s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h); auto* d = cairo_image_surface_get_data(s); const int pitch = cairo_image_surface_get_stride(s); \
        for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) { const auto* q = p + (y * w + x) * 4; auto* o = d + y * pitch + x * 4; for (int c = 0; c < 3; ++c) o[2 - c] = std::uint8_t(q[c] * q[3] / 255); o[3] = q[3]; } cairo_surface_mark_dirty(s); return true; } \
    static DecodedImage decodeFile(const std::string&, int) { return {}; } static DecodedImage decodeMemory(const std::uint8_t*, std::size_t, int) { DecodedImage i; i.width = 320; i.height = 180; i.rgba.assign(320 * 180 * 4, 255); for (int y = 0; y < 180; ++y) for (int x = 0; x < 320; ++x) { auto* p = &i.rgba[(y * 320 + x) * 4]; p[0] = x * 255 / 320; p[1] = 120; p[2] = 255 - y; } return i; } }
#define CardsHomeActivity PadsHomeActivity
#define CardsSheet PadsSheet
#define CardsChrome PadsChrome
#define ThreadPool PadsPool
#include "../../pads_test/stubs/fake.hpp"
#undef ThreadPool
#undef CardsChrome
#undef CardsSheet
#undef CardsHomeActivity
namespace nxui { struct ThreadPool { bool acceptingTasks() const { return true; } std::future<void> submit(std::function<void()> f) { std::thread(std::move(f)).detach(); return {}; } }; }
namespace cards { struct CardsChrome : PadsChrome { static inline const nxui::Color kGreen{.3f, .85f, .4f, 1}; nxui::Font i{20}; nxui::Font& iconFont() { return i; } static void drawCover(nxui::Renderer& r, const nxui::Texture* t, const nxui::Rect& d, float rad, const nxui::Color& k) { r.drawTextureRounded(t, d, rad, k); } }; }
