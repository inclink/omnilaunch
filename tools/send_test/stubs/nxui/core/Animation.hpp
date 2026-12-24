#pragma once
namespace nxui::Easing { inline float outCubic(float t) { const float k = 1.f - t; return 1.f - k * k * k; } }
