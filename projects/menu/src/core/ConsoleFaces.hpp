#pragma once
// The pictures for users that this console brings (4.9), read from its own system
// data (AvatarImage) while they are being looked at. From any thread.
#include "core/FacePicture.hpp"
#include <string>
#include <vector>

namespace console_faces {

/// Opens them; `names` in order, empty if this console does not hand them over.
/// What it returns is for the other two: an older one no longer does anything.
int open(std::vector<std::string>& names);
/// One of them, 256 on a side, with nothing behind it. Empty if it is not as expected.
face::Pixels read(int opened, const std::string& name);
void close(int opened);

} // namespace console_faces
