#pragma once
#include "GpuDevice.hpp"
#include <algorithm>
namespace nxui { class Renderer;
struct Texture { std::size_t n = 0; int w = 0, h = 0; Texture() = default; Texture(const Texture&) = delete; ~Texture() { GpuDevice::leave(n); }
    bool loadFromSurface(GpuDevice&, Renderer&, const std::uint8_t*, int a, int b, int) { std::size_t block = 8; while (block < 128 && block < std::size_t(b)) block *= 2;
        const std::size_t size = (std::size_t(a * 4 + 63) / 64 * 64 * ((std::size_t(b) + block - 1) / block * block) + 4095) / 4096 * 4096; if (!GpuDevice::take(size)) return false; n = size; w = a; h = b; return true; }
    bool valid() const { return n > 0; } int width() const { return w; } int height() const { return h; } std::size_t allocationSize() const { return n; } };
}
