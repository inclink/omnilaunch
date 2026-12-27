#pragma once
#include "cards/CardsHomeActivity.hpp"
namespace home { inline bool anyInputHeld(const nxui::Input& in) { return in.down || in.holding; } }
