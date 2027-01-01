#include "AudioManager.hpp"
#include "core/DebugLog.hpp"
#include "core/AudioQueuePrune.hpp"
#include "core/Mp3Seek.hpp"
#include <SDL2/SDL.h>
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <filesystem>
#include <random>

namespace {
constexpr int kFft = 1024, kRate = 44100, kSlices = 4;

void fft(std::vector<std::complex<float>>& a) {
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        const float ang = -2.f * 3.14159265f / static_cast<float>(len);
        const std::complex<float> step(std::cos(ang), std::sin(ang));
        for (size_t i = 0; i < n; i += len) {
            std::complex<float> w(1.f, 0.f);
            for (size_t k = 0; k < len / 2; ++k) {
                const std::complex<float> u = a[i + k], v = a[i + k + len / 2] * w;
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
                w *= step;
            }
        }
    }
}
// An MP3's length from its header: the Xing/Info frame count when present,
// otherwise the audio size at the first frame's bit rate. 0 when unknown
// (not an MP3, or no frame in the first bytes). Adapted from HomeNX
// projects/cards/src/Audio.cpp mp3Seconds @ 0448cd4 (GPL-3.0, ad3333m).
double mp3Seconds(const std::string& path) {
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return 0.0;
    std::fseek(f, 0, SEEK_END);
    const long fileSize = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    std::vector<unsigned char> b(16 * 1024);
    b.resize(std::fread(b.data(), 1, b.size(), f));
    std::size_t at = 0;
    if (b.size() > 10 && b[0] == 'I' && b[1] == 'D' && b[2] == '3')
        at = 10 + ((static_cast<std::size_t>(b[6] & 0x7F) << 21) | ((b[7] & 0x7F) << 14) | ((b[8] & 0x7F) << 7) | (b[9] & 0x7F));
    const long audioStart = static_cast<long>(at);
    if (at >= b.size()) { // a large tag (cover art): read on from after it
        std::fseek(f, static_cast<long>(at), SEEK_SET);
        b.assign(4096, 0);
        b.resize(std::fread(b.data(), 1, b.size(), f));
        at = 0;
    }
    std::fclose(f);
    for (; at + 4 < b.size(); ++at)
        if (b[at] == 0xFF && (b[at + 1] & 0xE0) == 0xE0) break;
    if (at + 4 >= b.size()) return 0.0;
    const int version = (b[at + 1] >> 3) & 3; // 3 MPEG-1, 2 MPEG-2, 0 MPEG-2.5
    const int layer = (b[at + 1] >> 1) & 3;   // 1 = Layer III
    const int rateIndex = (b[at + 2] >> 4) & 15, freqIndex = (b[at + 2] >> 2) & 3;
    const bool mono = ((b[at + 3] >> 6) & 3) == 3;
    if (layer != 1 || version == 1 || rateIndex == 0 || rateIndex == 15 || freqIndex == 3) return 0.0;
    static const int kRates1[] = {0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320};
    static const int kRates2[] = {0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160};
    static const int kFreqs[] = {44100, 48000, 32000};
    const bool mpeg1 = version == 3;
    const int kbps = (mpeg1 ? kRates1 : kRates2)[rateIndex];
    const int freq = kFreqs[freqIndex] >> (mpeg1 ? 0 : version == 2 ? 1 : 2);
    const int samples = mpeg1 ? 1152 : 576;
    const std::size_t side = mpeg1 ? (mono ? 17 : 32) : (mono ? 9 : 17);
    const std::size_t x = at + 4 + side;
    if (x + 12 <= b.size()
        && (std::equal(b.begin() + x, b.begin() + x + 4, "Xing") || std::equal(b.begin() + x, b.begin() + x + 4, "Info"))
        && (b[x + 7] & 1)) {
        const unsigned frames = (static_cast<unsigned>(b[x + 8]) << 24) | (b[x + 9] << 16) | (b[x + 10] << 8) | b[x + 11];
        return static_cast<double>(frames) * samples / freq;
    }
    if (fileSize <= audioStart) return 0.0;
    return static_cast<double>(fileSize - audioStart) * 8.0 / (kbps * 1000.0);
}
#ifndef PRISMA_SONG_IN_MEMORY // tools/places_test makes it tiny, to hear the other way
#define PRISMA_SONG_IN_MEMORY (16 * 1024 * 1024)
#endif
constexpr long kMostInMemory = PRISMA_SONG_IN_MEMORY; // of a song; a bigger one is read from the card
constexpr std::size_t kCardPiece = 256 * 1024;        // and this much of it at a time

// A long song's bytes, looked at without reading them all (mp3::startOf).
class CardBytes {
public:
    explicit CardBytes(std::FILE* f) : m_f(f), m_piece(32 * 1024) {
        std::fseek(f, 0, SEEK_END);
        const long n = std::ftell(f);
        m_size = n > 0 ? static_cast<std::size_t>(n) : 0;
    }
    std::size_t size() const { return m_size; }
    unsigned char operator[](std::size_t i) const {
        if (i < m_at || i >= m_at + m_got) {
            m_at = i - i % m_piece.size();
            std::fseek(m_f, static_cast<long>(m_at), SEEK_SET);
            m_got = std::fread(m_piece.data(), 1, m_piece.size(), m_f);
            if (i >= m_at + m_got) return 0;
        }
        return m_piece[i - m_at];
    }

private:
    std::FILE* m_f;
    std::size_t m_size = 0;
    mutable std::vector<unsigned char> m_piece;
    mutable std::size_t m_at = 0, m_got = 0;
};

// The file from one of its bytes on, for the mixer: as if it began there.
struct CardSong {
    std::FILE* file = nullptr;
    Sint64 base = 0, size = 0;
    std::vector<char> piece;
};
CardSong* cardSong(SDL_RWops* rw) { return static_cast<CardSong*>(rw->hidden.unknown.data1); }
Sint64 SDLCALL cardSize(SDL_RWops* rw) { return cardSong(rw)->size; }
Sint64 SDLCALL cardSeek(SDL_RWops* rw, Sint64 to, int whence) {
    CardSong* s = cardSong(rw);
    if (whence == RW_SEEK_CUR) to += std::ftell(s->file) - s->base;
    else if (whence == RW_SEEK_END) to += s->size;
    to = std::clamp<Sint64>(to, 0, s->size);
    return std::fseek(s->file, static_cast<long>(s->base + to), SEEK_SET) == 0 ? to : -1;
}
size_t SDLCALL cardRead(SDL_RWops* rw, void* to, size_t size, size_t n) { return std::fread(to, size, n, cardSong(rw)->file); }
size_t SDLCALL cardWrite(SDL_RWops*, const void*, size_t, size_t) { return 0; }
int SDLCALL cardClose(SDL_RWops* rw) {
    CardSong* s = cardSong(rw);
    std::fclose(s->file); // before its piece goes
    delete s;
    SDL_FreeRW(rw);
    return 0;
}

