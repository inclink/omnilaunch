#include "core/IconPack.hpp"

#include "core/DebugLog.hpp"

#include <nlohmann/json.hpp>
#include <nxui/core/Renderer.hpp>
#include <nxui/core/Texture.hpp>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <mutex>

namespace iconpack {

namespace {
std::mutex g_mutex;
std::string g_activeId;
std::string g_activeDir;

bool regularFile(const std::string& path) {
    std::error_code ec;
    return std::filesystem::is_regular_file(path, ec);
}

#ifdef SWITCHU_HOMEBREW
constexpr const char* kSdIcons = nullptr;
#else
constexpr const char* kSdIcons = "sdmc:/switch/OmniLaunch/icons/";
#endif
} // namespace

bool safeId(const std::string& id) {
    if (id.size() < 2 || id.size() > 64)
        return false;
    for (unsigned char ch : id)
        if (!std::islower(ch) && !std::isdigit(ch) && ch != '-' && ch != '_')
            return false;
    return true;
}

std::string installPath(const std::string& id) {
    return std::string(kRoot) + "/" + id;
}

void setActive(const std::string& id) {
    std::string dir;
    if (safeId(id)) {
        std::error_code ec;
        const std::string candidate = installPath(id);
        if (std::filesystem::is_directory(candidate, ec))
            dir = candidate;
        else
            DebugLog::log("[icon-pack] '%s' is not installed; using built-in icons", id.c_str());
    }
    std::lock_guard<std::mutex> lk(g_mutex);
    const std::string newId = dir.empty() ? std::string() : id;
    if (newId == g_activeId && dir == g_activeDir)
        return;
    g_activeId = newId;
    g_activeDir = dir;
    DebugLog::log("[icon-pack] active=%s", newId.empty() ? "<built-in>" : newId.c_str());
}

std::string activeDir() {
    std::lock_guard<std::mutex> lk(g_mutex);
    return g_activeDir;
}

std::string resolve(const std::string& fileName, const std::string& fallbackPath) {
    const std::string dir = activeDir();
    if (!dir.empty() && !fileName.empty() && fileName.find("..") == std::string::npos) {
        std::string candidate = dir + "/" + fileName;
        if (regularFile(candidate))
            return candidate;
    }
    return fallbackPath;
}

std::vector<std::string> candidates(const std::string& fileName) {
    std::vector<std::string> out;
    const std::string dir = activeDir();
    if (!dir.empty())
        out.push_back(dir + "/" + fileName);
    if (kSdIcons)
        out.push_back(std::string(kSdIcons) + fileName);
    out.push_back(std::string("romfs:/icons/") + fileName);
    return out;
}

} // namespace iconpack
