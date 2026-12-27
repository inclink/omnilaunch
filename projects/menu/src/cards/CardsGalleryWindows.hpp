#pragma once
// Where everything is in the windows over the Gallery (3.2): deleting, and
// sending with LocalSend. Drawn by CardsGalleryWindows.cpp, answered by CardsShare.cpp.
#include <nxui/core/Types.hpp>

namespace cards::gallerywin {

// "Delete this capture?": what goes, and the two answers.
inline const nxui::Rect kDelete{446.f, 216.f, 388.f, 288.f};
inline const nxui::Rect kDeleteYes{kDelete.x + 20.f, kDelete.y + 222.f, 168.f, 46.f};
inline const nxui::Rect kDeleteNo{kDelete.x + 200.f, kDelete.y + 222.f, 168.f, 46.f};

// Sending: the devices, or the one it goes to.
inline const nxui::Rect kSend{340.f, 112.f, 600.f, 496.f};
inline constexpr int kSendRows = 5;
inline nxui::Rect sendRow(int i) { return {kSend.x + 26.f, kSend.y + 96.f + 67.f * static_cast<float>(i), kSend.width - 52.f, 60.f}; }
inline const nxui::Rect kSendStop{kSend.x + kSend.width * 0.5f - 95.f, kSend.y + kSend.height - 72.f, 190.f, 46.f};

} // namespace cards::gallerywin
