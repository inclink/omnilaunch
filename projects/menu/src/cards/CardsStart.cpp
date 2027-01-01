// The console turning on (5.7): from black, the wave comes in agitated with the
// name of Prisma HOME; it calms down while the HOME comes together (pumpBuild, as
// after the welcome). The sound is the owner's (Prisma HOME/Sonidos/Encendido).
#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsHomeShared.hpp"
#include "cards/Ps3Background.hpp"
#include "core/DebugLog.hpp"
#include "core/PrismaFolder.hpp"
#include "home/HomeCore.hpp"
#include <nxui/core/I18n.hpp>
#include <algorithm>
#include <cmath>

namespace cards {

namespace {
// Seconds, from when it begins to be seen.
constexpr float kWaveAt = 0.45f, kWaveFor = 2.6f, kNameAt = 1.55f, kNameOut = 3.55f, kIntroFor = 4.0f;
constexpr float kCalmFor = 3.2f;   // from agitated to as always, while the HOME comes
constexpr float kSoundWait = 3.f;  // black until its sound is ready, no more than this
constexpr float kSoundLate = 1.5f; // after this it would not go with what is seen
const nxui::Rect kScreen{0.f, 0.f, 1280.f, 720.f};
float ramp(float t, float from, float over) { t = std::clamp((t - from) / over, 0.f, 1.f); return t * t * (3.f - 2.f * t); }
} // namespace

// Also from Settings, to see it.
void CardsHomeActivity::startIntro() {
    auto& s = m_tour;
    if (tourBuilding() || s.open) return;
    ensureClockFont();
    s.intro = s.boot = true;
    s.asked = s.sounded = false;
    s.introT = s.introWait = s.waveIn = 0.f;
    s.rush = 1.f;
    m_audio.forgetBoot();
    ps3bg::enter(0.f, 1.f);
    m_waitRelease = true;
    DebugLog::log("[start] the wave comes in");
}

// The wave is put in its place whatever happens: also when a button cuts it short.
void CardsHomeActivity::pumpStartWave() {
    auto& s = m_tour;
    if (s.waveIn >= 1.f && s.rush <= 0.f) return;
    const float dt = std::min(m_inputDt, 1.f / 30.f);
    if (!s.intro || s.introT >= kWaveAt) s.waveIn = std::min(1.f, s.waveIn + dt / kWaveFor);
    if (!s.intro && !s.buildWait) s.rush = std::max(0.f, s.rush - dt / kCalmFor);
    const float k = s.waveIn;
    ps3bg::enter(k * (2.f - k), s.rush * s.rush * (3.f - 2.f * s.rush));
}

void CardsHomeActivity::pumpIntro() {
    auto& s = m_tour;
    const float dt = std::min(m_inputDt, 1.f / 30.f);
    if (m_lock.isLocked()) { // it went to sleep: the lock screen has it from here
        s.intro = s.boot = false;
        s.waveIn = 1.f;
        s.rush = 0.f;
        ps3bg::enter(1.f, 0.f);
        m_audio.fadeOutStart(200);
        m_bootSoundUntil = -1.f;
        return;
    }
    // Its sound: looked for once the mixer is there. They begin together.
    auto& audio = m_core.audioServices();
    const bool mixer = !audio.loadFuture.valid() || audio.loadFuture.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
    if (!s.asked && mixer) {
        s.asked = true;
        audio.waitForLoad();
        try {
            (void)m_core.threadPool().submit([&sound = m_audio]() {
                try { sound.loadBoot(prisma::bootSound()); } catch (...) { sound.loadBoot({}); }
            });
        } catch (...) { /* closing: without it */ }
    }
    if (s.introT <= 0.f) {
        s.introWait += m_inputDt;
        if (!m_audio.bootLooked() && s.introWait < kSoundWait) return;
        DebugLog::log("[start] begins after %.1f s", static_cast<double>(s.introWait));
    }
    if (!s.sounded && m_audio.bootLooked() && s.introT < kSoundLate) {
        s.sounded = true;
        const auto& c = m_core.config();
        const float length = c.cards.sounds ? m_audio.playBoot(c.sfxVolume) : 0.f;
        if (length > 0.f) {
            m_bootSoundUntil = m_time + std::min(length, 12.f);
            m_noticeDuckUntil = std::max(m_noticeDuckUntil, m_bootSoundUntil); // seen from Settings there is music
        }
        DebugLog::log("[start] its sound: %.1f s", static_cast<double>(length));
    }
    s.introT += dt;
    if (s.introT >= kIntroFor) skipIntro();
}

// The HOME comes together now.
void CardsHomeActivity::skipIntro() {
    auto& s = m_tour;
    s.intro = false;
    s.buildWait = true;
    s.buildFrom = m_time - 0.5f;
    m_waitRelease = true;
}

// Until the HOME begins to come.
void CardsHomeActivity::drawIntro(nxui::Renderer& ren) {
    const auto& s = m_tour;
    ren.drawRect(kScreen, {0.f, 0.f, 0.f, 1.f});
    const float light = ramp(s.introT, 0.1f, 1.5f);
    if (light <= 0.f) return;
    if (!ps3bg::draw(ren, light, true)) {
        CardsChrome::drawBlueBackground(ren, driftTime(), true);
        if (light < 1.f) ren.drawRect(kScreen, {0.f, 0.f, 0.f, 1.f - light});
    }
    const float in = ramp(s.introT, kNameAt, 0.8f), a = in * (1.f - ramp(s.introT, kNameOut, 0.45f));
    if (a <= 0.f || !s.intro) return;
    // Over the cloth, where it is darker. Its letters come closer to each other as they light up.
    const std::string name = "Prisma HOME";
    const float gap = 2.f + 9.f * (1.f - in), icon = 92.f * (1.08f - 0.08f * in);
    float wide = -gap;
    for (const char c : name) wide += m_fontLockText.measure(std::string(1, c)).x + gap;
    ren.drawCircle({640.f, 112.f}, 84.f, nxui::Color{1.f, 1.f, 1.f, 0.05f * a}, 64);
    m_chrome.icon(ren, "prisma", 640.f, 112.f, icon, CardsChrome::kWhite.withAlpha(a));
    float x = 640.f - wide * 0.5f;
    for (const char c : name) {
        const std::string one(1, c);
        m_chrome.textMid(ren, m_fontLockText, one, x, 202.f, CardsChrome::kWhite.withAlpha(a));
        x += m_fontLockText.measure(one).x + gap;
    }
}

// Over the background of the HOME, when it is not the wave: one turns into the other.
void CardsHomeActivity::drawIntroOver(nxui::Renderer& ren) {
    const float left = 1.f - buildK(BuildPart::Ground);
    if (left > 0.f && background() != Bg::Waves && !ps3bg::draw(ren, left, true))
        CardsChrome::drawBlueBackground(ren, driftTime(), true, left);
}

} // namespace cards
