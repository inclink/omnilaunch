#pragma once
#include <cairo.h>
namespace nxui {
struct Texture { cairo_surface_t* s = nullptr; bool valid() const { return s != nullptr; }
    int width() const { return cairo_image_surface_get_width(s); } int height() const { return cairo_image_surface_get_height(s); } };
}
