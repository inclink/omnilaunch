#include "CardThread.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace share {

namespace {
constexpr std::uint32_t kWantBytes = 2 * 1024 * 1024; // asked for at once; two on the way
constexpr std::uint64_t kBeatMs = 2000;
// The sender hears nothing while the receiver makes room for a big file.
constexpr std::uint64_t kSenderPatienceMs = 90'000, kReceiverPatienceMs = 20'000;

void put32(std::uint8_t* p, std::uint32_t v) { for (int i = 0; i < 4; ++i) p[i] = static_cast<std::uint8_t>(v >> (8 * i)); }
void put64(std::uint8_t* p, std::uint64_t v) { for (int i = 0; i < 8; ++i) p[i] = static_cast<std::uint8_t>(v >> (8 * i)); }
std::uint32_t get32(const std::uint8_t* p) {
    std::uint32_t v = 0;
    for (int i = 3; i >= 0; --i) v = (v << 8) | p[i];
    return v;
}
std::uint64_t get64(const std::uint8_t* p) {
    std::uint64_t v = 0;
    for (int i = 7; i >= 0; --i) v = (v << 8) | p[i];
    return v;
}

struct Writer {
    std::vector<std::uint8_t>& out;
    void raw(const void* p, std::size_t n) {
        const auto* b = static_cast<const std::uint8_t*>(p);
        out.insert(out.end(), b, b + n);
    }
    void u32(std::uint32_t v) { std::uint8_t b[4]; put32(b, v); raw(b, 4); }
    void u64(std::uint64_t v) { std::uint8_t b[8]; put64(b, v); raw(b, 8); }
    void bytes(const void* p, std::size_t n) { u32(static_cast<std::uint32_t>(n)); raw(p, n); }
};
struct Reader {
    const std::uint8_t* p;
    std::size_t left;
    bool ok = true;
    bool raw(void* to, std::size_t n) {
        if (!ok || n > left) return ok = false;
        if (n) std::memcpy(to, p, n);
        p += n;
        left -= n;
        return true;
    }
    std::uint32_t u32() { std::uint8_t b[4] = {}; raw(b, 4); return get32(b); }
    std::uint64_t u64() { std::uint8_t b[8] = {}; raw(b, 8); return get64(b); }
    template <class T> void bytes(T& to, std::size_t most) {
        const std::uint32_t n = u32();
        if (!ok || n > most || n > left) { ok = false; return; }
        to.assign(p, p + n);
        p += n;
        left -= n;
    }
    // How many follow, each of at least `each` bytes: never more than fit.
    std::uint32_t count(std::size_t most, std::size_t each) {
        const std::uint32_t n = u32();
        if (n > most || n > left / each) ok = false;
        return ok ? n : 0;
    }
};

// Text from the other console: to a status file and the screen.
void copySaid(Said& said, const std::uint8_t* p, std::size_t n) {
    n = std::min(n, sizeof(said.text) - 1);
    std::size_t k = 0;
    for (std::size_t i = 0; i < n; ++i)
        if ((p[i] >= 'a' && p[i] <= 'z') || (p[i] >= '0' && p[i] <= '9')) said.text[k++] = static_cast<char>(p[i]);
    said.text[k] = 0;
    if (k == 0) std::strcpy(said.text, "stopped");
}
void setSaid(Said& said, Reason why) { std::snprintf(said.text, sizeof(said.text), "%s", why); }
} // namespace

