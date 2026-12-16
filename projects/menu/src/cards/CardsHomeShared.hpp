#pragma once
// Small pieces that more than one CardsHome*.cpp / CardsSettings*.cpp needs.
// Only for the CardsHomeActivity sources; whatever a single file uses stays there.
#include <nxui/core/I18n.hpp>
#include <string>

namespace cards {

#ifdef SWITCHU_HOMEBREW
inline constexpr const char* kAssets = "romfs:";
#else
inline constexpr const char* kAssets = "sdmc:/switch/OmniLaunch";
#endif

// Return to HOME (OmniLaunch-Mod): where the HOME starts from.
inline constexpr float kReturnStartScale = 1.05f;
inline constexpr float kReturnStartDim = 0.6f;

inline constexpr float kSwitchFadeOut = 0.18f;
inline constexpr float kSwitchFadeIn = 0.25f;

inline std::string onOff(bool v) {
    auto& t = nxui::I18n::instance();
    return v ? t.tr("common.active", "Active") : t.tr("common.disabled", "Disabled");
}

} // namespace cards
