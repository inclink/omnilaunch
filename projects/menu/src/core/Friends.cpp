#include "core/Friends.hpp"
#include "core/OnlineRooms.hpp"
#include <cstdio>
#include <cstring>

namespace online {

namespace {
// No I, O, 0 or 1: they are mistaken for others when read aloud.
constexpr char kSet[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
constexpr std::size_t kLength = 8, kTag = 4;
bool in(char c) { return c != '\0' && std::strchr(kSet, c) != nullptr; }
} // namespace

std::string makeCode(std::uint64_t random) {
    std::string s;
    for (std::size_t i = 0; i < kLength; ++i, random >>= 5) s += kSet[random & 31];
    return s;
}

std::string readCode(const std::string& typed) {
    std::string s;
    for (char c : typed) {
        if (c == ' ' || c == '-' || c == '#') continue;
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
        if (!in(c)) return {};
        s += c;
    }
    return s.size() == kLength ? s : std::string();
}

std::string showCode(const std::string& code) {
    return code.size() == kLength ? code.substr(0, kTag) + "-" + code.substr(kTag) : code;
}

std::string roomCode(const std::string& code) {
    std::uint32_t h = 2166136261u;
    for (const char c : code) h = (h ^ static_cast<unsigned char>(c)) * 16777619u;
    char out[8];
    std::snprintf(out, sizeof(out), "%04u", static_cast<unsigned>((h ^ (h >> 16)) % 10000u));
    return out;
}

std::string roomName(const std::string& name, const std::string& code) {
    if (code.size() != kLength) return name;
    std::size_t n = name.size();
    if (n > 25) {
        n = 25;
        while (n > 0 && (static_cast<unsigned char>(name[n]) & 0xC0) == 0x80) --n;
    }
    return name.substr(0, n) + " #" + code.substr(0, kTag);
}

std::string plainName(const std::string& host, std::string* tag) {
    if (tag) tag->clear();
    if (host.size() < kTag + 2) return host;
    const std::size_t at = host.size() - kTag - 2;
    if (host[at] != ' ' || host[at + 1] != '#') return host;
    for (std::size_t i = at + 2; i < host.size(); ++i)
        if (!in(host[i])) return host;
    if (tag) *tag = host.substr(at + 2);
    return host.substr(0, at);
}

const Friend* friendOf(const std::vector<Friend>& all, const Room& room) {
    std::string tag;
    plainName(room.host, &tag);
    if (tag.empty()) return nullptr;
    for (const Friend& f : all)
        if (f.code.compare(0, kTag, tag) == 0) return &f;
    return nullptr;
}

std::string pack(const Friend& f) { return f.code + " " + f.name; }

bool unpack(const std::string& s, Friend& out) {
    if (s.size() < kLength + 1 || s[kLength] != ' ') return false;
    out.code = readCode(s.substr(0, kLength));
    out.name = s.substr(kLength + 1);
    return !out.code.empty();
}

} // namespace online