bool pack(const Manifest& m, std::vector<std::uint8_t>& out) {
    out.clear();
    Writer w{out};
    w.u32(static_cast<std::uint32_t>(m.type));
    w.raw(m.job, 16);
    w.u64(m.title);
    w.bytes(m.name.data(), std::min<std::size_t>(m.name.size(), 255));
    w.u32(m.system);
    w.u32(m.partial ? 1 : 0);
    w.u32(m.pictures);
    w.u32(static_cast<std::uint32_t>(m.page));
    w.u32(m.named ? 1 : 0);
    w.raw(m.batch.id, 16);
    w.u32(m.batch.index);
    w.u32(m.batch.count);
    w.u64(m.batch.before);
    w.u64(m.batch.total);
    w.u32(static_cast<std::uint32_t>(m.batch.kind));
    w.u32(static_cast<std::uint32_t>(m.streams.size()));
    for (const auto& s : m.streams) {
        w.u64(s.size);
        w.raw(s.id, 16);
        w.raw(s.print, 32);
        w.bytes(s.path.data(), s.path.size());
    }
    w.u32(static_cast<std::uint32_t>(m.metas.size()));
    for (const auto& i : m.metas) {
        w.raw(i.key, 16);
        w.bytes(i.blob.data(), i.blob.size());
        w.u32(static_cast<std::uint32_t>(i.streams.size()));
        for (const auto n : i.streams) w.u32(n);
    }
    w.u32(static_cast<std::uint32_t>(m.tickets.size()));
    for (const auto& t : m.tickets) {
        w.raw(t.rights, 16);
        w.bytes(t.ticket.data(), t.ticket.size());
        w.bytes(t.cert.data(), t.cert.size());
    }
    const bool picture = m.icon.size() <= kMaxIcon && out.size() + 4 + m.icon.size() <= kMaxManifest;
    w.bytes(m.icon.data(), picture ? m.icon.size() : 0);
    return out.size() <= kMaxManifest;
}

bool unpack(const std::uint8_t* p, std::size_t n, Manifest& m) {
    m = {};
    Reader r{p, n};
    const std::uint32_t type = r.u32();
    if (type != 1 && type != 2) return false;
    m.type = static_cast<JobType>(type);
    r.raw(m.job, 16);
    m.title = r.u64();
    r.bytes(m.name, 255);
    for (char& c : m.name)
        if (static_cast<unsigned char>(c) < 0x20) c = ' ';
    m.system = r.u32();
    m.partial = r.u32() != 0;
    m.pictures = r.u32();
    m.page = static_cast<std::int32_t>(r.u32());
    if (m.page < -1 || m.page > 9999) return false;
    m.named = r.u32() != 0;
    r.raw(m.batch.id, 16);
    m.batch.index = r.u32();
    m.batch.count = r.u32();
    m.batch.before = r.u64();
    m.batch.total = r.u64();
    const std::uint32_t kind = r.u32();
    if (kind > 3 || m.batch.count < 1 || m.batch.count > kMaxBatch || m.batch.index >= m.batch.count ||
        m.batch.total > (std::uint64_t{1} << 42) || m.batch.before > m.batch.total)
        return false;
    m.batch.kind = static_cast<Kind>(kind);
    m.streams.resize(r.count(4096, 60));
    if (!r.ok || m.pictures >= m.streams.size()) return false; // something besides them
    const std::size_t firstPicture = m.firstPicture();
    std::uint64_t total = 0;
    for (auto& s : m.streams) {
        s.size = r.u64();
        r.raw(s.id, 16);
        r.raw(s.print, 32);
        r.bytes(s.path, 512);
        if (s.size > (std::uint64_t{1} << 40)) return false;
        total += s.size;
        const bool picture = static_cast<std::size_t>(&s - m.streams.data()) >= firstPicture;
        if (picture && r.ok && (s.size == 0 || s.size > kMaxPicture || !artPath(s.path, m.title))) return false;
        if (!picture && m.type == JobType::Files && r.ok && !safePath(s.path)) return false;
    }
    m.metas.resize(r.count(1024, 24));
    for (auto& i : m.metas) {
        r.raw(i.key, 16);
        r.bytes(i.blob, 256 * 1024);
        i.streams.resize(r.count(4096, 4));
        for (auto& k : i.streams)
            if ((k = r.u32()) >= firstPicture) return false;
    }
    m.tickets.resize(r.count(1024, 24));
    for (auto& t : m.tickets) {
        r.raw(t.rights, 16);
        r.bytes(t.ticket, 0x4000);
        r.bytes(t.cert, 0x4000);
    }
    r.bytes(m.icon, kMaxIcon);
    return r.ok && r.left == 0 && !m.streams.empty() && total <= (std::uint64_t{1} << 41) &&
           (m.type == JobType::Game) == !m.metas.empty();
}

