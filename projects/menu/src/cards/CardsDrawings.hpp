#pragma once
// The little animated drawings that explain Prisma HOME (4.1): the welcome
// (CardsTourScenes.cpp), the cards of the first time (CardsFirstTime.cpp) and
// the Guide (CardsGuide.cpp) all use these, so a thing looks the same in the
// three. Each one is laid out in 360 x 200 around a centre and goes round by
// itself; nothing here keeps a state.
#include "cards/CardsHomeActivity.hpp"
#include <string>

namespace cards::drawings {

enum class Scene { Cart, Phone, Consoles, Drive, Tv, Music, Gallery, Ds, Classic, Folder, Vita, Look, Pads, Panel, Notices, Power };
/// By its name in romfs/notes/guia.json ("phone"); an unknown one is Folder.
Scene sceneOf(const std::string& name);

struct Pen {
    nxui::Renderer& ren;
    CardsChrome& chrome;
    float time = 0.f;  // seconds since it came in
    float alpha = 1.f;
};

/// `scale` 1: 360 x 200 around the centre.
void draw(Pen pen, Scene scene, float cx, float cy, float scale = 1.f);

/// The screen of the console with a game on it and one of Prisma's panels over
/// it, as the console shows it (projects/overlay/src/ui.cpp), in any 16:9 place.
enum class Over { Panel, Volume, Shot, Pad, Power };
void drawOver(Pen pen, Over what, const nxui::Rect& screen, bool noticesTop);

/// The rounded box that a drawing, a topic or an option sits on.
void plate(nxui::Renderer& ren, const nxui::Rect& r, float radius, bool lit, float alpha);
/// A little tile, as those of the HOME. `kind` chooses its colours and sign.
void tile(Pen pen, const nxui::Rect& r, int kind, float alpha);
/// A round mark: done. `k` 0 to 1, how much of it has come.
void tick(nxui::Renderer& ren, float x, float y, float r, float k, float alpha);

float mix(float a, float b, float t);
/// 0 to 1, softly, from `from` and in `lasts` seconds.
float ramp(float t, float from, float lasts);
/// Comes with a small push past its place, for things that appear.
float pop(float t, float from);

} // namespace cards::drawings