bool isMp3(const std::string& path) {
    if (path.size() < 4) return false;
    std::string e = path.substr(path.size() - 4);
    for (char& c : e) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return e == ".mp3";
}

std::shared_ptr<const std::vector<unsigned char>> readSong(const std::string& path) {
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return {};
    std::shared_ptr<std::vector<unsigned char>> out;
    std::fseek(f, 0, SEEK_END);
    if (const long size = std::ftell(f); size > 0 && size <= kMostInMemory) {
        std::fseek(f, 0, SEEK_SET);
        try {
            out = std::make_shared<std::vector<unsigned char>>(static_cast<std::size_t>(size));
        } catch (...) {
            out.reset(); // no room: from the card
        }
        if (out && std::fread(out->data(), 1, out->size(), f) != out->size()) out.reset();
    }
    std::fclose(f);
    return out;
}
} // namespace

// `from`: the second to start at, and on return the one it does (0 when the bytes do not say where that is).
Mix_Music* AudioManager::openBytes(const Bytes& bytes, double& from) {
    const std::size_t at = from > 0.0 ? mp3::startOf(*bytes, from) : 0;
    if (at == 0) from = 0.0;
    SDL_RWops* rw = SDL_RWFromConstMem(bytes->data() + at, static_cast<int>(bytes->size() - at));
    if (!rw) return nullptr;
    return at > 0 ? Mix_LoadMUSType_RW(rw, MUS_MP3, 1) : Mix_LoadMUS_RW(rw, 1);
}

// The same for a song too long for the memory. The menu's own song is often one
// (an hour of it), and the mixer took its time to jump, reading the card.
Mix_Music* AudioManager::openCard(const std::string& path, double& from) {
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return nullptr;
    auto song = std::make_unique<CardSong>();
    song->file = f;
    song->piece.resize(kCardPiece);
    std::setvbuf(f, song->piece.data(), _IOFBF, song->piece.size());
    {
        const CardBytes bytes(f);
        const std::size_t at = from > 0.0 ? mp3::startOf(bytes, from) : 0;
        if (at == 0) from = 0.0;
        song->base = static_cast<Sint64>(at);
        song->size = static_cast<Sint64>(bytes.size() - at);
    }
    SDL_RWops* rw = std::fseek(f, static_cast<long>(song->base), SEEK_SET) == 0 ? SDL_AllocRW() : nullptr;
    if (!rw) {
        std::fclose(f);
        return nullptr;
    }
    rw->type = SDL_RWOPS_UNKNOWN;
    rw->size = cardSize;
    rw->seek = cardSeek;
    rw->read = cardRead;
    rw->write = cardWrite;
    rw->close = cardClose;
    rw->hidden.unknown.data1 = song.release();
    return from > 0.0 ? Mix_LoadMUSType_RW(rw, MUS_MP3, 1) : Mix_LoadMUS_RW(rw, 1);
}

AudioManager::Preloaded AudioManager::openSong(const std::string& path, double from) {
    Preloaded p;
    p.path = path;
    p.asked = from;
    p.seconds = mp3Seconds(path);
    if ((p.bytes = readSong(path))) {
        p.from = isMp3(path) ? from : 0.0;
        p.music = openBytes(p.bytes, p.from);
        if (!p.music && p.from > 0.0) {
            p.from = 0.0;
            p.music = openBytes(p.bytes, p.from);
        }
    }
    if (!p.music && isMp3(path)) { // too long, or no room
        p.bytes.reset();
        p.from = from;
        p.music = openCard(path, p.from);
        if (!p.music && p.from > 0.0) {
            p.from = 0.0;
            p.music = openCard(path, p.from);
        }
        DebugLog::log("[audio] read from the card: '%s' from %.1f s, asked %.1f, opened=%d", path.c_str(), p.from, from, p.music ? 1 : 0);
    }
    if (!p.music) { // or only known by its name
        p.bytes.reset();
        p.from = 0.0;
        p.music = Mix_LoadMUS(path.c_str());
    }
    return p;
}

void AudioManager::freeActive() {
    if (m_activeMusic) Mix_FreeMusic(m_activeMusic);
    m_activeMusic = nullptr;
    m_activeMusicPath.clear();
    m_activeBytes.reset();
    m_activeFrom = 0.0;
}

AudioManager::~AudioManager() { shutdown(); }

bool AudioManager::initialize() {
    if (m_initialized) return true; // Shared across frontend Activities.

    // main() already initializes audio. Do not acquire a second subsystem ref
    // when reusing the process mixer across Activities.
    if (!(SDL_WasInit(SDL_INIT_AUDIO) & SDL_INIT_AUDIO) &&
        SDL_InitSubSystem(SDL_INIT_AUDIO) < 0) {
        std::fprintf(stderr, "[Audio] SDL_Init(AUDIO) failed: %s\n", SDL_GetError());
        return false;
    }
    if (Mix_OpenAudio(44100, MIX_DEFAULT_FORMAT, 2, 4096) < 0) {
        std::fprintf(stderr, "[Audio] Mix_OpenAudio failed: %s\n", Mix_GetError());
        return false;
    }
    Mix_AllocateChannels(8);
    Mix_ReserveChannels(2); // 0: the notice sound, 1: a tab's start sound; never taken by an effect
    Mix_SetPostMix(postMixCallback, this);
    m_initialized = true;
    setVolume(m_volume);
    return true;
}