bool safePath(const std::string& path) {
    if (path.size() < 6 || path.size() > 500) return false;
    std::string low = path;
    for (char& c : low) {
        if (static_cast<unsigned char>(c) < 0x20 || std::strchr("\\:*?\"<>|", c)) return false;
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
    }
    // No empty part, none that starts or ends with a dot or ends in a space.
    for (std::size_t i = 0; i <= low.size();) {
        const std::size_t end = std::min(low.find('/', i), low.size());
        if (end == i || low[i] == '.' || low[end - 1] == '.' || low[end - 1] == ' ') return false;
        i = end + 1;
    }
    if (low.rfind("switch/", 0) == 0) {
        // Prisma, its loader and the owner's keys are never written from here.
        if (low.rfind("switch/omnilaunch", 0) == 0) return false;
        const auto dot = low.find_last_of('.');
        const std::string ext = dot == std::string::npos ? std::string() : low.substr(dot);
        return low.find('/', 7) != std::string::npos || ext == ".nro";
    }
    return low.rfind("roms/", 0) == 0 || low.rfind("nintendo 3ds/", 0) == 0;
}

bool artPath(const std::string& path, std::uint64_t title) {
    char id[17];
    std::snprintf(id, sizeof(id), "%016llX", static_cast<unsigned long long>(title));
    const std::string root = "config/OmniLaunch/", art = root + "steamgriddb/" + id + "/", tile = root + "tile_icons/" + id;
    if (title == 0) return false;
    for (const auto& ok : {root + "covers/" + id + ".jpg", art + "hero.img", art + "logo.img", art + "icon.img", art + "metadata.json",
                           tile + ".png", tile + ".jpg", tile + ".jpeg"})
        if (path == ok) return true;
    return false;
}

bool filePrint(const char* path, std::uint64_t size, std::uint8_t* buf, std::uint8_t* out) {
    constexpr std::size_t kEnd = 64 * 1024;
    std::FILE* f = std::fopen(path, "rb");
    if (!f) return false;
    put64(buf, size);
    std::size_t n = 8;
    const std::size_t head = static_cast<std::size_t>(std::min<std::uint64_t>(size, kEnd));
    bool ok = std::fread(buf + n, 1, head, f) == head;
    n += head;
    if (ok && size > kEnd) {
        const std::size_t tail = static_cast<std::size_t>(std::min<std::uint64_t>(size - kEnd, kEnd));
        ok = std::fseek(f, static_cast<long>(size - tail), SEEK_SET) == 0 && std::fread(buf + n, 1, tail, f) == tail;
        n += tail;
    }
    std::fclose(f);
    if (ok) plat::sha256(out, buf, n);
    return ok;
}

// ── Messages ────────────────────────────────────────────────────────────────
bool sendAnswer(Socket& s, Reason why) { return s.sendSecure(Answer, why, why ? std::strlen(why) : 0); }
bool sendStop(Socket& s, Reason why) { return s.sendSecure(Stop, why, std::strlen(why)); }
bool sendFinished(Socket& s) { return s.sendSecure(Finished, nullptr, 0); }
bool sendIdle(Socket& s, bool paused) {
    const std::uint8_t b = paused ? 1 : 0;
    return s.sendSecure(Idle, &b, 1);
}

bool sendOffer(Socket& s, const Manifest& m, std::uint8_t*) {
    std::vector<std::uint8_t> all;
    if (!pack(m, all)) return false;
    for (std::size_t at = 0; at < all.size();) {
        const std::size_t n = std::min(all.size() - at, kMaxBlock);
        if (!s.sendSecure(OfferPart, all.data() + at, n)) return false;
        at += n;
    }
    return s.sendSecure(OfferEnd, nullptr, 0);
}

