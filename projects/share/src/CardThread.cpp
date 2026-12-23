#include "CardThread.hpp"

#include <algorithm>
#include <malloc.h>

namespace share {

Times times;

namespace {
// Left free for the rest of the module (lists, files, the status).
constexpr std::size_t kSpare = 256 * 1024;

struct Locked {
    explicit Locked(plat::Gate& g) : gate(g) { gate.lock(); }
    ~Locked() { gate.unlock(); }
    Locked(const Locked&) = delete;
    Locked& operator=(const Locked&) = delete;
    plat::Gate& gate;
};
} // namespace

CardThread::CardThread(Source* from, Sink* to, std::uint8_t* first) : m_from(from), m_to(to) {
    m_free.push_back(first);
    for (auto*& b : m_extra) {
        void* got = ::memalign(0x1000, kMaxBlock);
        void* spare = got ? std::malloc(kSpare) : nullptr;
        std::free(spare);
        if (!spare) {
            std::free(got);
            break;
        }
        b = static_cast<std::uint8_t*>(got);
        m_free.push_back(b);
    }
    m_threaded = m_free.size() > 1 && m_worker.start(run, this);
    times.blocks = m_threaded ? static_cast<unsigned>(m_free.size()) : 1;
}

CardThread::~CardThread() {
    if (m_threaded) {
        {
            Locked l(m_gate);
            m_stop = true;
            m_gate.wake();
        }
        m_worker.join();
    }
    for (auto* b : m_extra) std::free(b);
}

void CardThread::doOne(Piece& p) {
    const std::uint64_t t = plat::nowMs();
    p.why = m_from ? m_from->read(p.stream, p.off, p.buf, p.size) : m_to->write(p.stream, p.off, p.buf, p.size);
    times.card += plat::nowMs() - t;
}

void CardThread::work() {
    Locked l(m_gate);
    while (!m_stop) {
        // After an error nothing else is read or written.
        if (m_why || m_todo.empty() || (m_from && m_free.empty())) {
            m_gate.wait(1000);
            continue;
        }
        Piece p = m_todo.front();
        m_todo.pop_front();
        if (m_from) {
            p.buf = m_free.back();
            m_free.pop_back();
        }
        m_busy = true;
        m_gate.unlock();
        doOne(p);
        m_gate.lock();
        m_busy = false;
        m_why = p.why;
        if (m_from) {
            m_ready.push_back(p);
        } else {
            if (!p.why) m_written += p.size;
            m_free.push_back(p.buf);
        }
        m_gate.wake();
    }
}

void CardThread::ask(std::uint32_t stream, std::uint64_t off, std::uint32_t size) {
    Locked l(m_gate);
    while (size > 0) {
        Piece p;
        p.stream = stream;
        p.off = off;
        p.size = std::min<std::uint32_t>(size, kMaxBlock);
        m_todo.push_back(p);
        ++m_asked;
        off += p.size;
        size -= p.size;
    }
    m_gate.wake();
}

bool CardThread::next(Piece& out, unsigned ms) {
    if (!m_threaded) {
        if (m_todo.empty()) return false;
        out = m_todo.front();
        m_todo.pop_front();
        out.buf = m_free.front();
        const std::uint64_t t = plat::nowMs();
        doOne(out);
        times.waitCard += plat::nowMs() - t;
        return true;
    }
    Locked l(m_gate);
    if (m_ready.empty()) {
        const std::uint64_t t = plat::nowMs();
        m_gate.wait(ms);
        times.waitCard += plat::nowMs() - t;
        if (m_ready.empty()) return false;
    }
    out = m_ready.front();
    m_ready.pop_front();
    return true;
}

void CardThread::sent(const Piece& p) {
    --m_asked;
    if (m_threaded) giveBack(p.buf);
}

std::uint8_t* CardThread::block(unsigned ms) {
    if (!m_threaded) return m_free.front();
    Locked l(m_gate);
    if (m_free.empty() && !m_why) {
        const std::uint64_t t = plat::nowMs();
        m_gate.wait(ms);
        times.waitCard += plat::nowMs() - t;
    }
    if (m_free.empty()) return nullptr;
    std::uint8_t* b = m_free.back();
    m_free.pop_back();
    return b;
}

void CardThread::giveBack(std::uint8_t* b) {
    if (!m_threaded) return;
    Locked l(m_gate);
    m_free.push_back(b);
    m_gate.wake();
}

void CardThread::write(std::uint32_t stream, std::uint64_t off, std::uint8_t* b, std::uint32_t size) {
    Piece p;
    p.stream = stream;
    p.size = size;
    p.off = off;
    p.buf = b;
    if (!m_threaded) {
        const std::uint64_t t = plat::nowMs();
        doOne(p);
        times.waitCard += plat::nowMs() - t;
        m_why = p.why;
        if (!p.why) m_written += size;
        return;
    }
    Locked l(m_gate);
    m_todo.push_back(p);
    m_gate.wake();
}

std::uint64_t CardThread::written(Reason& why) {
    Locked l(m_gate);
    why = m_why;
    const std::uint64_t n = m_written;
    m_written = 0;
    return n;
}

void CardThread::waitWrite(unsigned ms) {
    Locked l(m_gate);
    if (m_written > 0 || m_why || (m_todo.empty() && !m_busy)) return;
    const std::uint64_t t = plat::nowMs();
    m_gate.wait(ms);
    times.waitCard += plat::nowMs() - t;
}

void CardThread::drain() {
    Locked l(m_gate);
    while (!m_why && (!m_todo.empty() || m_busy)) m_gate.wait(1000);
}

} // namespace share
