// The console keeps room for few connections: each one takes its buffers from
// a small fixed memory, until it is closed. A PC has no such limit, so sending
// several at once worked here and stopped after the first one on a console
// (1.9). TCP_MOST (0: no limit) counts the listener too.
#include <cerrno>
#include <cstdlib>
#include <mutex>
#include <set>
#include <sys/socket.h>

extern "C" {
int __real_socket(int, int, int);
int __real_accept(int, sockaddr*, socklen_t*);
int __real_close(int);

static std::mutex g_lock;
static std::set<int> g_tcp;
static bool full() {
    static const int most = std::getenv("TCP_MOST") ? std::atoi(std::getenv("TCP_MOST")) : 0;
    return most > 0 && static_cast<int>(g_tcp.size()) >= most;
}
int __wrap_socket(int d, int t, int p) {
    std::lock_guard l(g_lock);
    if (t == SOCK_STREAM && full()) { errno = ENOBUFS; return -1; }
    const int fd = __real_socket(d, t, p);
    if (fd >= 0 && t == SOCK_STREAM) g_tcp.insert(fd);
    return fd;
}
int __wrap_accept(int s, sockaddr* a, socklen_t* n) {
    std::lock_guard l(g_lock);
    const int fd = __real_accept(s, a, n);
    if (fd < 0) return fd;
    if (full()) { // it never gets to be one
        const linger now{1, 0};
        ::setsockopt(fd, SOL_SOCKET, SO_LINGER, &now, sizeof(now));
        __real_close(fd);
        errno = ECONNABORTED;
        return -1;
    }
    g_tcp.insert(fd);
    return fd;
}
int __wrap_close(int fd) {
    std::lock_guard l(g_lock);
    g_tcp.erase(fd);
    return __real_close(fd);
}
}