bool readOffer(Socket& s, std::uint8_t* buf, std::size_t n, Manifest& m) {
    std::vector<std::uint8_t> all;
    while (true) {
        if (all.size() + n > kMaxManifest) return false;
        all.insert(all.end(), buf, buf + n);
        Msg type{};
        if (!s.recvSecure(type, buf, kMaxBlock, n)) return false;
        if (type == OfferEnd) return unpack(all.data(), all.size(), m);
        if (type != OfferPart) return false;
    }
}

End waitAnswer(Socket& s, Env& env, Said& said) {
    std::uint64_t heard = plat::nowMs();
    while (true) {
        env.tick();
        if (env.cancelled()) {
            sendStop(s, "cancel");
            return End::Cancelled;
        }
        if (!s.readable(200)) {
            if (!s.ok() || plat::nowMs() - heard > kReceiverPatienceMs) return End::Lost;
            continue;
        }
        std::uint8_t b[64];
        std::size_t n = 0;
        Msg type{};
        if (!s.recvSecure(type, b, sizeof(b), n)) return End::Lost;
        heard = plat::nowMs();
        if (type == Idle) continue;
        if (type == Answer && n == 0) return End::Done;
        copySaid(said, b, n);
        return End::Stopped;
    }
}

bool stillThere(Socket& s, Said& said) {
    while (s.ok() && s.readable(0)) {
        std::uint8_t b[64];
        std::size_t n = 0;
        Msg type{};
        if (!s.recvSecure(type, b, sizeof(b), n)) return false;
        if (type == Stop) {
            copySaid(said, b, n);
            return false;
        }
    }
    return s.ok();
}

// ── The sender ──────────────────────────────────────────────────────────────
End serve(Socket& s, Env& env, Source& from, const Manifest& m, std::uint8_t* buf, Said& said) {
    CardThread card(&from, nullptr, buf);
    std::uint64_t heard = plat::nowMs(), beat = 0;
    while (true) {
        env.tick();
        if (env.cancelled()) {
            sendStop(s, "cancel");
            return End::Cancelled;
        }
        const bool paused = env.paused();
        if (paused && plat::nowMs() - beat > kBeatMs) {
            beat = plat::nowMs();
            if (!sendIdle(s, true)) return End::Lost;
        }
        // What the other one says is read also while pieces go out or wait.
        while (s.readable(card.asked() == 0 || paused ? 200 : 0)) {
            std::uint8_t b[64];
            std::size_t n = 0;
            Msg type{};
            if (!s.recvSecure(type, b, sizeof(b), n)) return End::Lost;
            heard = plat::nowMs();
            if (type == Finished) return End::Done;
            if (type == Stop) {
                copySaid(said, b, n);
                return End::Stopped;
            }
            if (type == Idle) {
                env.peerPaused(n == 1 && b[0] == 1);
                if (!sendIdle(s, paused)) return End::Lost; // so that it hears us too
                break;
            }
            std::uint32_t stream = 0, size = 0;
            std::uint64_t off = 0;
            if (type == Want && n == 24) {
                stream = get32(b);
                size = get32(b + 4);
                off = get64(b + 8);
            }
            // Three at most on the way, from a receiver that behaves.
            if (size == 0 || size > kWantBytes || stream >= m.streams.size() || card.asked() > 3 * (kWantBytes / kMaxBlock) ||
                off > m.streams[stream].size || size > m.streams[stream].size - off) {
                s.close();
                return End::Lost;
            }
            env.peerPaused(false);
            env.progress(get64(b + 16));
            card.ask(stream, off, size);
        }
        if (!s.ok()) return End::Lost;
        if (card.asked() == 0) {
            if (plat::nowMs() - heard > kSenderPatienceMs) return End::Lost;
            continue;
        }
        Piece p;
        if (paused || !card.next(p, 100)) continue;
        if (p.why) {
            setSaid(said, p.why);
            sendStop(s, p.why);
            return End::Stopped;
        }
        const std::uint64_t t = plat::nowMs();
        if (!s.sendSecure(Data, p.buf, p.size)) return End::Lost;
        heard = plat::nowMs();
        times.waitNet += heard - t;
        card.sent(p);
    }
}