void AudioManager::shutdown() {
    if (!m_initialized) return;

    Mix_SetPostMix(nullptr, nullptr);
    Mix_HookMusicFinished(nullptr);
    s_instance.store(nullptr);
    dropPreload();
    Mix_HaltMusic();
    Mix_HaltChannel(-1);
    {
        std::lock_guard<std::mutex> lk(m_noticeMutex);
        if (m_notice) Mix_FreeChunk(m_notice);
        m_notice = nullptr;
        for (auto& chunk : m_cart) {
            if (chunk) Mix_FreeChunk(chunk);
            chunk = nullptr;
        }
        if (m_start) Mix_FreeChunk(m_start);
        m_start = nullptr;
        if (m_boot) Mix_FreeChunk(m_boot);
        m_boot = nullptr;
    }
    Mix_CloseAudio();
    m_initialized = false;
    m_playing.store(false);
    m_paused.store(false);
    m_trackFinished.store(false);

    freeActive();
    m_tracks.clear();
    m_shuffleOrder.clear();
    m_current = -1;
    m_shufflePos = 0;

    for (auto& [id, chunk] : m_sfx) Mix_FreeChunk(chunk);
    m_sfx.clear();
}

void AudioManager::postMixCallback(void* udata, Uint8* stream, int len) {
    auto* self = static_cast<AudioManager*>(udata);
    if (!self || len <= 0)
        return;
    {
        std::lock_guard<std::mutex> lk(self->m_externalMutex);
        if (self->m_external)
            self->m_external(reinterpret_cast<Sint16*>(stream), len / 4); // 16-bit stereo
    }
    if (!self->m_vizWanted.load(std::memory_order_relaxed)) {
        if (self->m_vizCount != 0) {
            std::lock_guard<std::mutex> lk(self->m_vizMutex);
            self->m_vizCount = 0; // stale bars must not come back when it is shown again
        }
        return;
    }

    static std::vector<std::complex<float>> buf(kFft);
    static std::vector<float> window;
    static std::array<int, kBands + 1> edges{};
    if (window.empty()) {
        window.resize(kFft);
        for (int i = 0; i < kFft; ++i)
            window[i] = 0.5f - 0.5f * std::cos(2.f * 3.14159265f * i / (kFft - 1));
        for (int b = 0; b <= kBands; ++b) {
            const float hz = 50.f * std::pow(16000.f / 50.f, static_cast<float>(b) / kBands);
            edges[b] = std::max(b == 0 ? 1 : edges[b - 1] + 1, static_cast<int>(hz * kFft / kRate));
        }
    }
    const auto* s = reinterpret_cast<const Sint16*>(stream);
    const int frames = len / 4; // 16-bit stereo: 4 bytes per frame
    std::array<std::array<float, kBands>, kSlices> out{};
    int n = 0;
    for (int start = 0; start + kFft <= frames && n < kSlices; start += kFft, ++n) {
        for (int i = 0; i < kFft; ++i)
            buf[i] = {(s[(start + i) * 2] + s[(start + i) * 2 + 1]) * (0.5f / 32768.f) * window[i], 0.f};
        fft(buf);
        for (int b = 0; b < kBands; ++b) {
            float peak = 0.f;
            for (int i = edges[b]; i < std::min(edges[b + 1], kFft / 2); ++i)
                peak = std::max(peak, std::abs(buf[i]));
            const float db = 20.f * std::log10(peak / (kFft / 4.f) + 1e-6f);
            out[n][b] = std::clamp((db + 50.f) / 50.f, 0.f, 1.f);
        }
    }
    if (n > 0) {
        std::lock_guard<std::mutex> lk(self->m_vizMutex);
        self->m_viz = out;
        self->m_vizCount = n;
        self->m_vizTime = std::chrono::steady_clock::now();
    }
}

void AudioManager::spectrum(float* out) const {
    if (!out)
        return;
    std::lock_guard<std::mutex> lk(m_vizMutex);
    if (!m_initialized || m_vizCount == 0) {
        std::fill(out, out + kBands, 0.f);
        return;
    }
    const auto now = std::chrono::steady_clock::now();
    const float ms = std::chrono::duration<float, std::milli>(now - m_vizTime).count();
    // The mixer gives four slices every 93 ms. Long without any, there is nothing
    // being heard: silence, not the last ones held still on the screen (4.1).
    if (const bool late = ms > 400.f; late != m_vizLate) {
        m_vizLate = late;
        DebugLog::log("[audio] the wave %s", late ? "stops: nothing new from the mixer" : "goes on");
    }
    if (m_vizLate) {
        std::fill(out, out + kBands, 0.f);
        return;
    }
    const int i = std::clamp(static_cast<int>(ms / (1000.f * kFft / kRate)), 0, m_vizCount - 1);
    std::copy(m_viz[static_cast<std::size_t>(i)].begin(), m_viz[static_cast<std::size_t>(i)].end(), out);
}

void AudioManager::setExternalSource(std::function<void(Sint16*, int)> source) {
    std::lock_guard<std::mutex> lk(m_externalMutex);
    m_external = std::move(source);
}

void AudioManager::rebuildShuffleOrderLocked() {
    m_shuffleOrder.resize(m_tracks.size());
    for (size_t i = 0; i < m_tracks.size(); ++i) {
        m_shuffleOrder[i] = static_cast<int>(i);
    }
    if (m_shuffleOrder.size() > 1) {
        std::random_device rd;
        std::mt19937 g(rd());
        std::shuffle(m_shuffleOrder.begin(), m_shuffleOrder.end(), g);
    }
    m_shufflePos = 0;
}

void AudioManager::loadTrack(const std::string& path, const std::string& title) {
    std::string effTitle = title;
    if (effTitle.empty()) {
        std::filesystem::path p(path);
        effTitle = p.stem().string();
    }
    std::lock_guard<std::mutex> lk(m_trackMutex);
    m_tracks.push_back({path, effTitle});
    rebuildShuffleOrderLocked();
}

void AudioManager::clearTracks() {
    std::lock_guard<std::mutex> lk(m_trackMutex);
    Mix_HookMusicFinished(nullptr);
    Mix_HaltMusic();
    openGate();
    freeActive();
    m_tracks.clear();
    m_shuffleOrder.clear();
    m_current = -1;
    m_shufflePos = 0;
    m_playing.store(false);
    m_paused.store(false);
    m_trackFinished.store(false);
    m_queueEnded = false;
    m_suspendedByLifecycle = false;
}

std::atomic<AudioManager*> AudioManager::s_instance{nullptr};

void AudioManager::onTrackFinished() {
    AudioManager* inst = s_instance.load();
    if (inst) {
        inst->m_trackFinished.store(true);
    }
}

