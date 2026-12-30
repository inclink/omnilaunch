// CardsHomeActivity: a small surprise (4.7). Seven presses on the version of
// Prisma HOME in Settings › System › About: the light of its prism opens in
// colours, bits of it rain down, and it says who made it. Any button closes it.

#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsMotion.hpp"
#include <nxui/core/I18n.hpp>
#include <nxui/core/Renderer.hpp>
#include <algorithm>
#include <cmath>

namespace cards {

namespace {
constexpr int kKnocks = 7;
constexpr float kPi = 3.14159265f;
const nxui::Color kLight[7] = {{1.f, 0.36f, 0.42f, 1.f}, {1.f, 0.62f, 0.28f, 1.f}, {1.f, 0.86f, 0.36f, 1.f}, {0.36f, 0.90f, 0.55f, 1.f},
                               {0.36f, 0.80f, 1.f, 1.f}, {0.42f, 0.56f, 1.f, 1.f}, {0.76f, 0.58f, 1.f, 1.f}};
/// A number of its own for each bit, always the same: 0 to 1.
float dice(int i, int what) {
    const float v = std::sin(static_cast<float>(i) * 12.9898f + static_cast<float>(what) * 78.233f) * 43758.547f;
    return v - std::floor(v);
}
} // namespace

void CardsHomeActivity::knockEgg() {
    m_egg.knocks = m_time - m_egg.knockedAt < 1.2f ? m_egg.knocks + 1 : 1;
    m_egg.knockedAt = m_time;
    if (m_egg.knocks < kKnocks)
        return;
    m_egg.knocks = 0;
    m_egg.open = true;
    m_egg.at = m_time;
    m_waitRelease = true;
    m_audio.playSfx(Sfx::ConfirmPositive);
}

void CardsHomeActivity::handleEggInput(nxui::Input& in) {
    if (m_time - m_egg.at < 0.8f) // the press that opened it, and its echo
        return;
    using B = nxui::Button;
    if (in.isDown(B::A) || in.isDown(B::B) || in.isDown(B::X) || in.isDown(B::Y) || in.isDown(B::Plus) || in.touchUp()) {
        m_egg.open = false;
        m_waitRelease = true;
        m_audio.playSfx(Sfx::ModalHide);
    }
}

void CardsHomeActivity::drawEgg(nxui::Renderer& ren) {
    auto& e = m_egg;
    const float a = motion::step(e.in, e.open);
    if (a <= 0.f)
        return;
    const float t = m_time - e.at;
    const nxui::Vec2 heart{640.f, 288.f};
    ren.drawRect({0.f, 0.f, 1280.f, 720.f}, {0.02f, 0.03f, 0.08f, 0.94f * a});
    // The rays come out one after another and turn slowly; each fades to nothing at its end.
    nxui::Vec2 points[14 * 3];
    nxui::Color inks[14 * 3];
    for (int i = 0; i < 14; ++i) {
        const float out = std::clamp((t - 0.25f - 0.05f * static_cast<float>(i)) / 0.7f, 0.f, 1.f);
        const float k = 1.f - std::pow(1.f - out, 3.f), angle = 2.f * kPi * static_cast<float>(i) / 14.f + t * 0.10f;
        const float far = 900.f * k, half = 0.10f + 0.03f * std::sin(t * 1.3f + static_cast<float>(i));
        points[i * 3] = heart;
        points[i * 3 + 1] = {heart.x + std::cos(angle - half) * far, heart.y + std::sin(angle - half) * far};
        points[i * 3 + 2] = {heart.x + std::cos(angle + half) * far, heart.y + std::sin(angle + half) * far};
        inks[i * 3] = kLight[i % 7].withAlpha(0.42f * k * a);
        inks[i * 3 + 1] = inks[i * 3 + 2] = kLight[i % 7].withAlpha(0.f);
    }
    ren.drawMesh(points, inks, 14 * 3);
    // Bits of light: thrown up from the prism, then they float down.
    for (int i = 0; i < 90; ++i) {
        const float born = 0.35f + dice(i, 1) * 0.5f, life = t - born;
        if (life < 0.f)
            continue;
        const float angle = -kPi * (0.08f + 0.84f * dice(i, 2)), speed = 260.f + 420.f * dice(i, 3), drag = 1.f - std::exp(-1.7f * life);
        const float x = heart.x + std::cos(angle) * speed * drag + std::sin(life * 2.2f + 6.f * dice(i, 4)) * 16.f;
        const float y = heart.y + std::sin(angle) * speed * 0.8f * drag + 74.f * life + 14.f * life * life;
        if (y > 740.f)
            continue;
        const float turn = std::fabs(std::cos(life * (2.f + 3.f * dice(i, 5)) + 6.f * dice(i, 6))), size = 7.f + 7.f * dice(i, 7);
        const float w = size * (0.25f + 0.75f * turn);
        ren.drawRoundedRect({x - w * 0.5f, y - size * 0.35f, w, size * 0.7f}, kLight[i % 7].withAlpha((0.55f + 0.45f * turn) * a), 2.5f);
    }
    nxui::Rect mark{heart.x - 74.f, heart.y - 74.f, 148.f, 148.f};
    motion::jelly(mark, t / 0.9f, 0.55f);
    ren.drawCircle(heart, mark.width * 0.62f, {0.07f, 0.10f, 0.22f, 0.92f * a}, 48);
    m_chrome.icon(ren, "prisma", heart.x, heart.y, mark.width * 0.74f, CardsChrome::kWhite.withAlpha(a));
    const auto line = [&](nxui::Font& f, const std::string& s, float y, float from, const nxui::Color& c) {
        const float k = std::clamp((t - from) / 0.45f, 0.f, 1.f), soft = 1.f - (1.f - k) * (1.f - k);
        m_chrome.textMid(ren, f, s, 640.f - f.measure(s).x * 0.5f, y + 14.f * (1.f - soft), c.withAlpha(c.a * soft * a));
    };
    auto& i18n = nxui::I18n::instance();
    line(m_chrome.titleFont(), "Prisma HOME", 478.f, 0.7f, CardsChrome::kWhite);
    line(m_chrome.labelFont(), i18n.tr("cards.about_by", "Made by") + " Mart\u00EDn Armenta", 526.f, 0.9f, CardsChrome::kWhite.withAlpha(0.92f));
    line(m_chrome.smallFont(), "x_X-Luther_X_x", 562.f, 1.05f, CardsChrome::accent(1.f));
    line(m_chrome.smallFont(), i18n.tr("cards.egg_thanks", "Thank you for using it"), 622.f, 1.5f, CardsChrome::kWhite.withAlpha(0.6f));
}

} // namespace cards