// ── The receiver ────────────────────────────────────────────────────────────
End receive(Socket& s, Env& env, Sink& to, const Manifest& m, Place& at, std::uint8_t* buf, Said& said) {
    CardThread card(nullptr, &to, buf);
    std::uint64_t heard = plat::nowMs(), beat = 0;
    auto fail = [&](Reason why) {
        setSaid(said, why);
        sendStop(s, why);
        return End::Stopped;
    };
    // `at` only counts what is written: it is asked again from there.
    auto count = [&]() -> Reason {
        Reason why = nullptr;
        const std::uint64_t n = card.written(why);
        at.off += n;
        at.done += n;
        if (n > 0) env.progress(at.done);
        return why;
    };
    auto lost = [&] {
        card.drain();
        const Reason why = count();
        return why ? fail(why) : End::Lost;
    };
    while (at.stream < m.streams.size()) {
        const std::uint64_t size = m.streams[at.stream].size;
        if (!at.open) {
            env.tick();
            if (env.cancelled()) {
                sendStop(s, "cancel");
                return End::Cancelled;
            }
            bool skip = false;
            if (Reason why = to.open(at.stream, skip)) return fail(why);
            if (skip) {
                at.done += size;
                env.progress(at.done);
                ++at.stream;
                continue;
            }
            at.open = true;
            at.off = 0;
            heard = plat::nowMs();
        }
        // What was on the way when it was lost is asked for again.
        std::uint64_t got = at.off, asked = at.off;
        while (true) {
            if (Reason why = count()) return fail(why);
            if (at.off >= size) break;
            env.tick();
            if (env.cancelled()) {
                sendStop(s, "cancel");
                return End::Cancelled;
            }
            const bool paused = env.paused();
            while (!paused && asked < size && asked - got <= kWantBytes) {
                const std::uint32_t n = static_cast<std::uint32_t>(std::min<std::uint64_t>(size - asked, kWantBytes));
                std::uint8_t b[24];
                put32(b, at.stream);
                put32(b + 4, n);
                put64(b + 8, asked);
                put64(b + 16, at.done);
                if (!s.sendSecure(Want, b, sizeof(b))) return lost();
                asked += n;
            }
            if (paused && plat::nowMs() - beat > kBeatMs) {
                beat = plat::nowMs();
                if (!sendIdle(s, true)) return lost();
            }
            if (got == size) { // all here, not all written
                card.waitWrite(200);
                heard = plat::nowMs();
                continue;
            }
            std::uint8_t* block = card.block(200);
            if (!block) { // the card is behind: the other console waits
                heard = plat::nowMs();
                continue;
            }
            const std::uint64_t t = plat::nowMs();
            if (!s.readable(200)) {
                card.giveBack(block);
                if (!paused) times.waitNet += plat::nowMs() - t;
                if (!s.ok() || plat::nowMs() - heard > kReceiverPatienceMs) return lost();
                continue;
            }
            std::size_t n = 0;
            Msg type{};
            const bool whole = s.recvSecure(type, block, kMaxBlock, n);
            heard = plat::nowMs();
            times.waitNet += heard - t;
            if (whole && type == Data && n > 0 && n <= asked - got) {
                env.peerPaused(false);
                card.write(at.stream, got, block, static_cast<std::uint32_t>(n));
                got += n;
                continue;
            }
            const bool idle = whole && type == Idle, stop = whole && type == Stop;
            if (idle) env.peerPaused(n == 1 && block[0] == 1);
            if (stop) copySaid(said, block, n);
            card.giveBack(block);
            if (stop) return End::Stopped;
            if (!idle) {
                s.close();
                return lost();
            }
        }
        if (Reason why = to.close(at.stream)) return fail(why);
        at.open = false;
        at.off = 0;
        ++at.stream;
    }
    return End::Done;
}

} // namespace share
