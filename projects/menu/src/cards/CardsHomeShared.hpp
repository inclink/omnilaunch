#pragma once
// Small pieces that more than one CardsHome*.cpp / CardsSettings*.cpp needs.
// Only for the CardsHomeActivity sources; whatever a single file uses stays there.
#include "core/UpdateSource.hpp"
#include <nxui/core/I18n.hpp>
#include <string>
#include <vector>

namespace net { class NetService; }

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

// SteamGridDB search languages (Settings › Images and its own screen).
inline const std::vector<std::string>& sgdbLanguageTags() {
    static const std::vector<std::string> kTags = {
        "auto", "en", "ja", "es", "fr", "de", "it", "pt-BR", "ru", "zh-Hans", "zh-Hant", "ko"};
    return kTags;
}
inline std::vector<std::string> sgdbLanguageNames() {
    auto& i18n = nxui::I18n::instance();
    return {i18n.tr("common.auto", "Auto"),
            i18n.tr("languages.en-US", "English"),
            i18n.tr("languages.ja-JP", "Japanese"),
            i18n.tr("languages.es-ES", "Spanish"),
            i18n.tr("languages.fr-FR", "French"),
            i18n.tr("languages.de-DE", "German"),
            i18n.tr("languages.it-IT", "Italian"),
            i18n.tr("languages.pt-BR", "Portuguese (Brazil)"),
            i18n.tr("languages.ru-RU", "Russian"),
            i18n.tr("languages.zh-CN", "Simplified Chinese"),
            i18n.tr("languages.zh-TW", "Traditional Chinese"),
            i18n.tr("languages.ko-KR", "Korean")};
}
/// The tag `dir` steps away from `current` (wraps around).
inline std::string sgdbLanguageStep(const std::string& current, int dir) {
    const auto& tags = sgdbLanguageTags();
    int idx = 0;
    for (std::size_t i = 0; i < tags.size(); ++i)
        if (tags[i] == current) idx = static_cast<int>(i);
    const int n = static_cast<int>(tags.size());
    idx = ((idx + (dir < 0 ? -1 : 1)) % n + n) % n;
    return tags[static_cast<std::size_t>(idx)];
}
inline std::string sgdbLanguageName(const std::string& current) {
    const auto& tags = sgdbLanguageTags();
    const auto names = sgdbLanguageNames();
    for (std::size_t i = 0; i < tags.size(); ++i)
        if (tags[i] == current) return names[i];
    return names[0];
}

// Ronda 82: the version a release says in its title ("Prisma HOME 1.0" ->
// "1.0"); empty for the ones from before versions ("Prisma HOME build 132").
inline std::string versionOfTitle(const std::string& title) {
    const std::size_t at = title.find_last_of(' ');
    const std::string v = at == std::string::npos ? title : title.substr(at + 1);
    const bool plain = !v.empty() && v.size() <= 12 && v.find_first_not_of("0123456789.") == std::string::npos;
    return plain && v.find('.') != std::string::npos && v.front() != '.' && v.back() != '.' ? v : std::string();
}

// How core/UpdateSource asks from a worker (CardsSystemUpdate.cpp).
updates::Get updateAsker(net::NetService* service);

} // namespace cards
