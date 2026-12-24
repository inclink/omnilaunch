#pragma once
// The notice as a drop that comes out of the edge of the screen (Prisma HOME
// 2.1). Its shape and its times are in switchu/notice_blob.hpp, shared with the
// overlay; here, how the menu draws it.
#include <nxui/core/Renderer.hpp>
#include <switchu/notice_blob.hpp>

namespace cards {

/// `midY`: its height on the screen. `left`: out of the left edge (the capture
/// button), else the right one (HOME). `light`: the light of the HOME button
/// now, 0 to 1, on its outline; under 0 there is none.
void drawNoticeBlob(nxui::Renderer& ren, const switchu::blob::Shape& shape, float midY, bool left, float light,
                    float alpha = 1.f);

} // namespace cards
