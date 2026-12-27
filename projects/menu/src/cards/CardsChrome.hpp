#pragma once
// Drawing of the Cards HOME chrome (HomeNX D1b): background art, top bar with
// glass circles and the status pill, card faces and the info panel. Look
// adapted from upstream/homenx @ 0448cd4, projects/cards/src/CardsActivity.cpp
// (drawCover 261-272, glassCircle 7876-7886, drawBackground 7888-7919,
// drawTopBar 7921-8030, drawCards 8070-8144, drawPanel 8421-8528), with
// attribution in integration/provenance/homenx-intake.md. Pure drawing: no
// input, no state beyond loaded icon textures.

#include <chrono>
#include <nxui/core/Font.hpp>
#include <nxui/core/Texture.hpp>
#include <nxui/core/Types.hpp>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace nxui { class GpuDevice; class Renderer; }

namespace cards {

/// Where a copy comes from or goes to (the install island). The numbers are
/// kept in cart_install/route.txt: do not renumber.
enum class CopyPlace { None = 0, GameCard = 1, Console = 2, MicroSd = 3, External = 4, Captures = 5 };

struct StatusSnapshot {
    std::string clock;        // "16:25"
    int batteryPercent = -1;  // -1 unknown
    bool charging = false;
    float socCelsius = -1.f;  // -1 unknown
    std::string freeSpace;    // "13.3 GB", empty = hidden
    const nxui::Texture* avatar = nullptr;
    bool musicPlaying = false;
    std::string localSong;    // the owner's song playing (mini player), empty = none
    bool localPaused = false;
    float receiveProgress = -1.f; // Receive files in progress (0..1), < 0 none
    float receiveGlow = -1.f;    // how bright the light of HOME is while it listens (< 0: no light)
    bool receiveListening = false; // Receive files is on (its island shows, idle)
    bool usbConnected = false;    // SD shared with a computer (MTP)
    float installProgress = -1.f; // OmniLaunch-Mod: a game card being installed (0..1), < 0 none
    std::string installLabel;     // "Installing" (localised), shown with the percentage
    std::string installSpeed;     // "  ·  32 MB/s", or empty
    CopyPlace installFrom = CopyPlace::GameCard, installTo = CopyPlace::Console;
    bool installPaused = false;   // nothing moves while it waits
    bool installExpanded = false; // show the percentage (for a while after a page change)
    int wifiBars = -2;            // OmniLaunch-Mod: 0..3 Wi-Fi signal, 4 wired, -1 not connected, -2 not known yet
};

enum class TopButton { Menu, Sort, User, Bell, Music, Power, Settings, Count };

class CardsChrome {
public:
    bool load(nxui::GpuDevice& gpu, nxui::Renderer& ren, const std::string& assetsRoot);
    void release();

    nxui::Font& pillFont() { return m_pill; }
    /// A screen full of new texts takes too long for one frame, and the sound
    /// stops with it (Settings, 2.6): at most `n` new ones in this frame, the
    /// rest in the next ones. -1: no limit.
    void setNewPerFrame(int n) { m_newLeft = n; m_iconsLeft = 1; }
    int newLeft() const { return m_newLeft; }
    nxui::Font& titleFont() { return m_title; }
    nxui::Font& labelFont() { return m_label; }
    nxui::Font& smallFont() { return m_small; }
    nxui::Font& iconFont() { return m_glyphs; }

    /// Full-screen game art (OmniLaunch-Mod): landscape art fills the screen
    /// (sides cropped); portrait/square art is shown whole on the right over a
    /// blurred copy of itself (`blur`, from CardsArt::backgroundBlur).
    static void drawArt(nxui::Renderer& r, const nxui::Texture* tex, float alpha, float zoom = 1.f,
                        float panX = 0.f, float panY = 0.f, const nxui::Texture* blur = nullptr,
                        float dim = 1.f); // dim: the art's own brightness ("Darken background")
    /// Art fill (crop to cover), as upstream drawCover.
    static void drawCover(nxui::Renderer& r, const nxui::Texture* tex, const nxui::Rect& dst, float radius,
                          const nxui::Color& tint, float zoom = 1.f, float panX = 0.f, float panY = 0.f);

