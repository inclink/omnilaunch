// HomeAudio: the music of each place of the menu (3.0), as on the Wii U and
// the 3DS. There is one music stream, so the song that goes fades out and the
// one that comes, opened meanwhile on a worker, fades in; the menu's own goes
// on from the second it was left at.
#include "home/HomeAudio.hpp"
#include "core/DebugLog.hpp"
#include "core/PrismaFolder.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>

namespace home {
namespace {
constexpr float kOut = 0.60f, kIn = 0.90f; // seconds
constexpr auto kRest = std::chrono::milliseconds(280); // passing through a tab changes nothing
constexpr auto kPatience = std::chrono::seconds(4);    // for a card that is slow to open the file
} // namespace

void HomeAudio::readPlaces() {
    auto songs = prisma::placeSongs();
    std::lock_guard<std::mutex> lk(m_placesMutex);
    m_places = std::move(songs);
}

void HomeAudio::refreshPlaces(nxui::ThreadPool& pool) {
    if (!started || (m_placesJob.valid() && m_placesJob.wait_for(std::chrono::seconds(0)) != std::future_status::ready))
        return;
    try {
        m_placesJob = pool.submit([this] { readPlaces(); });
    } catch (...) {
        // Pool shutting down: the next start reads it.
    }
}

std::size_t HomeAudio::placeSongCount() const {
    std::lock_guard<std::mutex> lk(m_placesMutex);
    return m_places.size();
}

std::string HomeAudio::placeSong() const {
    std::lock_guard<std::mutex> lk(m_placesMutex);
    if (m_places.empty())
        return {};
    for (const char* name : m_placeNames) {
        if (!name)
            continue;
        std::string key = name;
        for (char& c : key) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (const auto it = m_places.find(key); it != m_places.end())
            return it->second;
    }
    return {};
}

void HomeAudio::leavePlace() {
    m_placePath.clear();
    m_placeWant.clear();
    m_menuList.clear();
    m_menuAt.clear();
    m_menuPos = 0.0;
    audio.setPlaceFade(1.f);
}

void HomeAudio::switchPlace(const std::string& path) {
    if (m_placePath.empty()) {
        m_menuList = audio.tracks();
        m_menuAt = audio.currentTrackPath();
        m_menuPos = audio.trackPositionSeconds();
        if (const double len = audio.trackDurationSeconds(); len > 1.0)
            m_menuPos = std::fmod(m_menuPos, len); // a song that repeats keeps counting
    }
    audio.clearTracks();
    m_placePath = path;
    if (!path.empty()) {
        audio.loadTrack(path);
        audio.playTrack(0);
        if (!audio.isPlaying()) { // not one it can play: as if it were not there
            DebugLog::log("[audio] place song not playable: %s", path.c_str());
            std::lock_guard<std::mutex> lk(m_placesMutex);
            std::erase_if(m_places, [&](const auto& p) { return p.second == path; });
        }
        return;
    }
    int at = 0;
    bool same = false;
    for (std::size_t i = 0; i < m_menuList.size(); ++i) {
        if (!same && m_menuList[i].path == m_menuAt) {
            at = static_cast<int>(i);
            same = true;
        }
        audio.loadTrack(m_menuList[i].path, m_menuList[i].title);
    }
    audio.playTrack(at, same ? m_menuPos : 0.0);
    m_menuList.clear();
}

void HomeAudio::updatePlace(const AppConfig& config, bool mayPlay) {
    const auto now = std::chrono::steady_clock::now();
    const float dt = std::clamp(std::chrono::duration<float>(now - m_placeClock).count(), 0.f, 1.f / 20.f);
    m_placeClock = now;
    if (!mayPlay || queue != Queue::Home || !config.musicEnabled || audio.isPaused())
        return;
    const std::string want = config.cards.placeMusic ? placeSong() : std::string();
    if (want != m_placeWant) {
        m_placeWant = want;
        m_placeWantAt = now;
    }
    if (!m_placeStarted) { // just arrived in the menu: straight into the song of the place
        m_placeStarted = true;
        if (!want.empty()) {
            audio.setPlaceFade(0.f);
            m_placeWantAt = now - kRest;
        }
    }
    float fade = audio.placeFade();
    if (want == m_placePath) {
        if (fade < 1.f)
            audio.setPlaceFade(fade + dt / kIn);
        return;
    }
    if (now - m_placeWantAt < kRest)
        return;
    std::string next = want;
    double from = 0.0;
    if (next.empty()) {
        const bool kept = std::any_of(m_menuList.begin(), m_menuList.end(), [this](const TrackInfo& t) { return t.path == m_menuAt; });
        next = kept ? m_menuAt : m_menuList.empty() ? std::string() : m_menuList.front().path;
        if (kept) from = m_menuPos;
    }
    const bool ready = audio.prepareTrack(next, from);
    if (fade > 0.f) {
        fade = std::max(0.f, fade - dt / kOut);
        audio.setPlaceFade(fade);
    }
    if (fade <= 0.f && (ready || now - m_placeWantAt > kPatience))
        switchPlace(want);
}

} // namespace home
