#include "net/NetUtil.hpp"

#include <cstring>

namespace net {

namespace {
char lower(char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; }
} // namespace

bool parseUrl(std::string_view url, UrlParts& out) {
    out = {};
    const std::size_t sep = url.find("://");
    if (sep == std::string_view::npos || sep == 0)
        return false;
    for (char c : url.substr(0, sep))
        out.scheme.push_back(lower(c));
    int defaultPort = 0;
    if (out.scheme == "http" || out.scheme == "ws") defaultPort = 80;
    else if (out.scheme == "https" || out.scheme == "wss") defaultPort = 443;
    else return false;

    std::string_view rest = url.substr(sep + 3);
    const std::size_t end = rest.find_first_of("/?#");
    std::string_view authority = rest.substr(0, end);
    if (authority.find('@') != std::string_view::npos)
        return false; // credentials in URLs are never sent
    const std::size_t colon = authority.rfind(':');
    std::string_view host = authority;
    out.port = defaultPort;
    if (colon != std::string_view::npos) {
        host = authority.substr(0, colon);
        std::string_view portText = authority.substr(colon + 1);
        if (portText.empty() || portText.size() > 5)
            return false;
        int port = 0;
        for (char c : portText) {
            if (c < '0' || c > '9')
                return false;
            port = port * 10 + (c - '0');
        }
        if (port <= 0 || port > 65535)
            return false;
        out.port = port;
    }
    if (host.empty())
        return false;
    for (char c : host)
        out.host.push_back(lower(c));
    if (end == std::string_view::npos) {
        out.target = "/";
    } else {
        std::string_view tail = rest.substr(end);
        const std::size_t hash = tail.find('#');
        tail = tail.substr(0, hash);
        out.target = (tail.empty() || tail[0] != '/') ? "/" + std::string(tail) : std::string(tail);
    }
    return true;
}

std::string hostOf(std::string_view url) {
    UrlParts parts;
    return parseUrl(url, parts) ? parts.host : std::string();
}

} // namespace net