void AudioManager::playCurrentTrackLocked(double from) {
    if (m_current < 0 || m_current >= static_cast<int>(m_tracks.size())) {
        m_playing.store(false);
        return;
    }

    Mix_HookMusicFinished(nullptr);
    Mix_HaltMusic();
    const auto& track = m_tracks[m_current];
    // Replaying the track that is already loaded (repeat, or a one-track list
    // restarted) reuses it. Loading an MP3 reads and indexes the whole file on
    // this thread: a 200 ms frame at every loop of a repeated theme track.
    const bool reuse = m_activeMusic && m_activeMusicPath == track.path && m_activeFrom == 0.0 && from <= 0.0;
    if (!reuse) {
        freeActive();
        // Take the copy opened in advance when it is this song.
        // Only when it is ready: waiting for it would be the same freeze.
        collectPreloadLocked();
        Preloaded song = std::move(m_opened);
        m_opened = {};
        if (!song.music || song.path != track.path || song.asked != from) {
            if (song.music) Mix_FreeMusic(song.music);
            song = openSong(track.path, from);
        }
        m_activeMusic = song.music;
        if (m_activeMusic) {
            m_activeMusicPath = track.path;
            m_activeBytes = std::move(song.bytes);
            m_activeFrom = song.from;
            m_durationCache[track.path] = song.seconds;
        }
    }
    if (!m_activeMusic) {
        DebugLog::log("[audio] Failed to load %s: %s", track.path.c_str(), Mix_GetError());
        std::fprintf(stderr, "[Audio] Failed to load %s: %s\n", track.path.c_str(), Mix_GetError());
        m_playing.store(false);
        m_paused.store(false);
        // An explicit manual session cannot continue from an unusable file.
        if (m_stopAtQueueEnd)
            m_queueEnded = true;
        return;
    }

    s_instance.store(this);
    Mix_HookMusicFinished(onTrackFinished);
    openGate();
    applyMusicVolume();

    // One that starts halfway plays to its end once; update() then starts it whole.
    const int loops = m_activeFrom > 0.0 ? 0 : (m_tracks.size() == 1 && !m_stopAtQueueEnd) ? -1 : (m_stopAtQueueEnd ? 0 : 1);
    DebugLog::log("[audio] playing track %d/%zu: '%s' (loops=%d vol=%d)",
                  m_current, m_tracks.size(), track.path.c_str(), loops,
                  (int)(m_volume * m_musicFade * MIX_MAX_VOLUME));

    // 250ms fade-in for smooth acoustic transition
    if (Mix_FadeInMusic(m_activeMusic, loops, 250) < 0) {
        Mix_PlayMusic(m_activeMusic, loops);
    }
    m_playing.store(true);
    m_paused.store(false);
    m_trackFinished.store(false);
    m_trackStart = std::chrono::steady_clock::now() - std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                                                          std::chrono::duration<double>(m_activeFrom));
    m_pausedTotal = 0.0;
    // One small header read per file, then remembered: track changes do not
    // touch the card again for a song already measured.
    auto known = m_durationCache.find(track.path);
    if (known == m_durationCache.end())
        known = m_durationCache.emplace(track.path, mp3Seconds(track.path)).first;
    m_trackDuration = known->second;
    if (from > 0.0 && m_activeFrom == 0.0) { // not one that can start there
        if (isMp3(track.path) && !m_stopAtQueueEnd) // the menu's own: from its start rather than a stop of the whole menu
            DebugLog::log("[audio] cannot start at %.1f of %.1f s: from its start", from, m_trackDuration);
        else
            (void)seekLocked(from); // it jumps, as before
    }
    preloadNextLocked();
}

void AudioManager::preloadNextLocked() {
    if (m_preload.valid())
        return; // one at a time (playCurrentTrackLocked collects it)
    const int n = static_cast<int>(m_tracks.size());
    if (m_current < 0 || n < 1)
        return;
    if (n < 2 || m_repeat) { // the same one again: it is open already, unless it started halfway
        if (m_activeFrom > 0.0 && (m_repeat || !m_stopAtQueueEnd)) openAheadLocked(m_tracks[static_cast<std::size_t>(m_current)].path);
        return;
    }
    int next = -1;
    if (m_shuffle) {
        if (m_shufflePos + 1 < static_cast<int>(m_shuffleOrder.size()))
            next = m_shuffleOrder[static_cast<std::size_t>(m_shufflePos + 1)];
    } else {
        next = (m_current + 1) % n;
    }
    if (next < 0 || next >= n || next == m_current)
        return;
    const std::string path = m_tracks[static_cast<std::size_t>(next)].path;
    collectPreloadLocked();
    if (path != m_activeMusicPath && !(m_opened.path == path && m_opened.asked == 0.0))
        openAheadLocked(path);
}

