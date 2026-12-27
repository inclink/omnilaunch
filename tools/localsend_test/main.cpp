// Sends files with the console's own LocalSend code: main <ip> <port> <http|https> <fingerprint> <cancel after ms, 0 never> <files...>
#include "localsend/LocalSendIdentity.hpp"
#include "localsend/LocalSendSender.hpp"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <sys/stat.h>
#include <thread>
int main(int c, char** v) {
    localsend::Peer p; p.alias = "test"; p.ip = v[1]; p.port = std::uint16_t(std::atoi(v[2])); p.protocol = v[3]; p.fingerprint = v[4];
    std::vector<localsend::SendFile> files; for (int i = 6; i < c; ++i) { struct stat s{}; stat(v[i], &s); std::string n = v[i]; files.push_back({n, n.substr(n.rfind('/') + 1), "application/octet-stream", std::uint64_t(s.st_size)}); }
    localsend::SendJob job; const int ms = std::atoi(v[5]);
    std::thread stop([&] { for (int i = 0; ms && i < ms / 10 && !job.finished; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10)); if (ms) job.cancel = true; });
    const auto t0 = std::chrono::steady_clock::now(); localsend::sendFiles(p, files, "Nintendo Switch", "ABC", job); job.finished = true; stop.join();
    static const char* n[] = {"Asking", "Sending", "Done", "Declined", "Busy", "Failed", "Cancelled", "Untrusted", "Pin"};
    std::printf("=> %s %llu/%llu %s (%lld ms)\n", n[int(job.state.load())], (unsigned long long)job.done, (unsigned long long)job.total, job.error.c_str(), (long long)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count());
    return 0; }
