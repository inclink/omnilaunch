#include "core/UpdateSource.hpp"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cstdio>

namespace updates {

namespace {
constexpr const char* kAsset = "OmniLaunch.zip"; // what switch.yml publishes

bool isSha256(const std::string& s) { return s.size() == 64 && s.find_first_not_of("0123456789abcdef") == std::string::npos; }

Reply ask(const Get& get, const std::string& base, const std::string& path, const std::string& code) {
    std::vector<std::string> headers{"Accept: application/vnd.github+json", "User-Agent: Prisma-HOME"};
    if (code.empty()) headers.push_back("X-GitHub-Api-Version: 2022-11-28");
    else headers.push_back("X-Prisma-Code: " + code); // only ever to the service
    return get(base + path, headers);
}

Latest read(const Reply& r) {
    Latest out;
    if (!r.error.empty() || r.status != 200) {
        out.error = !r.error.empty() ? r.error : "HTTP " + std::to_string(r.status);
        return out;
    }
    const auto json = nlohmann::json::parse(r.body, nullptr, false);
    const auto text = [](const nlohmann::json& j, const char* key) {
        return j.is_object() && j.contains(key) && j[key].is_string() ? j[key].get<std::string>() : std::string();
    };
    out.build = buildOfTag(text(json, "tag_name"));
    out.title = text(json, "name");
    if (json.is_object() && json.contains("assets") && json["assets"].is_array())
        for (const auto& asset : json["assets"]) {
            if (text(asset, "name") != kAsset) continue; // no other file will do
            out.url = text(asset, "browser_download_url");
            if (asset.contains("size") && asset["size"].is_number_unsigned()) out.size = asset["size"].get<std::uint64_t>();
            out.sha = text(asset, "digest");
            if (out.sha.rfind("sha256:", 0) == 0) out.sha.erase(0, 7);
            std::transform(out.sha.begin(), out.sha.end(), out.sha.begin(), [](unsigned char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : static_cast<char>(c); });
            break;
        }
    if (out.build <= 0 || out.url.empty()) out.error = "no build in the latest release";
    else if (!isSha256(out.sha)) out.error = "the latest release has no checksum"; // nothing to check the download against
    else out.state = Latest::State::Found;
    return out;
}
} // namespace

std::string cleanCode(const std::string& typed) {
    std::string out;
    for (const char c : typed) {
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) out.push_back(c);
        else if (c >= 'A' && c <= 'Z') out.push_back(static_cast<char>(c + 32));
    }
    return out;
}

std::string readCode(const std::string& file) {
    char text[200] = {};
    if (std::FILE* f = std::fopen(file.c_str(), "rb")) {
        text[std::fread(text, 1, sizeof(text) - 1, f)] = 0;
        std::fclose(f);
    }
    const std::string code = cleanCode(text);
    return code.size() >= kCodeLeast ? code : std::string();
}

bool writeCode(const std::string& code, const std::string& file) {
    std::FILE* f = std::fopen(file.c_str(), "wb");
    if (!f) return false;
    const bool ok = std::fputs((code + "\n").c_str(), f) >= 0;
    return std::fclose(f) == 0 && ok;
}

int buildOfTag(const std::string& tag) {
    // "b123" (or "build-123"): the digits.
    int n = 0;
    bool any = false;
    for (const char c : tag) {
        if (c >= '0' && c <= '9') {
            n = std::min(100000000, n * 10 + (c - '0'));
            any = true;
        } else if (any) {
            break;
        }
    }
    return n;
}

Latest latest(const Get& get, const std::string& code, int installed, const std::string& server, const std::string& open) {
    Latest mine;
    if (code.empty()) {
        mine.state = Latest::State::NeedsCode;
    } else {
        const Reply r = ask(get, server, "/latest", code);
        mine = read(r);
        if (mine.state == Latest::State::Found) return mine;
        if (r.status == 401) mine.state = Latest::State::WrongCode;
        if (r.error == "offline" || r.error == "cancelled") return mine;
    }
    Latest old = read(ask(get, open, "/releases/latest", {}));
    return old.state == Latest::State::Found && old.build > installed ? old : mine;
}

Reply releases(const Get& get, const std::string& code, const std::string& server, const std::string& open) {
    if (!code.empty())
        if (Reply r = ask(get, server, "/releases", code); r.error.empty() && r.status == 200) return r;
    return ask(get, open, "/releases?per_page=6", {});
}

} // namespace updates
