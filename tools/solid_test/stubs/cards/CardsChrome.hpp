#pragma once
#include <nxui/core/Renderer.hpp>
#include <map>
#include <string>
namespace cards { struct CardsChrome { std::map<std::string, nxui::Texture> all;
    const nxui::Texture* picture(const char* n) { auto& t = all[n]; if (!t.s) t.s = cairo_image_surface_create_from_png(("romfs/icons/cards/" + std::string(n) + ".png").c_str()); return &t; } }; }
