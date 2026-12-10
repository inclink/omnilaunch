#pragma once

#include <nxui/widgets/Widget.hpp>
#include <string>
#include <vector>

class AccessibilityManager {
public:
    AccessibilityManager() = default;
    ~AccessibilityManager();

    // OmniLaunch-Mod: speech is disabled; initialize() records nothing.
    bool initialize(bool enabled, const std::string& voice = "fr",
                    const std::string& dataRoot = {});
    void shutdown();
    /// Release view-specific speech without terminating the process engine.
    void cancelAnnouncement();

    void setEnabled(bool enabled);
    bool enabled() const { return m_enabled; }
    void setSpeakHints(bool enabled) { m_speakHints = enabled; }
    bool speakHints() const { return m_speakHints; }
    void setSpeakContextEveryFocus(bool enabled) { m_speakContextEveryFocus = enabled; }
    bool speakContextEveryFocus() const { return m_speakContextEveryFocus; }
    void setSpeechRate(int wordsPerMinute);
    int speechRate() const { return m_speechRate; }

    bool setVoiceForLanguageTag(const std::string& languageTag);
    static std::string voiceForLanguageTag(const std::string& languageTag);

    void announce(const std::string& text, bool interrupt = true, bool allowRepeat = false);
    void announceAndDisable(const std::string& text);
    void repeatLastAnnouncement();
    void announceFocus(nxui::Widget* widget, const std::string& context = {},
                       bool forceRepeat = false);
    void announceStructuredFocus(const std::string& context,
                                 const std::string& position,
                                 const std::string& summary,
                                 bool forceRepeat = false,
                                 bool forceContext = false);

private:
    // OmniLaunch-Mod: the espeak-ng voice was removed. The interface is kept so
    // widgets compile unchanged; every call is a no-op.
    bool m_enabled = false;
    bool m_speakHints = false;
    bool m_speakContextEveryFocus = false;
    int m_speechRate = 190;
};
