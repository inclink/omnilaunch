// The real window and cards of sending to another Switch, on the PC (test.sh).
#include "cards/CardsHomeActivity.hpp"
#define CardsChrome PadsChrome
#include "../pads_test/draw.hpp"
#undef CardsChrome
using namespace cards;
namespace cards {
#include "route.inc"
#include "words.inc"
std::vector<std::string> romFiles(const std::string& p) { return {p}; }
void CardsHomeActivity::loadReceiveIcon() {}
void CardsHomeActivity::answerTransfer(const std::string& w) { otherSwitchCommand(w); closeReceivePanel(); }
}
static int bad = 0;
#define CHECK(x) do { if (!(x)) { ++bad; std::printf("!! line %d: %s\n", __LINE__, #x); } } while (0)
static std::string out;
template <class F> static void picture(const std::string& name, F draw) {
    auto* s = cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1280, 720); nxui::Renderer r; r.c = cairo_create(s);
    r.drawGradientRect({0, 0, 1280, 720}, {.13f, .27f, .50f, 1}, {.05f, .09f, .20f, 1}); draw(r);
    cairo_surface_write_to_png(s, (out + "/" + name + ".png").c_str()); cairo_destroy(r.c); cairo_surface_destroy(s); }
static nxui::Texture art() { auto* s = cairo_image_surface_create(CAIRO_FORMAT_RGB24, 256, 256); nxui::Renderer r; r.c = cairo_create(s);
    r.drawGradientRect({0, 0, 256, 256}, {1.f, .72f, .25f, 1}, {.86f, .20f, .35f, 1}); r.drawCircle({180, 80}, 34, {1, 1, .8f, 1}); r.drawTriangle({0, 256}, {190, 256}, {95, 120}, {.25f, .10f, .35f, 1}); r.drawTriangle({110, 256}, {256, 256}, {200, 150}, {.38f, .14f, .42f, 1}); cairo_destroy(r.c); return {s}; }
