#pragma once
#include "Texture.hpp"
#include "Types.hpp"
namespace nxui { class Renderer { public: int drawn = 0; void drawTexture(const Texture*, const Rect&, const Color&) { ++drawn; } }; }
