#pragma once
// OmniLaunch-Mod: writes down, once, which pictures of controllers this
// console carries in its own screens (names, sizes and formats only; no
// picture is copied). It decides whether the Controllers screen can use them.

#include <functional>

namespace padimages {

/// Blocking: run it on a worker. Does nothing if the list already exists.
/// `stop` is asked between files: true leaves it for another time.
void listOnce(const std::function<bool()>& stop);

} // namespace padimages