int main(int, char** v) {
    out = v[1];
    CardsHomeActivity h; h.m_catalog.rebuild(0); h.m_catalog.at(0).icon = std::make_unique<nxui::Texture>(art());
    auto run = [&](float s) { for (int i = 0; i < s * 60; ++i) { h.m_time += 1 / 60.f; picture("scratch", [&](auto& r) { h.drawSendPanel(r); }); } };
    auto press = [&](nxui::Button b) { nxui::Input in; in.down = static_cast<std::uint64_t>(b); h.handleSendPanelInput(in); nxui::Input none; h.handleSendPanelInput(none); };
    auto shot = [&](const char* n) { picture(n, [&](auto& r) { h.drawSendPanel(r); }); };
    using B = nxui::Button;
    h.openSendPanel(1, "The Legend of the Long Mountain: Definitive Edition"); run(1); shot("panel0-search");
    press(B::A); CHECK(h.commands.empty());
    h.m_transfer.net = false; shot("panel1-nowifi"); h.m_transfer.net = true;
    h.m_transfer.near = {{"aa", "Switch de Cuarto"}}; run(.5f); press(B::DDown); CHECK(h.m_send.sel == 0);
    h.m_transfer.near = {{"aa", "Switch de Cuarto"}, {"bb", "Sala"}, {"cc", "Nintendo Switch"}}; run(.5f);
    press(B::DDown); CHECK(h.m_send.sel == 1); shot("panel2-list");
    h.m_transfer.near = {{"bb", "Sala"}, {"cc", "Nintendo Switch"}}; press(B::X); CHECK(h.m_send.sel == 0); // still on Sala
    press(B::A); CHECK(h.commands.size() == 1 && h.commands[0] == "to bb"); press(B::A); CHECK(h.commands.size() == 1);
    h.m_transfer.phase = "waiting"; run(.7f); shot("panel3-waiting");
    press(B::B); CHECK(h.canceled == 1 && !h.m_send.open);
    { nxui::Input in; h.m_waitRelease = false; h.openSendPanel(1, "Juego"); h.m_transfer.near = {{"aa", "A"}, {"bb", "B"}}; run(.4f); in.up = true; in.x = h.m_send.rows[1].x + 9; in.y = h.m_send.rows[1].y + 9; h.handleSendPanelInput(in); CHECK(h.commands.back() == "to bb"); h.closeSendPanel(false); CHECK(h.canceled == 1); }
    // What of the game goes: all of it chosen, what was bought cannot be.
    { auto& t = h.m_transfer; h.commands.clear(); h.canceled = 0; t.asked = false; t.phase = "parts"; t.near.clear(); t.partsHere = t.partsCan = 7; t.dlc = 3; t.partBytes[0] = 7ll << 30; t.partBytes[1] = 900ll << 20; t.partBytes[2] = 2ll << 30;
      h.openSendPanel(1, "The Legend of the Long Mountain: Definitive Edition"); run(.6f); press(B::X); press(B::DUp); CHECK(h.m_send.part == 2 && h.m_send.mask == 7); shot("panel4-parts");
      press(B::DUp); press(B::DUp); press(B::A); CHECK(h.m_send.mask == 6); press(B::DUp); CHECK(h.m_send.part == 0); shot("panel5-parts-some");
      for (int i = 0; i < 3; ++i) press(B::DDown); press(B::A); CHECK(h.commands.size() == 1 && h.commands[0] == "parts 6"); press(B::A); CHECK(h.commands.size() == 1); shot("panel6-after");
      t.partsCan = 6; h.openSendPanel(1, "Juego"); run(.4f); press(B::X); CHECK(h.m_send.mask == 6); shot("panel7-bought"); for (int i = 0; i < 3; ++i) press(B::DUp); press(B::A); CHECK(h.m_send.mask == 6);
      press(B::DDown); press(B::A); press(B::DDown); press(B::A); CHECK(h.m_send.mask == 0); press(B::DDown); press(B::A); CHECK(h.commands.size() == 1 && !h.m_send.partsSent); shot("panel8-none");
      nxui::Input in; in.up = true; in.x = h.m_send.partRows[1].x + 9; in.y = h.m_send.partRows[1].y + 9; h.handleSendPanelInput(in); CHECK(h.m_send.mask == 2); press(B::B); CHECK(h.canceled == 1 && !h.m_send.open); }
    // The other side: who sends, what, and where it goes.
    { auto& t = h.m_transfer; t = {}; t.way = "receive"; t.phase = "asking"; t.title = 1; t.name = "The Legend of the Long Mountain: Definitive Edition"; t.with = "Switch de Cuarto"; t.total = 9ll << 30; t.partsHere = 7; t.dlc = 3; t.need[0] = t.need[1] = 9ll << 30; t.room[0] = 61ll << 30; t.room[1] = 2ll << 30;
      const auto show = [&](const char* n) { picture(n, [&](auto& r) { h.drawReceivePanel(r); }); }; const auto wait = [&](float s) { for (int i = 0; i < s * 60; ++i) { h.m_time += 1 / 60.f; show("scratch"); } };
      const auto key = [&](nxui::Button b) { nxui::Input none; h.handleReceivePanelInput(none); nxui::Input in; in.down = static_cast<std::uint64_t>(b); h.handleReceivePanelInput(in); };
      h.commands.clear(); h.m_core.c.cartInstallTarget = 4; h.openReceivePanel(); CHECK(h.m_recv.sel == 0); key(B::A); CHECK(h.commands.empty()); wait(.6f); show("recv1-game");
      key(B::DDown); key(B::A); CHECK(h.m_recv.sel == 1 && h.commands.empty()); key(B::DUp); key(B::A); CHECK(h.commands.back() == "accept 5" && !h.m_recv.open);
      t.room[1] = 20ll << 30; t.partsHere = 1; h.openReceivePanel(); CHECK(h.m_recv.sel == 1); wait(.6f); show("recv2-memory"); key(B::B); CHECK(h.commands.back() == "reject");
      t.files = true; t.title = 77; t.name = "Metal Slug X"; t.total = 41ll << 20; t.replaces = 2; h.openReceivePanel(); wait(.6f); show("recv3-rom"); key(B::A); CHECK(h.commands.back() == "accept 0"); h.m_core.c.cartInstallTarget = 5; }
    // Several at once, on both sides.
    { auto& t = h.m_transfer; const auto keep = h.m_waitRelease; t = {}; t.batch = 6; t.kind = 2; for (int i = 1; i < 3; ++i) h.m_catalog.at(i).icon = std::make_unique<nxui::Texture>(art());
      h.openSendPanel(1, "Metal Slug X"); h.m_send.ids = {1, 2, 3, 4, 5, 6}; h.m_send.names = {"Metal Slug X", "Contra III", "Un nombre muy largo que no cabe en su lugar de la ventana", "Cuatro", "Cinco", "Seis"}; h.m_send.what = h.transferWhat(); CHECK(h.m_send.what.rfind("6 ", 0) == 0); t.near = {{"aa", "Sala"}}; run(.8f); shot("several1-send"); run(1.38f); shot("several1b-step"); run(.4f); shot("several1c-next"); h.closeSendPanel(false); run(.5f);
      t.way = "receive"; t.phase = "asking"; t.files = true; t.title = 77; t.name = "Metal Slug X"; t.with = "Switch de Cuarto"; t.total = 212ll << 20; t.batchAt = 1; h.openReceivePanel(); for (int i = 0; i < 40; ++i) { h.m_time += 1 / 60.f; picture("scratch", [&](auto& r) { h.drawReceivePanel(r); }); } picture("several2-receive", [&](auto& r) { h.drawReceivePanel(r); }); h.closeReceivePanel(); CHECK(!h.transferCount().empty());
      t.phase = "copying"; t.files = false; const int before = h.reflows; h.showIncomingCard(); CHECK(h.reflows == before && !t.cardShown); t = {}; h.m_waitRelease = keep; }
    // The ribbon: on, waiting and coming off; the first A is for it.
    { h.tieGift(5); CHECK(h.hasGift(5)); const float t0 = h.m_time; auto tex = art();
      picture("gift", [&](auto& r) { int k = 0; const auto one = [&](float at, float x, float y, float side) { h.m_time = at; const auto c = h.giftRect(5, {x, y, side, side}); r.drawTextureRounded(&tex, c, 18, {1, 1, 1, 1}); h.drawGift(r, 5, c); };
        for (float s : {.18f, .40f, .60f, .75f, 2.f}) one(t0 + s, 40.f + 245.f * k++, 50, 164); one(t0 + 2, 1100, 480, 112); h.m_time = t0 + 3; CHECK(h.openGift(5)); CHECK(!h.hasGift(5) && h.openGift(5)); k = 0;
        for (float s : {.12f, .27f, .36f, .46f, .58f}) one(t0 + 3 + s, 40.f + 245.f * k++, 280, 164); k = 0; for (float s : {.72f, .9f, 1.1f, 1.4f}) one(t0 + 3 + s, 40.f + 245.f * k++, 510, 164); });
      h.m_time = t0 + 5; CHECK(!h.openGift(5)); }
    // Storage: the biggest first, filters, move and delete.
    { h.m_catalog.list.clear(); const char* names[] = {"Aventura en la Montaña", "Carreras Nocturnas", "The Legend of the Long Mountain: Definitive Edition and Friends of the North", "Fútbol 26", "Granja Feliz", "Borrado", "Cartucho"};
      for (int i = 0; i < 7; ++i) h.m_catalog.list.push_back({std::uint64_t(i + 1), names[i]}); std::FILE* f = std::fopen((out + "/uno.zip").c_str(), "w"); std::fputs("rom", f); std::fclose(f); h.m_catalog.roms = {{77, "Metal Slug X", out + "/uno.zip"}};
      h.commands.clear(); h.m_send = {}; h.m_waitRelease = false; h.openStorage(); const auto show = [&](const char* n) { picture(n, [&](auto& r) { h.drawStorage(r); }); }; const auto wait = [&](float s) { for (int i = 0; i < s * 60; ++i) { h.m_time += 1 / 60.f; h.updateStorage(); show("scratch"); } };
      const auto key = [&](nxui::Button b) { h.updateStorage(); nxui::Input none; h.handleStorageInput(none); nxui::Input in; in.down = static_cast<std::uint64_t>(b); h.handleStorageInput(in); };
      wait(.6f); show("sto1"); key(B::DDown); key(B::A); CHECK(h.m_userSelect->up && h.m_userSelect->buttons.size() == 3); // game 4, only on the micro SD
      h.m_userSelect->press(1); CHECK(h.toast == "Espacio insuficiente" || !h.toast.empty()); CHECK(h.commands.empty());
      key(B::R); key(B::R); wait(.3f); show("sto2-memory"); key(B::A); CHECK(h.m_userSelect->buttons.size() == 4); h.m_userSelect->press(2); CHECK(h.commands.back() == "copy 3 5 9"); wait(.3f); show("sto3-moving");
      key(B::A); h.m_userSelect->press(1); CHECK(h.canceled > 0); h.m_cartInstall.id = 0; wait(.1f); key(B::A); h.m_userSelect->press(3); CHECK(h.m_userSelect->up); h.m_userSelect->press(1); CHECK(h.commands.back() == "delete 3");
      key(B::R); wait(.2f); key(B::A); CHECK(h.m_userSelect->buttons.size() == 2); h.m_userSelect->press(1); h.m_userSelect->press(1); CHECK(h.m_catalog.roms.empty()); wait(.2f); show("sto4-empty"); key(B::B); CHECK(!h.storageOpen()); wait(.4f); CHECK(!h.m_storage);
      h.m_catalog.list = {{1}, {2}, {3}}; h.m_catalog.rebuild(0); }
    // The one that arrives takes the first place, with the focus on it.
    auto& t = h.m_transfer; t = {}; t.way = "receive"; t.phase = "asking"; t.title = 9; t.total = 1000; t.with = "Sala"; t.name = "Juego";
    h.m_selected = 2; h.showIncomingCard(); CHECK(h.m_catalog.count() == 3);
    t.phase = "copying"; h.showIncomingCard(); CHECK(h.m_catalog.count() == 4 && h.m_catalog.at(h.m_selected).app.titleId == 9 && h.reflows == 1); h.showIncomingCard(); CHECK(h.reflows == 1);
    h.m_selected = 2; h.dropIncomingCard(); CHECK(h.m_catalog.count() == 3 && h.m_catalog.at(h.m_selected).app.titleId == 2);
    // One that is here already (its update comes) is brought to the front.
    t.title = 3; t.cardShown = false; h.m_selected = 0; h.m_core.c.opened.clear(); h.showIncomingCard(); CHECK(h.m_catalog.incoming() == 0 && h.m_catalog.at(h.m_selected).app.titleId == 3 && h.m_core.c.opened.size() == 1); t.title = 9;
    // Its entrance.
    picture("entrance", [&](auto& r) { CardEntry n; n.app.titleId = 9; n.icon = std::make_unique<nxui::Texture>(art()); h.m_incomingCard = 9; int k = 0; for (float s : {.4f, .6f, .8f, 1.1f}) { h.m_incomingAt = h.m_time - s; const nxui::Rect c{80.f + 300.f * k++, 200, 164, 164}; r.drawTextureRounded(n.icon.get(), c, 18, {1, 1, 1, 1}); t.done = 20; h.drawTransferCard(r, n, c, 1); } h.m_incomingCard = 0; });
    // The cards, large and small.
    CardEntry e; e.app.titleId = 9; e.icon = std::make_unique<nxui::Texture>(art()); CardEntry plain; plain.app.titleId = 9;
    picture("cards", [&](auto& r) { int k = 0;
        for (const char* way : {"receive", "send"}) { int col = 0;
            for (auto [p, ph] : {std::pair{120, "copying"}, {640, "copying"}, {420, "lost"}, {1000, "finishing"}}) { t.way = way; t.phase = ph; t.done = p; t.shown = p / 1000.f; h.m_time += .37f;
                const nxui::Rect c{70.f + col * 300.f, 60.f + k * 330.f, 210, 210}; r.drawTextureRounded(e.icon.get(), c, 18, {1, 1, 1, 1}); h.drawTransferCard(r, e, c, 1); ++col; } ++k; } });
    picture("cards-small", [&](auto& r) { int col = 0; for (const char* way : {"receive", "send"}) for (auto* x : {&e, &plain}) { t.way = way; t.phase = "copying"; t.done = 430; t.shown = .43f; const nxui::Rect c{70.f + col++ * 200.f, 80, 150, 150}; r.drawRoundedRect(c, {.2f, .23f, .31f, .9f}, 18); if (x->icon) r.drawTextureRounded(x->icon.get(), c, 18, {1, 1, 1, 1}); h.drawTransferCard(r, *x, c, 0); } });
    // The island: consoles apart, and the other routes as they were.
    picture("island", [&](auto& r) { cairo_scale(r.c, 3, 3); int k = 0;
        for (auto [a, b, w] : {std::tuple{CopyPlace::Console, CopyPlace::Console, 156.f}, {CopyPlace::GameCard, CopyPlace::Console, 116.f}, {CopyPlace::Console, CopyPlace::External, 116.f}, {CopyPlace::Captures, CopyPlace::External, 116.f}})
            for (int i = 0; i < 2; ++i) { StatusSnapshot s; s.installFrom = a; s.installTo = b; s.installProgress = .5f; s.installPaused = false; const nxui::Rect box{20.f + i * 190.f, 14.f + k * 55.f, w, 40}; r.drawRoundedRect(box, {0, 0, 0, .55f}, 20); h.m_chrome.drawCopyRoute(r, s, box, box.y + 20, 1.f + i * .5f, 1); if (i) ++k; } });
    std::remove((out + "/scratch.png").c_str());
    std::puts(bad ? "FAILED" : "all good"); return bad != 0;
}
