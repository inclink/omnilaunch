#pragma once
// Sending something to the other console (Ronda 84), on top of the paired link
// (Link.hpp). Nothing of the console here: tools/share_test.sh runs both ends
// on a PC.
//
// The sender opens the session, says what it has (the manifest) and waits for
// the owner's answer on the other console. From there on the receiver asks for
// each piece (Want) and the sender only answers: so the receiver alone knows
// how far it got, and after the Wi-Fi drops the sender comes back (Resume) and
// the receiver asks from where it was. Every message carries a MAC and a
// running number (Socket::sendSecure): nothing altered or repeated is written.
#include "Link.hpp"

#include <vector>

namespace share {

enum class JobType : std::uint8_t { Game = 1, Files = 2 };

struct Stream {
    std::uint64_t size = 0;
    std::uint8_t id[16] = {};     // of a game's content
    std::string path;             // of a file: "roms/snes/x.sfc", from the card's root
    std::uint8_t print[32] = {};  // of a file: filePrint()
};
// A game, its update or one DLC: the console's own record of it.
struct MetaItem {
    std::uint8_t key[16] = {};
    std::vector<std::uint8_t> blob;
    std::vector<std::uint32_t> streams;
};
/// What a game is made of, for its owner to say what goes.
enum Part : unsigned { PartBase = 1, PartUpdate = 2, PartDlc = 4 };
struct Parts {
    std::uint64_t bytes[3] = {};  // base, update, DLC
    unsigned dlc = 0;             // how many
    unsigned here = 0, can = 0;   // of Part: the ones it has, the ones that can go
};
struct TicketItem {
    std::uint8_t rights[16] = {};
    std::vector<std::uint8_t> ticket, cert;
};
// Several sent together (Ronda 91): each is a transfer of its own, one after
// the other, and the owner there is asked once.
enum class Kind : std::uint32_t { Mixed = 0, Games = 1, Roms = 2, Apps = 3 };
struct Batch {
    std::uint8_t id[16] = {};
    std::uint32_t index = 0, count = 1;       // this one, and how many
    std::uint64_t before = 0, total = 0;      // bytes: of the ones before, of all
    Kind kind = Kind::Mixed;
    bool several() const { return count > 1; }
};
constexpr std::uint32_t kMaxBatch = 100;
struct Manifest {
    Batch batch;
    JobType type = JobType::Files;
    std::uint8_t job[16] = {};
    std::uint64_t title = 0;
    std::string name;
    std::uint32_t system = 0;     // the firmware it needs
    bool partial = false;         // something of it cannot be sent (bought in the eShop)
    std::vector<Stream> streams;
    std::vector<MetaItem> metas;
    std::vector<TicketItem> tickets;
    // The last of `streams`: what the menu shows of it (artPath). Never a reason
    // to stop: the rest is what matters.
    std::uint32_t pictures = 0;
    std::int32_t page = -1;       // the tab its owner moved it to, -1 none
    bool named = false;           // `name` was written by its owner
    std::uint32_t firstPicture() const { return static_cast<std::uint32_t>(streams.size()) - pictures; }
    std::vector<std::uint8_t> icon; // of a game, a JPEG: for its card while it arrives
    std::uint64_t bytes() const {
        std::uint64_t n = 0;
        for (const auto& s : streams) n += s.size;
        return n;
    }
};
constexpr std::size_t kMaxIcon = 128 * 1024;
constexpr std::uint64_t kMaxPicture = 16ull << 20;
constexpr std::size_t kMaxManifest = 512 * 1024 + kMaxIcon;
bool pack(const Manifest& m, std::vector<std::uint8_t>& out);
/// False on anything out of bounds.
bool unpack(const std::uint8_t* p, std::size_t n, Manifest& out);

/// A path the other console may write: inside the folders of ROMs and
/// homebrew, with nothing odd in it, and never Prisma itself.
bool safePath(const std::string& path);

/// A file of the menu's pictures of the card `title`, the only ones that go
/// along: its cover, background, logo and icon, and what is known of them.
bool artPath(const std::string& path, std::uint64_t title);

/// Why a job ended or was not taken: goes to the other console and the menu.
/// Short words: "space", "firmware", "have", "rejected", "cancel", "card"...
using Reason = const char*;

/// What both ends ask of whoever runs them.
class Env {
public:
    virtual ~Env() = default;
    virtual void tick() = 0;                  // several times a second
    virtual bool cancelled() = 0;
    virtual bool paused() = 0;                // a game is in front here
    virtual void peerPaused(bool on) = 0;
    virtual void progress(std::uint64_t done) = 0;
};
class Source {
public:
    virtual ~Source() = default;
    virtual Reason read(std::uint32_t stream, std::uint64_t off, std::uint8_t* buf, std::size_t n) = 0;
};
class Sink {
public:
    virtual ~Sink() = default;
    virtual Reason open(std::uint32_t stream, bool& skip) = 0; // skip: already here
    virtual Reason write(std::uint32_t stream, std::uint64_t off, const std::uint8_t* buf, std::size_t n) = 0;
    virtual Reason close(std::uint32_t stream) = 0;
};

enum class End {
    Done,
    Lost,      // the connection: it can be resumed
    Cancelled, // here
    Stopped,   // by the other console, or an error here (see the reason)
};

/// Where the receiver is; kept while the connection is lost.
struct Place {
    std::uint32_t stream = 0;
    std::uint64_t off = 0, done = 0;
    bool open = false;
};

struct Said { char text[24] = {}; };

/// Where the time went, for the log: which of the two is the slow one.
struct Times {
    std::uint64_t card = 0;     // ms the card worked
    std::uint64_t waitCard = 0; // ms the Wi-Fi waited for the card
    std::uint64_t waitNet = 0;  // ms on the network
    unsigned blocks = 0;        // 1: no room, one thing after the other
};
extern Times times;

bool sendOffer(Socket& s, const Manifest& m, std::uint8_t* buf);
/// `firstPart`: the bytes of the OfferPart already read into `buf`.
bool readOffer(Socket& s, std::uint8_t* buf, std::size_t firstPart, Manifest& m);
/// The sender, until the owner answers there. Done = accepted.
End waitAnswer(Socket& s, Env& env, Said& said);
/// Answers an offer or a Resume: null = yes.
bool sendAnswer(Socket& s, Reason why);
bool sendIdle(Socket& s, bool paused);
bool sendStop(Socket& s, Reason why);
bool sendFinished(Socket& s);
/// While the receiver waits (its owner, a game that closes): reads what came.
/// False when the sender left or stopped.
bool stillThere(Socket& s, Said& said);

/// `buf` is kMaxBlock bytes in both.
End serve(Socket& s, Env& env, Source& from, const Manifest& m, std::uint8_t* buf, Said& said);
/// Done = everything arrived; the caller installs it and says sendFinished().
End receive(Socket& s, Env& env, Sink& to, const Manifest& m, Place& at, std::uint8_t* buf, Said& said);

/// Tells two files of the same size apart: its size and its two ends.
/// `buf` is kMaxBlock bytes.
bool filePrint(const char* path, std::uint64_t size, std::uint8_t* buf, std::uint8_t* out);

} // namespace share
