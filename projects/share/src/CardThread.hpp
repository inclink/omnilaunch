#pragma once
// The micro SD (or the memory) at the same time as the Wi-Fi (Prisma HOME 1.6).
// Before, a piece was read and then sent, or received and then written: while
// one of the two worked, the other one waited. Now a thread of its own reads
// ahead, or writes behind, with a few blocks between them. Only that thread
// touches the Source or the Sink while there are pieces in it.
//
// The blocks come out of the memory the module already has: this module did
// not start on the owner's console when it asked for more. With no room for
// them it works as before, one thing after the other.
#include "Transfer.hpp"

#include <deque>

namespace share {

struct Piece {
    std::uint32_t stream = 0, size = 0;
    std::uint64_t off = 0;
    std::uint8_t* buf = nullptr;
    Reason why = nullptr; // it could not be read
};

class CardThread {
public:
    /// One of the two; `first` is a block of kMaxBlock that is always there.
    CardThread(Source* from, Sink* to, std::uint8_t* first);
    ~CardThread(); // waits for the piece in hand; the rest is dropped
    CardThread(const CardThread&) = delete;
    CardThread& operator=(const CardThread&) = delete;

    // Reading: what to read, in order, and each piece once it is read.
    void ask(std::uint32_t stream, std::uint64_t off, std::uint32_t size);
    std::size_t asked() const { return m_asked; } // not sent yet
    bool next(Piece& out, unsigned ms);
    void sent(const Piece& p);

    // Writing: an empty block, and back with something in it or as it was.
    std::uint8_t* block(unsigned ms);
    void giveBack(std::uint8_t* b);
    void write(std::uint32_t stream, std::uint64_t off, std::uint8_t* b, std::uint32_t size);
    /// What was written since the last time; `why` if something could not be.
    std::uint64_t written(Reason& why);
    void waitWrite(unsigned ms); // for one more to end, if there is any
    void drain();                // until none is left

private:
    static void run(void* self) { static_cast<CardThread*>(self)->work(); }
    void work();
    void doOne(Piece& p);
    static constexpr int kExtra = 3;

    Source* m_from;
    Sink* m_to;
    plat::Gate m_gate;
    plat::Worker m_worker;
    bool m_threaded = false, m_stop = false, m_busy = false;
    std::deque<Piece> m_todo, m_ready;
    std::vector<std::uint8_t*> m_free;
    std::uint8_t* m_extra[kExtra] = {};
    std::size_t m_asked = 0; // of the main thread
    std::uint64_t m_written = 0;
    Reason m_why = nullptr;
};

} // namespace share
