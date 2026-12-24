#pragma once
// PC stand-ins for CardsRemap.cpp: the page alone, over a pretended console.
#define CardsHomeActivity PadsHomeActivity
#include "../../../pads_test/stubs/fake.hpp"
#undef CardsHomeActivity
#include <algorithm>
#include <array>
namespace cards {
struct CardsHomeActivity {
    float m_time = 1; bool m_waitRelease = false; struct { void playSfx(Sfx) {} } m_audio;
    int nintendo = 0; struct Launch { int* n; void launchControllerRemapping() { ++*n; } }; struct { Launch l; Launch& launcher() { return l; } } m_core{{&nintendo}};
    CardsChrome m_chrome; nxui::Font m_fontIcons{20}; std::vector<std::string> toasts; void showToast(const std::string& s, const char* = nullptr) { toasts.push_back(s); }
    struct { std::string key = "buttons"; int left = 0; bool isClosing() const { return false; } std::string sectionKey() const { return key; } void close() { key.clear(); } void leaveContent() { ++left; } } m_sheet;
    struct Remap; std::shared_ptr<Remap> m_remap; CardsSheet::Section remapSection(); bool remapShown() const; void updateRemap(float dt); bool handleRemapInput(nxui::Input& in); void drawRemap(nxui::Renderer& ren, const nxui::Rect& area, float a, bool inIt);
};
}