    static void drawDefaultBackground(nxui::Renderer& r, float time, bool motion, float alpha = 1.f);
    static void drawFramedArt(nxui::Renderer& r, const nxui::Texture* tex, const nxui::Texture* blur, float alpha,
                              const float* frame, float time, int hazePercent, bool bgMotion, float extraZoom = 1.f);
    static void drawBackgroundScrims(nxui::Renderer& r);
    /// The owner's default background picture (null = the drawn deep blue).
    static void setDefaultPicture(const nxui::Texture* tex);
    /// Or the PlayStation 3's wave (3.3, Ps3Background.hpp); without it, the blue one.
    static void setDefaultWaves(bool on);
    static void drawBlueBackground(nxui::Renderer& r, float time, bool motion, float alpha = 1.f);
    /// Music wave. style: 0 bars, 1 classic equaliser blocks (green / yellow /
    /// red, falling peak caps), 2 rainbow blocks, 3 rounded pills, 4 dots.
    /// `peaks` (may be null) are the caps; `vis` (0..1) fades the whole wave.
    /// OmniLaunch-Mod: the console (tablet between two Joy-Con) for "system
    /// memory", its screen filled to `fill` (0..1, <0 = plain); and a micro
    /// SD card. Centred on (cx, cy); h is the height. The OLED model is drawn
    /// with its bigger screen.
    void drawConsoleIcon(nxui::Renderer& r, float cx, float cy, float h, float fill, float a);
    void drawMicroSdIcon(nxui::Renderer& r, float cx, float cy, float h, float a);
    /// The place's own drawing, about 24 high at scale 1; `fill` fills the console's screen.
    void drawCopyPlace(nxui::Renderer& r, CopyPlace place, float cx, float cy, float scale, float fill, float a);
    /// Origin, what travels and destination, inside `box`. Too narrow for
    /// both, the origin goes and things come in from the left edge.
    void drawCopyRoute(nxui::Renderer& r, const StatusSnapshot& st, const nxui::Rect& box, float cy, float time, float a);
    static void drawWave(nxui::Renderer& r, const float* bands, const float* peaks, int count, float maxH,
                         const nxui::Color& color, int style, float vis, bool glow = true);
    void drawTopBar(nxui::Renderer& r, const StatusSnapshot& status, TopButton focused, bool topZone, float time);
    /// Pill hit areas from the last drawTopBar (empty when not drawn), for touch.
    const nxui::Rect& batteryRect() const { return m_batteryRect; }
    /// Where the page tabs end: the status islands stay right of it.
    void setIslandsLeftLimit(float x) { m_islandsLeft = x; }
    const nxui::Rect& musicHit() const { return m_musicHit; }
    const nxui::Rect& playersHit() const { return m_playersHit; }
    void glassCircle(nxui::Renderer& r, float cx, float cy, float d, bool focused, const char* icon,
                     float iconSize, float time);
    void icon(nxui::Renderer& r, const char* name, float cx, float cy, float size, const nxui::Color& tint);
    /// The picture itself (null while there is no room for it).
    /// Its file was read by a worker: only handed to the GPU here.
    void adoptIcon(const std::string& name, const nxui::DecodedImage& image);
    std::string iconFile(const std::string& name) const { return m_iconRoot + name + ".png"; }
    const nxui::Texture* picture(const char* name) { return iconTexture(name); }
    /// This console, as setsys says it (6 = OLED), read once.
    static int consoleModel();
    static bool consoleIsOled() { return consoleModel() == 6; }
    /// The same for a picture that is not square, by its height.
    void iconWide(nxui::Renderer& r, const char* name, float cx, float cy, float h, const nxui::Color& tint);
    void textMid(nxui::Renderer& r, nxui::Font& f, const std::string& s, float x, float cy, const nxui::Color& c);
    /// For texts whose numbers change all the time (a percentage, a speed):
    /// drawn word by word, so only the word that changed is a new picture.
    void textWords(nxui::Renderer& r, nxui::Font& f, const std::string& s, float x, float cy, const nxui::Color& c, float scale = 1.f);
    std::string fit(nxui::Font& f, const std::string& s, float maxWidth);
    /// Word-wraps `s` to `maxWidth`; at most `maxLines`, the last one ending in
    /// "..." only when text is still left over.
    /// Text that does not fit glides slowly to its end and back (with rests
    /// at both ends) so it can be read whole; text that fits is drawn as is
    /// (right-aligned in its room when alignRight). (OmniLaunch-Mod)
    void textMarquee(nxui::Renderer& r, nxui::Font& f, const std::string& s, float x, float y, float maxW,
                     const nxui::Color& c, bool alignRight = false);
    std::vector<std::string> wrap(nxui::Font& f, const std::string& s, float maxWidth, int maxLines = 4);

    struct AccentDef {
        const char* name;
        nxui::Color color;
    };
    static constexpr int kAccentCount = 7;
    static const AccentDef kAccents[kAccentCount];
    static const char* const kGlassNames[3];

    static void setStyle(int accentIndex, int glassStyle);
    static int currentGlass();
    static const nxui::Color kWhite;
    static const nxui::Color kGlassEdge;
    static const nxui::Color kGreen;
    static const nxui::Color kInstallInk; // a game card being installed (OmniLaunch-Mod)
    /// Battery colour while charging (OmniLaunch-Mod setting): a soft green or white.
    static nxui::Color chargeColor();
    static void setChargeColorChoice(int choice) { s_chargeChoice = choice; }
    static inline int s_chargeChoice = 0;
    static nxui::Color glassTint(float a = 1.f);
    static nxui::Color accent(float a = 1.f);

private:
    const nxui::Texture* iconTexture(const char* name);
    std::chrono::steady_clock::time_point m_iconRetry{}; // an icon did not fit: not before
    nxui::Font m_pill;
    int m_newLeft = -1;
    int m_iconsLeft = 1; // of those, icons: each one is read from the card
    nxui::Font m_title;
    nxui::Font m_label;
    nxui::Font m_small;
    nxui::Font m_glyphs;
    std::map<std::string, std::unique_ptr<nxui::Texture>> m_icons;
    std::unique_ptr<nxui::Texture> m_bolt; // of the battery (widgets/BatteryIcon.hpp)
    nxui::GpuDevice* m_gpu = nullptr;
    nxui::Renderer* m_ren = nullptr;
    std::string m_iconRoot;
    nxui::Rect m_batteryRect{1080.f, 26.f, 56.f, 27.f};
    nxui::Rect m_musicHit;
    float m_islandW[4]{};
    float m_islandV[4]{};       // spring velocity of each width (Dynamic Island feel)
    float m_islandTime = 0.f;
    std::string m_songShown;    // the title in the song's capsule, and since when it moves
    float m_songAt = 0.f;
    float m_islandsLeft = 640.f; // islands never reach left of this (the page tabs end there)
    void drawIslands(nxui::Renderer& r, const StatusSnapshot& st, float right, float y, float time,
                     bool musicFocus, float pulse);
    nxui::Rect m_playersHit;
};

} // namespace cards