// What the worker opened, if it is done (never waits for it).
void AudioManager::collectPreloadLocked() {
    if (!m_preload.valid() || m_preload.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
        return;
    Preloaded pre = m_preload.get();
    if (m_opened.music)
        Mix_FreeMusic(m_opened.music);
    m_opened = std::move(pre);
}

void AudioManager::openAheadLocked(const std::string& path, double from) {
    try {
        m_preload = std::async(std::launch::async, [path, from]() { return openSong(path, from); });
    } catch (...) {
        // No thread available: the song opens when it starts, as before.
    }
}

bool AudioManager::prepareTrack(const std::string& path, double from) {
    std::lock_guard<std::mutex> lk(m_trackMutex);
    if (!m_initialized || path.empty() || (path == m_activeMusicPath && m_activeFrom == 0.0 && from <= 0.0))
        return true;
    collectPreloadLocked();
    if (m_opened.path == path && m_opened.asked == from)
        return true; // also one that could not be opened: playing it says so
    if (!m_preload.valid())
        openAheadLocked(path, from);
    return false;
}

std::string AudioManager::firstTrack() const {
    std::lock_guard<std::mutex> lk(m_trackMutex);
    const int n = static_cast<int>(m_tracks.size());
    const int at = m_current >= 0 && m_current < n ? m_current : m_shuffle && !m_shuffleOrder.empty() ? m_shuffleOrder[0] : 0;
    return at < n ? m_tracks[static_cast<std::size_t>(at)].path : std::string();
}

void AudioManager::dropPreload() {
    if (m_preload.valid()) {
        Preloaded pre = m_preload.get();
        if (pre.music)
            Mix_FreeMusic(pre.music);
    }
    if (m_opened.music)
        Mix_FreeMusic(m_opened.music);
    m_opened = {};
}

void AudioManager::play() {
    std::lock_guard<std::mutex> lk(m_trackMutex);
    if (m_tracks.empty()) return;
    // Unlock and settings paths call play() defensively; restarting a track
    // that is already playing made an audible skip (PoloNX #133).
    if (m_playing.load() && Mix_PlayingMusic())
        return;
    m_quickEnds = 0; // the player asked for music again
    if (m_current < 0 || m_current >= static_cast<int>(m_tracks.size())) {
        if (m_shuffle && !m_shuffleOrder.empty()) {
            m_shufflePos = 0;
            m_current = m_shuffleOrder[0];
        } else {
            m_current = 0;
        }
    }
    playCurrentTrackLocked();
}

void AudioManager::playTrack(int index, double from) {
    std::lock_guard<std::mutex> lk(m_trackMutex);
    if (index < 0 || index >= static_cast<int>(m_tracks.size())) return;
    m_quickEnds = 0;
    m_current = index;
    if (m_shuffle) {
        for (size_t i = 0; i < m_shuffleOrder.size(); ++i) {
            if (m_shuffleOrder[i] == m_current) {
                // The selected song starts the shuffled sequence; the remaining
                // songs follow. This also makes bounded manual sessions complete.
                std::swap(m_shuffleOrder[0], m_shuffleOrder[i]);
                m_shufflePos = 0;
                break;
            }
        }
    }
    playCurrentTrackLocked(from);
}

namespace {
constexpr float kPauseOut = 0.4f, kPauseIn = 0.6f; // seconds
}

void AudioManager::openGate() {
    m_gate = 1.f;
    m_gateRate = 0.f;
    m_pausing = false;
}

void AudioManager::stopForPauseLocked() {
    Mix_PauseMusic();
    m_pausedAt = std::chrono::steady_clock::now();
    m_pausing = false;
    m_gate = m_gateRate = 0.f;
}

void AudioManager::pause(bool atOnce) {
    std::lock_guard<std::mutex> lk(m_trackMutex);
    m_suspendedByLifecycle = false;
    if (m_playing.load() && !m_paused.load()) {
        // Paused for whoever asks from now on; the sound takes a moment more.
        m_paused.store(true);
        if (atOnce) {
            stopForPauseLocked();
            return;
        }
        m_pausing = true;
        m_gateRate = -1.f / kPauseOut;
        m_gateClock = std::chrono::steady_clock::now();
    } else if (atOnce && m_pausing) {
        stopForPauseLocked();
    }
}

void AudioManager::comeIn(float seconds) {
    std::lock_guard<std::mutex> lk(m_trackMutex);
    if (!m_playing.load() || m_paused.load() || seconds <= 0.f)
        return;
    m_gate = 0.f;
    m_gateRate = 1.f / seconds;
    m_gateClock = std::chrono::steady_clock::now();
    applyMusicVolume();
}

// Every frame. By the clock, but never more than a twentieth of a second at a
// time: a frame that takes long does not turn a fade into a cut.
void AudioManager::stepGate() {
    std::lock_guard<std::mutex> lk(m_trackMutex);
    if (m_gateRate == 0.f)
        return;
    const auto now = std::chrono::steady_clock::now();
    const float dt = std::clamp(std::chrono::duration<float>(now - m_gateClock).count(), 0.f, 0.05f);
    m_gateClock = now;
    m_gate = std::clamp(m_gate + m_gateRate * dt, 0.f, 1.f);
    if (m_gateRate > 0.f && m_gate >= 1.f)
        m_gateRate = 0.f;
    applyMusicVolume();
    if (m_pausing && m_gate <= 0.f)
        stopForPauseLocked();
}

void AudioManager::resume() {
    std::lock_guard<std::mutex> lk(m_trackMutex);
    m_suspendedByLifecycle = false;
    if (m_paused.load()) {
        const auto now = std::chrono::steady_clock::now();
        if (m_pausing) { // it was still going down: up again from there
            m_pausing = false;
        } else {
            m_gate = 0.f;
            applyMusicVolume();
            Mix_ResumeMusic();
            m_pausedTotal += std::chrono::duration<double>(now - m_pausedAt).count();
        }
        m_gateRate = 1.f / kPauseIn;
        m_gateClock = now;
        m_paused.store(false);
        m_playing.store(true);
        preloadNextLocked(); // the pause may have opened the menu's song in its place
    } else if (!m_playing.load()) {
        if (!m_tracks.empty()) {
            m_quickEnds = 0;
            if (m_current < 0 || m_current >= static_cast<int>(m_tracks.size())) {
                m_current = 0;
            }
            playCurrentTrackLocked();
        }
    }
}

void AudioManager::togglePlayPause() {
    if (isPaused()) {
        resume();
    } else if (isPlaying()) {
        pause();
    } else {
        play();
    }
}

void AudioManager::stop() {
    std::lock_guard<std::mutex> lk(m_trackMutex);
    Mix_HookMusicFinished(nullptr);
    Mix_HaltMusic();
    openGate();
    m_playing.store(false);
    m_paused.store(false);
    m_trackFinished.store(false);
    m_queueEnded = false;
    m_suspendedByLifecycle = false;
}

void AudioManager::stopAll() {
    stop();
    Mix_HaltChannel(-1);
}

void AudioManager::suspendForLifecycle() {
    {
        std::lock_guard<std::mutex> lk(m_trackMutex);
        if (m_playing.load() && !m_paused.load()) {
            Mix_PauseMusic();
            m_pausedAt = std::chrono::steady_clock::now();
            m_paused.store(true);
            m_suspendedByLifecycle = true;
        } else if (m_pausing) {
            stopForPauseLocked(); // the console sleeps: no time to go down
        }
    }
    Mix_HaltChannel(-1);
}

bool AudioManager::resumeFromLifecycle() {
    std::lock_guard<std::mutex> lk(m_trackMutex);
    if (!m_suspendedByLifecycle)
        return false;
    m_suspendedByLifecycle = false;
    if (!m_paused.load() || m_tracks.empty())
        return false;
    m_gate = 0.f;
    m_gateRate = 1.f / kPauseIn;
    m_gateClock = std::chrono::steady_clock::now();
    applyMusicVolume();
    Mix_ResumeMusic();
    m_pausedTotal += std::chrono::duration<double>(std::chrono::steady_clock::now() - m_pausedAt).count();
    m_paused.store(false);
    m_playing.store(true);
    return true;
}

void AudioManager::nextTrack() {
    std::lock_guard<std::mutex> lk(m_trackMutex);
    if (m_tracks.empty()) return;
    if (m_tracks.size() == 1) {
        m_current = 0;
        playCurrentTrackLocked();
        return;
    }
    if (m_shuffle) {
        m_shufflePos++;
        if (m_shufflePos >= static_cast<int>(m_shuffleOrder.size())) {
            int last = m_current;
            rebuildShuffleOrderLocked();
            if (m_shuffleOrder.size() > 1 && m_shuffleOrder[0] == last) {
                std::swap(m_shuffleOrder[0], m_shuffleOrder[1]);
            }
            m_shufflePos = 0;
        }
        m_current = m_shuffleOrder[m_shufflePos];
    } else {
        m_current = (m_current + 1) % static_cast<int>(m_tracks.size());
    }
    playCurrentTrackLocked();
}

void AudioManager::previousTrack() {
    std::lock_guard<std::mutex> lk(m_trackMutex);
    if (m_tracks.empty()) return;
    if (m_tracks.size() == 1) {
        m_current = 0;
        playCurrentTrackLocked();
        return;
    }
    if (m_shuffle) {
        m_shufflePos--;
        if (m_shufflePos < 0) {
            m_shufflePos = static_cast<int>(m_shuffleOrder.size()) - 1;
        }
        m_current = m_shuffleOrder[m_shufflePos];
    } else {
        m_current = (m_current - 1 + static_cast<int>(m_tracks.size())) % static_cast<int>(m_tracks.size());
    }
    playCurrentTrackLocked();
}

void AudioManager::setShuffle(bool shuffle) {
    std::lock_guard<std::mutex> lk(m_trackMutex);
    if (m_shuffle != shuffle) {
        m_shuffle = shuffle;
        if (m_shuffle) {
            rebuildShuffleOrderLocked();
            if (m_current >= 0) {
                for (size_t i = 0; i < m_shuffleOrder.size(); ++i) {
                    if (m_shuffleOrder[i] == m_current) {
                        // The current song leads the new order so no song ahead
                        // of it is skipped and a bounded session still completes.
                        std::swap(m_shuffleOrder[0], m_shuffleOrder[i]);
                        m_shufflePos = 0;
                        break;
                    }
                }
            }
        }
    }
}

bool AudioManager::isShuffle() const {
    std::lock_guard<std::mutex> lk(m_trackMutex);
    return m_shuffle;
}

void AudioManager::setRepeat(bool repeat) {
    m_repeat = repeat;
}

bool AudioManager::isRepeat() const {
    return m_repeat;
}

// The bundled SDL_mixer has no position/duration query: elapsed time is
// counted from the track start, minus paused time. Duration is unknown (0).
double AudioManager::trackPositionSeconds() const {
    std::lock_guard<std::mutex> lk(m_trackMutex);
    if (!m_activeMusic || !m_playing.load()) return 0.0;
    const auto now = m_paused.load() && !m_pausing ? m_pausedAt : std::chrono::steady_clock::now();
    const double s = std::chrono::duration<double>(now - m_trackStart).count() - m_pausedTotal;
    return s > 0.0 ? s : 0.0;
}

bool AudioManager::seekTo(double seconds) {
    std::lock_guard<std::mutex> lk(m_trackMutex);
    return seekLocked(seconds);
}

bool AudioManager::seekLocked(double seconds) {
    if (!m_activeMusic || !m_playing.load() || seconds <= 0.0)
        return false;
    if (m_trackDuration > 0.0 && seconds >= m_trackDuration - 1.0)
        return false;
    const bool paused = m_paused.load();
    double from = seconds;
    Mix_Music* there = nullptr;
    if (isMp3(m_activeMusicPath)) {
        if (m_activeBytes) there = openBytes(m_activeBytes, from);
        else if (seconds <= m_activeFrom) there = openCard(m_activeMusicPath, from); // before what is open now
    }
    if (there && (from > 0.0 || seconds < 1.0)) {
        // The mixer jumps by decoding everything before: over a second of a
        // stopped menu in the middle of a song. This starts there instead.
        Mix_HookMusicFinished(nullptr);
        Mix_HaltMusic();
        Mix_FreeMusic(m_activeMusic);
        m_activeMusic = there;
        m_activeFrom = from;
        m_trackFinished.store(false);
        const int loops = from > 0.0 || m_stopAtQueueEnd ? 0 : m_tracks.size() == 1 ? -1 : 1;
        if (Mix_FadeInMusic(m_activeMusic, loops, 60) < 0) Mix_PlayMusic(m_activeMusic, loops);
        Mix_HookMusicFinished(onTrackFinished);
        applyMusicVolume();
        if (paused) stopForPauseLocked();
        preloadNextLocked();
    } else {
        if (there) Mix_FreeMusic(there);
        const double at = seconds - m_activeFrom;
        if (at <= 0.0 || Mix_SetMusicPosition(at) != 0) {
            DebugLog::log("[audio] seek to %.1f failed: %s", seconds, Mix_GetError());
            return false;
        }
    }
    const auto now = std::chrono::steady_clock::now();
    m_trackStart = now - std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                             std::chrono::duration<double>(seconds));
    m_pausedTotal = 0.0;
    if (paused)
        m_pausedAt = now;
    return true;
}

