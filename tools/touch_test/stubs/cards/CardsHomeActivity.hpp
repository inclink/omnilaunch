#pragma once
// PC stand-ins for CardsSwipe.cpp: something open over a HOME, as two pictures.
#define CardsHomeActivity PadsHomeActivity
#include "../../../pads_test/stubs/fake.hpp"
#undef CardsHomeActivity
#include <nxui/core/EdgeSwipe.hpp>
#include <algorithm>
#include <cmath>
struct Edges : nxui::EdgeSwipe { bool s = true, b = true; void allow(bool, bool) { EdgeSwipe::allow(s, b); } }; // which ones, the test says
struct FakeInput { Edges e; Edges& edges() { return e; } void setBackAs(nxui::Button) {} };
namespace cards {
struct CardsHomeActivity { bool dockHeld() const { return false; }
    struct App { FakeInput in; FakeInput& input() { return in; } } m_app; App& app() { return m_app; }
    struct Text { bool isActive() const { return false; } } *m_text = nullptr;
    cairo_surface_t *home = nullptr, *now = nullptr; bool m_libraryOpen = false, bare = false; int kept = 0;
    bool onBareHome() const { return bare; }
    void picture(nxui::Renderer& r, cairo_surface_t* s) { cairo_set_source_surface(r.c, s, 0, 0); cairo_paint(r.c); }
    void drawHomeBackground(nxui::Renderer& r) { picture(r, home); } void drawHomeFront(nxui::Renderer&) {}
    void drawDots(nxui::Renderer&) {} void drawPower(nxui::Renderer&) {} void drawCardOptions(nxui::Renderer&) {} void drawInstallDialog(nxui::Renderer&) {} void drawWifi(nxui::Renderer&) {} void drawScreen(nxui::Renderer&) {} void drawShare(nxui::Renderer&) {}
    void drawGuide(nxui::Renderer&) {} void drawWhatsNew(nxui::Renderer&) {} void drawEgg(nxui::Renderer&) {} void drawMiniPlayer(nxui::Renderer&) {}
#include "swipe.inc"
};
}
