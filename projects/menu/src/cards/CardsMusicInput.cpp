// The Music app: the controller and the finger (what each button does, the
// lists that follow the finger, the progress and the volume bars).
#include "cards/CardsMusicSheet.hpp"
#include "cards/CardsMusicLayout.hpp"
#include "cards/CardsScenes.hpp"
#include "core/AudioManager.hpp"
#include "core/Config.hpp"
#include "home/HomeAudio.hpp"
#include <nxui/core/I18n.hpp>
#include <algorithm>
#include <cmath>
#include <utility>

namespace cards {

using namespace music;

void CardsMusicSheet::controlAction(int col, home::HomeAudio& service, AppConfig& config) {
    AudioManager& audio = service.audio;
    switch (col) {
    case 0:
        audio.setShuffle(!audio.isShuffle());
        config.customBgmShuffle = audio.isShuffle(); // shared with Classic, saved with the config
        m_toast = nxui::I18n::instance().tr(audio.isShuffle() ? "cards.shuffle_on" : "cards.shuffle_off",
                                            audio.isShuffle() ? "Shuffle on" : "In order");
        m_toastTime = 1.6f;
        break;
    case 1:
        if (service.queue != home::HomeAudio::Queue::Home)
            audio.previousTrack();
        break;
    case 2:
        // OmniLaunch-Mod: this is the player for the owner's own songs. Play
        // starts the selected song (the menu music stops); Stop ends it and
        // the menu music comes back.
        if (service.queue == home::HomeAudio::Queue::Home) {
            const auto& tracks = listTracks(service);
            const bool songRow = m_row >= 0 && m_row < static_cast<int>(tracks.size()) &&
                                 !isAlbumRow(tracks[static_cast<std::size_t>(m_row)]);
            if (tracks.empty()) {
                m_toast = nxui::I18n::instance().tr("cards.music_empty_hint",
                                                    "Copy MP3 files to Prisma HOME/Musica.");
                m_toastTime = 3.f;
            } else if (songRow) {
                playRow(m_row, service, config);
            } else {
                // On an album or artist: the first song of the library.
                const auto rows = homeQueueRows(service);
                if (!rows.empty()) {
                    service.playHomeTrackSoon(rows.front());
                }
            }
        } else if (audio.isPaused()) {
            audio.resume();
        } else {
            service.queue = home::HomeAudio::Queue::User; // finishUserSession restores the menu music
            service.finishUserSession(config, {});
        }
        break;
    case 3:
        if (service.queue != home::HomeAudio::Queue::Home)
            audio.nextTrack();
        break;
    case 4:
        // Off (the list plays once, then the menu music) -> whole list ->
        // this song -> off. Saved with the config, like shuffle.
        if (audio.isRepeat()) {
            audio.setRepeat(false);
            audio.setRepeatAll(false);
        } else if (audio.isRepeatAll()) {
            audio.setRepeatAll(false);
            audio.setRepeat(true);
        } else {
            audio.setRepeatAll(true);
        }
        config.bgmRepeat = audio.isRepeat();
        config.playerRepeatAll = audio.isRepeatAll();
        m_toast = nxui::I18n::instance().tr(audio.isRepeat() ? "cards.repeat_one"
                                            : audio.isRepeatAll() ? "cards.repeat_all" : "cards.repeat_off",
                                            audio.isRepeat() ? "Repeat this song" : audio.isRepeatAll() ? "Repeat the list" : "Repeat off");
        m_toastTime = 1.6f;
        break;
    default:
        break;
    }
    m_scrub = -1.0;
    const int now = playingRow(service);
    if (now >= 0 && !m_listOpen)
        m_row = now;
}

// The button beside "Library": the other background.
void CardsMusicSheet::nextScene() {
    if (!m_cfg)
        return;
    int& now = m_cfg->cards.musicScene;
    now = now == scene::Sunset ? scene::Waves : scene::Sunset;
    m_dirty = true; // saved when the player closes
    sfx(Sfx::ThemeToggle);
    m_toast = sceneName(now);
    m_toastTime = 1.6f;
}

// The progress bar: the song jumps to the chosen second (Ronda 78).
void CardsMusicSheet::finishScrub(home::HomeAudio& service) {
    if (m_scrub < 0.0)
        return;
    const double want = std::max(0.05, m_scrub);
    m_scrub = -1.0;
    if (service.queue == home::HomeAudio::Queue::Home)
        return;
    if (!service.audio.seekTo(want)) {
        // Near the end, or a file that cannot jump: the next song is the end.
        const double len = service.audio.trackDurationSeconds();
        if (len > 0.0 && want >= len - 1.0)
            service.audio.nextTrack();
    }
    sfx(Sfx::Navigate);
}

bool CardsMusicSheet::handleInput(const nxui::Input& in, home::HomeAudio& service, AppConfig& config) {
    using B = nxui::Button;
    if (!m_open || m_closing || m_in < 0.6f)
        return true;
    if (m_trackMenuOpen || m_trackMenuK > 0.02f) {
        if (!m_trackMenuOpen)
            return true;
        const auto& rows = listTracks(service);
        const bool whole = m_row >= 0 && m_row < static_cast<int>(rows.size()) && isAlbumRow(rows[static_cast<std::size_t>(m_row)]);
        const int last = whole ? 0 : 3; // an album or artist can only be sent
        if (in.isDown(B::B)) {
            m_trackMenuOpen = false;
            sfx(Sfx::ModalHide);
        } else if (in.isStep(B::DUp) || in.isStep(B::LStickU)) {
            m_trackAction = std::max(0, m_trackAction - 1);
            sfx(Sfx::Navigate);
        } else if (in.isStep(B::DDown) || in.isStep(B::LStickD)) {
            m_trackAction = std::min(last, m_trackAction + 1);
            sfx(Sfx::Navigate);
        } else if (in.isDown(B::A)) {
            const auto& tracks = listTracks(service);
            const bool validRow = m_row >= 0 && m_row < static_cast<int>(tracks.size());
            const bool albumRow = validRow && isAlbumRow(tracks[static_cast<std::size_t>(m_row)]);
            if (albumRow) {
                if (const auto paths = songsOfGroup(tracks[static_cast<std::size_t>(m_row)]); !paths.empty() && m_onShare)
                    m_onShare(paths);
            } else if (validRow) {
                if (m_trackAction == 0) {
                    toggleFavorite(m_row, service);
                } else if (m_trackAction == 1) {
                    if (m_onShare)
                        m_onShare({tracks[static_cast<std::size_t>(m_row)].path});
                } else if (m_trackAction == 2) {
                    m_multiShareSelection.clear();
                    m_multiShareOpen = true;
                    m_multiShareK = 0.f;
                    sfx(Sfx::ModalShow);
                } else {
                    deleteRow(m_row, service, config);
                }
            }
            m_trackMenuOpen = false;
            return true;
        }
        return true;
    }
    if (m_multiShareOpen || m_multiShareK > 0.02f) {
        if (!m_multiShareOpen)
            return true;
        const auto& tracks = listTracks(service);
        const int songs = static_cast<int>(tracks.size());
        const float x = in.touchX(), y = in.touchY();
        if (in.isDown(B::B)) {
            m_multiShareOpen = false;
            sfx(Sfx::ModalHide);
        } else if (in.isStep(B::DUp) || in.isStep(B::LStickU)) {
            m_row = std::max(0, m_row - 1);
            m_zone = 2;
            m_scrollHeld = false;
        } else if (in.isStep(B::DDown) || in.isStep(B::LStickD)) {
            m_row = std::min(std::max(0, songs - 1), m_row + 1);
            m_zone = 2;
            m_scrollHeld = false;
        } else if (in.isDown(B::A) && m_row >= 0 && m_row < songs &&
                   !isAlbumRow(tracks[static_cast<std::size_t>(m_row)])) {
            const auto& path = tracks[static_cast<std::size_t>(m_row)].path;
            const auto selectedPath = std::find(m_multiShareSelection.begin(), m_multiShareSelection.end(), path);
            const bool selected = selectedPath == m_multiShareSelection.end();
            if (selected) {
                m_multiShareSelection.push_back(path);
            } else {
                m_multiShareSelection.erase(selectedPath);
            }
            sfx(selected ? Sfx::ThemeToggle : Sfx::ToggleOff);
        } else if (in.isDown(B::X)) {
            const auto& paths = m_multiShareSelection;
            if (!paths.empty() && m_onShare) {
                m_onShare(paths);
                m_multiShareOpen = false;
            } else {
                m_toast = nxui::I18n::instance().tr("cards.music_share_choose", "Select at least one song.");
                m_toastTime = 1.8f;
            }
        } else if (in.touchUp()) {
            const int row = hitItem(x, y, m_listScroll, songs, false);
            if (row >= 0 && !isAlbumRow(tracks[static_cast<std::size_t>(row)])) {
                m_row = row;
                const auto& path = tracks[static_cast<std::size_t>(row)].path;
                const auto selectedPath = std::find(m_multiShareSelection.begin(), m_multiShareSelection.end(), path);
                if (selectedPath == m_multiShareSelection.end())
                    m_multiShareSelection.push_back(path);
                else
                    m_multiShareSelection.erase(selectedPath);
            }
        }
        return true;
    }
    if (m_confirmDelete) {
        if (in.isDown(B::B)) {
            m_confirmDelete = false;
            m_toast = nxui::I18n::instance().tr("cards.music_delete_cancelled", "Deletion cancelled.");
            m_toastTime = 1.6f;
            sfx(Sfx::ModalHide);
        } else if (in.isDown(B::A)) {
            deleteRow(m_row, service, config);
        }
        return true;
    }
    if (handleTouch(in, service, config))
        return true;

    // ZL / ZR: previous / next song, from anywhere (OmniLaunch-Mod).
    if (in.isDown(B::ZL) || in.isDown(B::ZR)) {
        controlAction(in.isDown(B::ZL) ? 1 : 3, service, config);
        sfx(Sfx::Navigate);
        return true;
    }
    if (in.isDown(B::Plus)) {
        beginClose();
        return true;
    }

    const bool left = in.isDown(B::DLeft) || in.isDown(B::LStickL);
    const bool right = in.isDown(B::DRight) || in.isDown(B::LStickR);
    const bool up = in.isDown(B::DUp) || in.isDown(B::LStickU);
    const bool down = in.isDown(B::DDown) || in.isDown(B::LStickD);
    const bool heldLeft = in.isHeld(B::DLeft) || in.isHeld(B::LStickL);
    const bool heldRight = in.isHeld(B::DRight) || in.isHeld(B::LStickR);
    const bool heldUp = in.isHeld(B::DUp) || in.isHeld(B::LStickU);
    const bool heldDown = in.isHeld(B::DDown) || in.isHeld(B::LStickD);

    // Held directions repeat (volume sweep, progress, long lists).
    constexpr float kDelay = 0.38f, kRate = 0.07f;
    const int dir = heldLeft == heldRight ? 0 : (heldLeft ? -1 : 1);
    const int vdir = heldUp == heldDown ? 0 : (heldUp ? -1 : 1);
    bool repeatH = false, repeatV = false;
    if (dir != 0 && dir == m_repeatDir && !left && !right) {
        m_repeatTimer -= 1.f / 60.f;
        if (m_repeatTimer <= 0.f) { m_repeatTimer = kRate; repeatH = true; }
    } else if (vdir != 0 && vdir * 2 == m_repeatDir && !up && !down) {
        m_repeatTimer -= 1.f / 60.f;
        if (m_repeatTimer <= 0.f) { m_repeatTimer = kRate; repeatV = true; }
    }
    if (left || right) { m_repeatDir = left ? -1 : 1; m_repeatTimer = kDelay; }
    else if (up || down) { m_repeatDir = up ? -2 : 2; m_repeatTimer = kDelay; }
    else if (dir == 0 && vdir == 0) m_repeatDir = 0;

    const bool local = service.queue != home::HomeAudio::Queue::Home;
    auto openLibrary = [&]() {
        // The library opens on the tab it was left on (Albums the first time).
        m_listOpen = true;
        m_zone = 2;
        const int now = playingRow(service);
        if (now >= 0) m_row = now;
        m_listScroll = kScrollSnap;
        m_scrollHeld = false;
        m_hlValid = false;
        m_flingV = 0.f;
        sfx(Sfx::ModalShow);
    };
    auto backToPlayer = [&]() {
        m_listOpen = false;
        m_zone = 0;
        m_col = 2;
        m_flingV = 0.f;
        sfx(Sfx::ModalHide);
    };

    if (m_listOpen) {
        // The library: B steps out of an album or artist, then back to the player.
        if (in.isDown(B::B)) {
            if ((m_list == List::Albums || m_list == List::Artists) && !m_album.empty()) {
                const std::string was = m_album;
                m_album.clear();
                const auto& groups = listTracks(service);
                m_row = 0;
                for (std::size_t i = 0; i < groups.size(); ++i)
                    if (groups[i].title == was) m_row = static_cast<int>(i);
                m_listScroll = kScrollSnap;
                m_scrollHeld = false;
                m_zone = 2;
                startSwap(-1);
                sfx(Sfx::ModalHide);
            } else {
                // Back to the player, on the button that opened the library.
                m_listOpen = false;
                m_zone = 3;
                m_col = 0;
                m_flingV = 0.f;
                sfx(Sfx::ModalHide);
            }
            return true;
        }
        if (in.isDown(B::L) || in.isDown(B::R)) {
            const int n = (static_cast<int>(m_list) + (in.isDown(B::L) ? kLists - 1 : 1)) % kLists;
            setList(static_cast<List>(n));
            m_zone = 2;
            sfx(Sfx::PageChange);
            return true;
        }
        const auto& tracks = listTracks(service);
        const int songs = static_cast<int>(tracks.size());
        if (m_zone == 5) {
            // The bar at the bottom: the song (back to the player), previous,
            // play / pause, next.
            if (left && m_col > 0) { --m_col; sfx(Sfx::Navigate); }
            else if (right && m_col < 3) { ++m_col; sfx(Sfx::Navigate); }
            else if (up && songs > 0) { m_zone = 2; m_scrollHeld = false; sfx(Sfx::Navigate); }
            if (in.isDown(B::A)) {
                if (m_col == 0) backToPlayer();
                else controlAction(m_col, service, config); // 1 previous, 2 play / pause, 3 next
            }
            if (in.isDown(B::X)) controlAction(2, service, config);
            return true;
        }
        m_zone = 2;
        const bool grid = gridShown();
        const int stepV = (up || (repeatV && vdir < 0)) ? -1 : (down || (repeatV && vdir > 0)) ? 1 : 0;
        const int stepH = grid ? ((left || (repeatH && dir < 0)) ? -1 : (right || (repeatH && dir > 0)) ? 1 : 0) : 0;
        if (stepV != 0 || stepH != 0) { m_scrollHeld = false; m_flingV = 0.f; } // the list follows the chosen row again
        const int was = m_row;
        if (grid) {
            if (stepH < 0 && m_row % kCols > 0) --m_row;
            else if (stepH > 0 && m_row % kCols < kCols - 1 && m_row + 1 < songs) ++m_row;
            if (stepV < 0 && m_row >= kCols) m_row -= kCols;
            else if (stepV > 0) {
                if (m_row + kCols < songs) m_row += kCols;
                else if (m_row / kCols < (songs - 1) / kCols) m_row = songs - 1; // the last, shorter row
                else if (down) { m_zone = 5; m_col = 2; }
            }
        } else {
            if (stepV < 0 && m_row > 0) --m_row;
            else if (stepV > 0 && m_row + 1 < songs) ++m_row;
            else if (down && (m_row + 1 >= songs)) { m_zone = 5; m_col = 2; }
        }
        if (m_row != was || m_zone == 5) sfx(Sfx::Navigate);
        if (m_zone == 5) return true;
        if (in.isDown(B::A) && m_row >= 0 && m_row < songs)
            playRow(m_row, service, config);
        const bool albumRow = m_row >= 0 && m_row < songs && isAlbumRow(tracks[static_cast<std::size_t>(m_row)]);
        if (songs > 0 && in.isDown(B::Y)) {
            m_trackAction = 0;
            m_trackMenuOpen = true;
            sfx(Sfx::ModalShow);
            return true;
        }
        if (!albumRow && songs > 0) {
            if (in.isDown(B::X)) toggleFavorite(m_row, service);
            if (in.isDown(B::Minus)) deleteRow(m_row, service, config);
        }
        return true;
    }

    if (in.isDown(B::B)) {
        beginClose();
        return true;
    }
    const bool canHeart = local && !service.audio.currentTrackPath().empty();
    if (m_zone == 6) {
        // The heart, at the end of the title.
        if (!canHeart || down) m_zone = (local && service.audio.trackDurationSeconds() > 0.0) ? 4 : 0;
        if (in.isDown(B::A) && canHeart) toggleFavoritePath(service.audio.currentTrackPath());
        if (in.isDown(B::X)) controlAction(2, service, config);
    } else if (m_zone == 4) {
        // The progress bar: left / right choose the second; the song jumps
        // there once the stick rests (or at once with A).
        const double length = local ? service.audio.trackDurationSeconds() : 0.0;
        if (down || length <= 0.0) {
            finishScrub(service);
            m_zone = 0;
        } else if (up && canHeart) {
            finishScrub(service);
            m_zone = 6;
        }
        const int st = (left || (repeatH && dir < 0)) ? -1 : (right || (repeatH && dir > 0)) ? 1 : 0;
        if (st != 0 && length > 0.0 && m_zone == 4) {
            if (m_scrub < 0.0) m_scrub = service.audio.trackPositionSeconds();
            m_scrub = std::clamp(m_scrub + 5.0 * st, 0.0, length);
            m_scrubIdle = 0.f;
        }
        if (in.isDown(B::A)) finishScrub(service);
        if (in.isDown(B::X)) controlAction(2, service, config);
    } else if (m_zone == 0) {
        if (left && m_col > 0) --m_col;
        else if (right && m_col < 4) ++m_col;
        else if (down) m_zone = 1;
        else if (up && local && service.audio.trackDurationSeconds() > 0.0) m_zone = 4;
        else if (up && canHeart) m_zone = 6;
        if (in.isDown(B::A)) controlAction(m_col, service, config);
        if (in.isDown(B::X)) controlAction(2, service, config);
    } else if (m_zone == 1) {
        if (up) m_zone = 0;
        else if (down) { m_zone = 3; m_col = 0; }
        const int step = (left || (repeatH && dir < 0)) ? -1 : (right || (repeatH && dir > 0)) ? 1 : 0;
        if (step != 0 && m_zone == 1) {
            // The player's own volume (the menu music keeps its own).
            const float v = std::clamp(config.playerVolume + 0.05f * static_cast<float>(step), 0.f, 1.f);
            config.playerVolume = v;
            m_dirty = true;
            if (service.queue != home::HomeAudio::Queue::Home)
                service.audio.setVolume(v);
        }
        if (in.isDown(B::X)) controlAction(2, service, config);
    } else {
        // Bottom left: the library, and the background beside it.
        m_zone = 3;
        m_col = std::clamp(m_col, 0, 1);
        if (up) { m_zone = 1; m_col = 2; }
        else if (left && m_col > 0) { m_col = 0; sfx(Sfx::Navigate); }
        else if (right && m_col < 1) { m_col = 1; sfx(Sfx::Navigate); }
        else if (in.isDown(B::A)) {
            if (m_col == 0) openLibrary();
            else nextScene();
        }
        if (in.isDown(B::X)) controlAction(2, service, config);
    }
    return true;
}

// Touch: drag the progress or the volume, tap a control, a tab, a song or a
// tile; drag the list to scroll it. Ronda 79: the list follows the finger
// past its ends with resistance and springs back, and a flick keeps it going.
bool CardsMusicSheet::handleTouch(const nxui::Input& in, home::HomeAudio& service, AppConfig& config) {
    const float x = in.touchX(), y = in.touchY();
    const Player p = playerAt(1.f);
    const bool list = m_listOpen;
    const bool local = service.queue != home::HomeAudio::Queue::Home;
    const double length = local ? service.audio.trackDurationSeconds() : 0.0;
    if (in.touchDown()) {
        m_touchY0 = y;
        m_touchScroll0 = m_listScroll <= kScrollSnap * 0.5f ? 0.f : m_listScroll;
        m_touchDragged = false;
        m_touching = true;
        m_flingV = 0.f; // a finger on a moving list stops it, as on a phone
        m_touchV = 0.f;
        m_lastTouchY = y;
        m_lastTouchX = x;
        m_lastTouchT = m_time;
        m_volDrag = !list && x >= p.volume.x - 14.f && x <= p.volume.right() + 14.f && std::abs(y - p.volume.y - 3.f) < 24.f;
        m_artHeld = !list && p.art.contains(x, y);
        m_artMoved = false;
        m_artFromX = x;
        m_scrubDrag = !list && length > 0.0 && x >= p.progress.x - 10.f && x <= p.progress.right() + 10.f &&
                      std::abs(y - p.progress.y - 3.f) < 24.f;
    }
    if (in.isTouching()) {
        if (m_volDrag) {
            m_zone = 1;
            const float v = std::clamp((x - p.volume.x) / p.volume.width, 0.f, 1.f);
            config.playerVolume = v;
            m_dirty = true;
            if (service.queue != home::HomeAudio::Queue::Home)
                service.audio.setVolume(v);
            return true;
        }
        if (m_scrubDrag) {
            m_zone = 4;
            m_scrub = std::clamp(static_cast<double>((x - p.progress.x) / p.progress.width), 0.0, 1.0) * length;
            m_scrubIdle = 0.f;
            return true;
        }
        if (m_artHeld) {
            const float dx = x - m_artFromX;
            if (!m_artMoved && std::abs(dx) > 12.f) {
                m_artMoved = true;
                m_artFromX = x - m_artX / (local ? 0.9f : 0.25f); // no jump when it starts
            }
            if (m_artMoved) // with a song of yours it goes with the finger; without one it resists
                m_artX = (x - m_artFromX) * (local ? 0.9f : 0.25f);
            const float dtT = m_time - m_lastTouchT;
            if (dtT > 0.f) {
                m_touchV = m_touchV * 0.4f + (x - m_lastTouchX) / dtT * 0.6f;
                m_lastTouchX = x;
                m_lastTouchT = m_time;
            }
            return true;
        }
        if (list && m_touchY0 >= kListTop - 10.f && m_touchY0 <= kListBottom &&
            (m_touchDragged || std::abs(y - m_touchY0) > 10.f)) {
            if (!m_touchDragged) {
                m_touchDragged = true;
                m_touchY0 = y; // no jump when the drag starts
                m_touchScroll0 = m_listScroll <= kScrollSnap * 0.5f ? 0.f : m_listScroll;
            }
            const int count = static_cast<int>(listTracks(service).size());
            const float top = maxScrollFor(count, gridShown());
            float raw = m_touchScroll0 - (y - m_touchY0);
            // Past either end it moves at a third of the finger's speed.
            if (raw < 0.f) raw *= 0.35f;
            else if (raw > top) raw = top + (raw - top) * 0.35f;
            m_listScroll = raw;
            m_scrollHeld = true;
            const float dtT = m_time - m_lastTouchT;
            if (dtT > 0.f) {
                const float v = -(y - m_lastTouchY) / dtT;
                m_touchV = m_touchV * 0.4f + v * 0.6f;
                m_lastTouchY = y;
                m_lastTouchT = m_time;
            }
        }
        return true;
    }
    if (!in.touchUp())
        return false;
    m_touching = false;
    if (std::exchange(m_artHeld, false) && m_artMoved) {
        m_artMoved = false;
        // Far enough, or quick: to the left the next song, to the right the one before.
        const float v = m_time - m_lastTouchT < 0.1f ? m_touchV : 0.f;
        const bool enough = std::abs(m_artX) > p.art.width * 0.26f || (std::abs(v) > 520.f && std::abs(m_artX) > 18.f && v * m_artX > 0.f);
        if (local && enough) {
            m_artAsk = m_artX < 0.f ? -1 : 1;
            m_artAskAt = m_time;
            controlAction(m_artAsk < 0 ? 3 : 1, service, config);
            sfx(Sfx::Navigate);
        }
        return true;
    }
    if (m_scrubDrag) {
        m_scrubDrag = false;
        finishScrub(service);
        return true;
    }
    if (m_volDrag) {
        m_volDrag = false;
        return true;
    }
    if (m_touchDragged) {
        m_touchDragged = false;
        // A finger still for a moment before letting go leaves the list where it is.
        m_flingV = m_time - m_lastTouchT < 0.1f ? std::clamp(m_touchV, -4200.f, 4200.f) : 0.f;
        if (std::abs(m_flingV) < 120.f) m_flingV = 0.f;
        return true;
    }
    if (list) {
        for (int i = 0; i < kLists; ++i) {
            if (tabRect(i, 0.f).expanded(4.f).contains(x, y)) {
                if (static_cast<List>(i) != m_list) {
                    sfx(Sfx::PageChange);
                    setList(static_cast<List>(i)); // starts at its first row
                }
                m_zone = 2;
                return true;
            }
        }
        if (kBar.expanded(6.f).contains(x, y)) {
            for (int c = 1; c <= 3; ++c)
                if (std::hypot(x - barButton(c).x, y - barButton(c).y) < 30.f) {
                    m_zone = 5;
                    m_col = c;
                    controlAction(c, service, config);
                    return true;
                }
            m_listOpen = false; // the song: back to the player
            m_zone = 0;
            m_col = 2;
            m_flingV = 0.f;
            sfx(Sfx::ModalHide);
            return true;
        }
        const int count = static_cast<int>(listTracks(service).size());
        const int row = hitItem(x, y, m_listScroll, count, gridShown());
        if (row >= 0) {
            m_zone = 2;
            m_row = row;
            m_scrollHeld = true; // a tap does not move the list
            playRow(row, service, config);
        }
        return true;
    }
    if (kLookButton.expanded(6.f).contains(x, y)) {
        m_zone = 3;
        m_col = 1;
        nextScene();
        return true;
    }
    if (kLibButton.expanded(6.f).contains(x, y)) {
        m_zone = 3;
        m_col = 0;
        m_listOpen = true;
        m_zone = 2;
        const int now = playingRow(service);
        if (now >= 0) m_row = now;
        m_listScroll = kScrollSnap;
        m_scrollHeld = false;
        m_hlValid = false;
        sfx(Sfx::ModalShow);
        return true;
    }
    if (local && !service.audio.currentTrackPath().empty() && std::hypot(x - p.heart().x, y - p.heart().y) < 30.f) {
        m_zone = 6;
        toggleFavoritePath(service.audio.currentTrackPath());
        return true;
    }
    for (int i = 0; i < 5; ++i) {
        if (std::hypot(x - p.controlX(i), y - p.controlsY) < p.controlR(i) + 6.f) {
            m_zone = 0;
            m_col = i;
            controlAction(i, service, config);
            return true;
        }
    }
    if (p.art.contains(x, y)) {
        controlAction(2, service, config); // tap the cover: play / pause
        return true;
    }
    return true;
}

} // namespace cards