double AudioManager::trackDurationSeconds() const {
    std::lock_guard<std::mutex> lk(m_trackMutex);
    return m_activeMusic ? m_trackDuration : 0.0;
}

int AudioManager::currentTrackIndex() const {
    std::lock_guard<std::mutex> lk(m_trackMutex);
    return m_current;
}

size_t AudioManager::trackCount() const {
    std::lock_guard<std::mutex> lk(m_trackMutex);
    return m_tracks.size();
}

std::string AudioManager::currentTrackTitle() const {
    std::lock_guard<std::mutex> lk(m_trackMutex);
    if (m_current >= 0 && m_current < static_cast<int>(m_tracks.size())) {
        return m_tracks[m_current].title;
    }
    return {};
}

std::string AudioManager::currentTrackPath() const {
    std::lock_guard<std::mutex> lk(m_trackMutex);
    if (m_current >= 0 && m_current < static_cast<int>(m_tracks.size())) {
        return m_tracks[m_current].path;
    }
    return {};
}

std::vector<TrackInfo> AudioManager::tracks() const {
    std::lock_guard<std::mutex> lk(m_trackMutex);
    return m_tracks;
}

bool AudioManager::pruneMissingTracks(const std::vector<std::string>& survivorPaths) {
    std::lock_guard<std::mutex> lk(m_trackMutex);
    if (m_tracks.empty()) return false;
    std::vector<std::string> paths;
    paths.reserve(m_tracks.size());
    for (const auto& t : m_tracks) paths.push_back(t.path);

    // Never detach the currently playing mixer handle from its queue. The
    // caller handles current-track deletion by ending the manual session.
    const auto plan = audioqueue::planPrune(paths, m_current, survivorPaths);
    if (!plan.apply) return false;

    std::vector<TrackInfo> remaining;
    remaining.reserve(plan.keptOld.size());
    for (const std::size_t i : plan.keptOld) remaining.push_back(m_tracks[i]);
    m_tracks = std::move(remaining);
    m_current = plan.newCurrent;
    audioqueue::remapShuffle(m_shuffleOrder, m_shufflePos, plan.oldToNew);
    return true;
}

