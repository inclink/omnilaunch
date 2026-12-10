// OmniLaunch-Mod: no-op accessibility (the espeak-ng screen reader was removed).
#include "core/AccessibilityManager.hpp"

AccessibilityManager::~AccessibilityManager() = default;

bool AccessibilityManager::initialize(bool, const std::string&, const std::string&) {
    m_enabled = false;
    return true;
}
void AccessibilityManager::shutdown() {}
void AccessibilityManager::cancelAnnouncement() {}
void AccessibilityManager::setEnabled(bool) { m_enabled = false; }
void AccessibilityManager::setSpeechRate(int wordsPerMinute) { m_speechRate = wordsPerMinute; }
bool AccessibilityManager::setVoiceForLanguageTag(const std::string&) { return false; }
std::string AccessibilityManager::voiceForLanguageTag(const std::string&) { return {}; }
void AccessibilityManager::announce(const std::string&, bool, bool) {}
void AccessibilityManager::announceAndDisable(const std::string&) {}
void AccessibilityManager::repeatLastAnnouncement() {}
void AccessibilityManager::announceFocus(nxui::Widget*, const std::string&, bool) {}
void AccessibilityManager::announceStructuredFocus(const std::string&, const std::string&, const std::string&,
                                                   bool, bool) {}