void AudioManager::setStopAtQueueEnd(bool enabled) {
    std::lock_guard<std::mutex> lk(m_trackMutex);
    m_stopAtQueueEnd = enabled;
    m_queueEnded = false;
}

bool AudioManager::takeQueueEnded() {
    std::lock_guard<std::mutex> lk(m_trackMutex);
    const bool ended = m_queueEnded;
    m_queueEnded = false;
    return ended;
}

void AudioManager::update() {
    stepGate();
    bool pausing = false;
    {
        std::lock_guard<std::mutex> lk(m_trackMutex);
        pausing = m_pausing;
    }
    if (m_trackFinished.exchange(false)) {
        if (m_playing.load()) {
            // A track that ends at once (undecodable or truncated file) made
            // the menu load the next one, on this thread, several times a
            // second. After a few in a row, stop instead of cycling the list.
            constexpr double kQuickEndSeconds = 2.0;
            constexpr int kQuickEndLimit = 3;
            bool isRepeat = false;
            {
                std::lock_guard<std::mutex> lk(m_trackMutex);
                isRepeat = m_repeat;
                const double played =
                    std::chrono::duration<double>(std::chrono::steady_clock::now() - m_trackStart).count() -
                    m_pausedTotal;
                // A track that was measured to be legitimately short (< 2 s)
                // and played to completion is not a decoder failure.
                const bool validShortTrack =
                    (m_trackDuration > 0.0 && m_trackDuration <= kQuickEndSeconds && played >= m_trackDuration * 0.8);
                // Repeat does not excuse a file that ends at once: replaying it
                // every frame would never end the session. A repeated track that
                // played its full length takes the else branch and resets the count.
                if (played < kQuickEndSeconds && !validShortTrack) {
                    const std::string path = (m_current >= 0 && m_current < static_cast<int>(m_tracks.size()))
                        ? m_tracks[m_current].path : std::string();
                    DebugLog::log("[audio] track ended at once: %s (%s)", path.c_str(), Mix_GetError());
                    if (++m_quickEnds >= kQuickEndLimit) {
                        DebugLog::log("[audio] %d tracks in a row ended at once; music stopped", m_quickEnds);
                        Mix_HookMusicFinished(nullptr);
                        Mix_HaltMusic();
                        m_playing.store(false);
                        m_paused.store(false);
                        m_quickEnds = 0;
                        if (m_stopAtQueueEnd)
                            m_queueEnded = true;
                        return;
                    }
                } else {
                    m_quickEnds = 0;
                }
            }
            if (isRepeat) {
                std::lock_guard<std::mutex> lk(m_trackMutex);
                playCurrentTrackLocked();
            } else {
                bool finishedQueue = false;
                {
                    std::lock_guard<std::mutex> lk(m_trackMutex);
                    const bool last = m_shuffle
                        ? m_shufflePos + 1 >= static_cast<int>(m_shuffleOrder.size())
                        : m_current + 1 >= static_cast<int>(m_tracks.size());
                    if (m_stopAtQueueEnd && last && !m_repeatAll.load()) {
                        Mix_HookMusicFinished(nullptr);
                        m_playing.store(false);
                        m_paused.store(false);
                        m_queueEnded = true;
                        finishedQueue = true;
                    }
                }
                if (!finishedQueue)
                    nextTrack();
            }
            if (pausing) // it ended while it was being paused: the next one waits
                pause(true);
        }
    }
}

void AudioManager::applyMusicVolume() {
    Mix_VolumeMusic((int)(m_volume * m_musicFade * m_duck * m_placeFade * m_gate * m_gate * MIX_MAX_VOLUME));
}

void AudioManager::setVolume(float vol) {
    m_volume = vol;
    applyMusicVolume();
}

void AudioManager::setMusicFade(float fade) {
    m_musicFade = std::clamp(fade, 0.f, 1.f);
    applyMusicVolume();
}

void AudioManager::setPlaceFade(float fade) {
    m_placeFade = std::clamp(fade, 0.f, 1.f);
    applyMusicVolume();
}

void AudioManager::setDuck(float duck) {
    m_duck = std::clamp(duck, 0.f, 1.f);
    applyMusicVolume();
}

namespace {
constexpr int kNoticeChannel = 0;
constexpr int kStartChannel = 1;
}

namespace {
Mix_Chunk* decodeOwnSound(const std::string& path) {
    Mix_Chunk* chunk = nullptr;
    if (!path.empty()) {
        // The whole sound is decoded in memory: a song put there by mistake
        // must not fill it (1 MB of MP3 is about a minute).
        std::error_code ec;
        const auto size = std::filesystem::file_size(path, ec);
        const bool wav = path.size() > 4 && (path[path.size() - 3] == 'w' || path[path.size() - 3] == 'W');
        if (ec || size > (wav ? 8u : 1u) * 1024u * 1024u)
            DebugLog::log("[audio] sound too big or unreadable: %s", path.c_str());
        else if (!(chunk = Mix_LoadWAV(path.c_str())))
            DebugLog::log("[audio] sound not loaded: %s (%s)", path.c_str(), Mix_GetError());
    }
    return chunk;
}
} // namespace

void AudioManager::loadCart(bool in, const std::string& path) {
    Mix_Chunk* chunk = decodeOwnSound(path);
    std::lock_guard<std::mutex> lk(m_noticeMutex);
    if (m_cart[in])
        Mix_FreeChunk(m_cart[in]);
    m_cart[in] = chunk;
}

bool AudioManager::playCart(bool in) {
    std::lock_guard<std::mutex> lk(m_noticeMutex);
    if (!m_cart[in])
        return false;
    Mix_VolumeChunk(m_cart[in], (int)(std::clamp(m_sfxVolume, 0.f, 1.f) * MIX_MAX_VOLUME));
    return Mix_PlayChannel(-1, m_cart[in], 0) >= 0;
}

void AudioManager::loadStart(unsigned ticket, const std::string& path) {
    if (!m_initialized || ticket != m_startTicket.load())
        return;
    Mix_Chunk* chunk = decodeOwnSound(path);
    std::lock_guard<std::mutex> lk(m_noticeMutex);
    if (ticket != m_startTicket.load()) { // another tab meanwhile
        if (chunk) Mix_FreeChunk(chunk);
        return;
    }
    if (m_start)
        Mix_FreeChunk(m_start);
    m_start = chunk;
    m_startLoaded = ticket;
}

namespace {
// Seconds of a sound already decoded; 0 when the mixer does not say how it is.
float lengthOf(const Mix_Chunk* chunk) {
    int rate = 0, channels = 0;
    Uint16 format = 0;
    if (!chunk || !Mix_QuerySpec(&rate, &format, &channels) || rate <= 0 || channels <= 0)
        return 0.f;
    return static_cast<float>(chunk->alen) / (static_cast<float>(rate) * static_cast<float>(channels) * static_cast<float>(SDL_AUDIO_BITSIZE(format) / 8));
}
} // namespace

void AudioManager::loadBoot(const std::string& path) {
    Mix_Chunk* chunk = m_initialized ? decodeOwnSound(path) : nullptr;
    {
        std::lock_guard<std::mutex> lk(m_noticeMutex);
        if (m_boot)
            Mix_FreeChunk(m_boot);
        m_boot = chunk;
    }
    m_bootLooked = true;
}

float AudioManager::playBoot(float volume) {
    std::lock_guard<std::mutex> lk(m_noticeMutex);
    const float length = lengthOf(m_boot);
    if (length <= 0.f)
        return 0.f;
    Mix_VolumeChunk(m_boot, (int)(std::clamp(volume, 0.f, 1.f) * MIX_MAX_VOLUME));
    return Mix_PlayChannel(kStartChannel, m_boot, 0) < 0 ? 0.f : length; // the channel of a game's: that one takes its place
}

float AudioManager::playStart(float volume) {
    std::lock_guard<std::mutex> lk(m_noticeMutex);
    const float length = lengthOf(m_start);
    if (length <= 0.f || m_startLoaded != m_startTicket.load())
        return 0.f;
    Mix_VolumeChunk(m_start, (int)(std::clamp(volume, 0.f, 1.f) * MIX_MAX_VOLUME));
    if (Mix_PlayChannel(kStartChannel, m_start, 0) < 0)
        return 0.f;
    return length;
}

void AudioManager::fadeOutStart(int ms) {
    if (m_initialized)
        Mix_FadeOutChannel(kStartChannel, ms);
}

void AudioManager::loadNotice(const std::string& path) {
    Mix_Chunk* chunk = decodeOwnSound(path);
    std::lock_guard<std::mutex> lk(m_noticeMutex);
    if (m_notice)
        Mix_FreeChunk(m_notice); // stops it first when it is sounding
    m_notice = chunk;
}

bool AudioManager::playNotice(float volume) {
    std::lock_guard<std::mutex> lk(m_noticeMutex);
    if (!m_notice)
        return false;
    Mix_VolumeChunk(m_notice, (int)(std::clamp(volume, 0.f, 1.f) * MIX_MAX_VOLUME));
    return Mix_PlayChannel(kNoticeChannel, m_notice, 0) >= 0;
}

void AudioManager::fadeOutNotice(int ms) {
    if (m_initialized)
        Mix_FadeOutChannel(kNoticeChannel, ms);
}

// Registers the path only. The wav decodes on the first play (issue #2
// item 8): a preset ships dozens of effects and a session touches a few.
void AudioManager::loadSfx(Sfx id, const std::string& path) {
    std::lock_guard<std::mutex> lk(m_sfxMutex);
    auto it = m_sfx.find(static_cast<int>(id));
    if (it != m_sfx.end()) {
        Mix_FreeChunk(it->second);
        m_sfx.erase(it);
    }
    m_sfxPaths[static_cast<int>(id)] = path;
}

void AudioManager::clearSfx() {
    std::lock_guard<std::mutex> lk(m_sfxMutex);
    for (auto& [id, chunk] : m_sfx) Mix_FreeChunk(chunk);
    m_sfx.clear();
    m_sfxPaths.clear();
}

void AudioManager::playSfx(Sfx id) {
    std::lock_guard<std::mutex> lk(m_sfxMutex);
    auto it = m_sfx.find(static_cast<int>(id));
    if (it == m_sfx.end()) {
        auto path = m_sfxPaths.find(static_cast<int>(id));
        if (path == m_sfxPaths.end())
            return;
        Mix_Chunk* chunk = Mix_LoadWAV(path->second.c_str());
        if (!chunk) {
            std::fprintf(stderr, "[Audio] Failed to load SFX %s: %s\n",
                         path->second.c_str(), Mix_GetError());
            m_sfxPaths.erase(path);   // do not retry every press
            return;
        }
        Mix_VolumeChunk(chunk, (int)(m_sfxVolume * MIX_MAX_VOLUME));
        it = m_sfx.emplace(static_cast<int>(id), chunk).first;
    }
    if (it->second)
        Mix_PlayChannel(-1, it->second, 0);
}

void AudioManager::setSfxVolume(float vol) {
    m_sfxVolume = vol;
    std::lock_guard<std::mutex> lk(m_sfxMutex);
    for (auto& [id, chunk] : m_sfx) {
        if (chunk) Mix_VolumeChunk(chunk, (int)(m_sfxVolume * MIX_MAX_VOLUME));
    }
}
