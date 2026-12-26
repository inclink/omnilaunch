#include "ImageCompleteness.hpp"
#include <nxui/core/ImageDecode.hpp>
#include <nxui/third_party/stb/stb_image.h>
#include "SteamGridDbManager.hpp"

#include "ArtworkCache.hpp"
#include "core/DebugLog.hpp"
#include "gallery/GameGalleryClient.hpp"
#include "themeshop/ThemeHttp.hpp"

#include <nxui/core/I18n.hpp>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <list>
#include <nlohmann/json.hpp>
#include <set>
#include <system_error>

namespace {

static SteamGridDbManager::PostMetadataRenameHookFn s_postMetaRenameHookFn = nullptr;

constexpr const char* kApiBase = "https://www.steamgriddb.com/api/v2";
constexpr int kMatcherVersion = SteamGridDbManager::kMatcherVersion;

bool looksLikeHttpsClockFailure(const std::string& error) {
    if (error.empty())
        return true;
    std::string lower = error;
    for (char& c : lower)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return lower.find("ssl") != std::string::npos
        || lower.find("tls") != std::string::npos
        || lower.find("certificate") != std::string::npos
        || lower.find("cert verify") != std::string::npos
        || lower.find("peer certificate") != std::string::npos
        || lower.find("certificate has expired") != std::string::npos
        || lower.find("https failed") != std::string::npos;
}

// Wrong console clocks break TLS to SteamGridDB (PoloNX #131) and used to surface as a blank
// picker error (empty curl what()). Point people at System clock sync.
std::string friendlySteamGridDbTransportError(const std::string& error) {
    if (!looksLikeHttpsClockFailure(error))
        return error.empty() ? "SteamGridDB search failed." : error;
    return nxui::I18n::instance().tr(
        "settings.steamgriddb.https_clock_hint",
        "HTTPS failed. If the console clock is wrong, fix it in Settings > System "
        "(Synchronize Clock via Internet, or set the date and time yourself).");
}

std::string titleDirectory(std::uint64_t titleId) {
    char id[17]{};
    std::snprintf(id, sizeof(id), "%016llX", static_cast<unsigned long long>(titleId));
    return std::string(SteamGridDbManager::kCacheRoot) + "/" + id;
}

std::string percentEncode(const std::string& value) {
    static constexpr char kHex[] = "0123456789ABCDEF";
    std::string out;
    out.reserve(value.size() * 2);
    for (unsigned char c : value) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out.push_back(static_cast<char>(c));
        } else {
            out.push_back('%');
            out.push_back(kHex[c >> 4]);
            out.push_back(kHex[c & 15]);
        }
    }
    return out;
}

std::string normalized(std::string value) {
    std::string out;
    out.reserve(value.size());
    for (unsigned char c : value) {
        if (c >= 128 || std::isalnum(c))
            out.push_back(c < 128 ? static_cast<char>(std::tolower(c)) : static_cast<char>(c));
    }
    return out;
}

std::set<std::string> titleTokens(const std::string& value) {
    std::set<std::string> tokens;
    std::string token;
    for (unsigned char c : value) {
        if (c >= 128 || std::isalnum(c)) {
            token.push_back(c < 128 ? static_cast<char>(std::tolower(c)) : static_cast<char>(c));
        } else if (!token.empty()) {
            tokens.insert(std::move(token));
            token.clear();
        }
    }
    if (!token.empty()) tokens.insert(std::move(token));
    return tokens;
}

float titleSimilarity(const std::string& requested, const std::string& candidate) {
    if (!requested.empty() && requested == candidate) return 1.f;
    const std::string a = normalized(requested);
    const std::string b = normalized(candidate);
    if (a.empty() || b.empty()) return 0.f;
    if (a == b) return 1.f;

    const auto aTokens = titleTokens(requested);
    const auto bTokens = titleTokens(candidate);
    if (aTokens.empty() || bTokens.empty()) return 0.f;

    int intersection = 0;
    for (const auto& token : aTokens)
        if (bTokens.count(token)) ++intersection;
    const int unionCount = static_cast<int>(aTokens.size() + bTokens.size()) - intersection;
    const int smallerCount = static_cast<int>(std::min(aTokens.size(), bTokens.size()));
    const float jaccard = unionCount > 0 ? static_cast<float>(intersection) / unionCount : 0.f;
    const float coverage = smallerCount > 0 ? static_cast<float>(intersection) / smallerCount : 0.f;

    // Containment helps with harmless edition/subtitle suffixes, but only when
    // the shorter normalized title still represents most of the longer one.
    const std::size_t shorter = std::min(a.size(), b.size());
    const std::size_t longer = std::max(a.size(), b.size());
    const bool contained = a.find(b) != std::string::npos || b.find(a) != std::string::npos;
    const float containmentRatio = longer > 0 ? static_cast<float>(shorter) / longer : 0.f;
    const float tokenScore = coverage * 0.65f + jaccard * 0.35f;
    return contained && containmentRatio >= 0.68f
        ? std::max(tokenScore, 0.84f)
        : tokenScore;
}

nlohmann::json apiData(const std::string& url, const std::list<std::string>& headers) {
    auto body = themeshop::http::getText(url, headers);
    auto json = nlohmann::json::parse(body);
    if (!json.value("success", false)) {
        std::string error = "SteamGridDB request failed";
        if (json.contains("errors") && json["errors"].is_array() && !json["errors"].empty())
            error = json["errors"].front().get<std::string>();
        throw std::runtime_error(error);
    }
    return json.value("data", nlohmann::json::array());
}

// This fork reaches SteamGridDB through its own gallery service, which needs no
// personal key. Upstream 1.2 talks to the public API directly and therefore
// requires one; keeping only that made artwork unavailable to every user who
// had not registered an account. The proxy is the default and the direct API is
// used only when the player has configured a key, which also unlocks logos: the
// proxy exposes searches, heroes and grids, and has no logo endpoint.
constexpr const char* kProxyBase = GameGalleryClient::kServiceUrl;

nlohmann::json proxyData(const std::string& url, const char* member,
                         const std::list<std::string>& headers) {
    auto body = themeshop::http::getText(url, headers);
    auto json = nlohmann::json::parse(body);
    const auto it = json.find(member);
    if (it == json.end() || !it->is_array())
        throw std::runtime_error("Artwork service response is invalid");
    return *it;
}

struct Backend {
    bool proxy = true;
    std::list<std::string> headers;
};

Backend makeBackend(const std::string& apiKey) {
    Backend backend;
    backend.proxy = apiKey.empty();
    backend.headers.push_back("Accept: application/json");
    if (!backend.proxy)
        backend.headers.push_front("Authorization: Bearer " + apiKey);
    return backend;
}

nlohmann::json searchGames(const Backend& backend, const std::string& query) {
    if (!backend.proxy)
        return apiData(std::string(kApiBase) + "/search/autocomplete/" + percentEncode(query),
                       backend.headers);
    return proxyData(std::string(kProxyBase) + "/v1/search?query=" + percentEncode(query),
                     "games", backend.headers);
}

nlohmann::json listArtwork(const Backend& backend, long long gameId,
                           SteamGridDbManager::ArtworkKind kind) {
    using ArtworkKind = SteamGridDbManager::ArtworkKind;
    if (!backend.proxy) {
        const char* endpoint = kind == ArtworkKind::Hero  ? "/heroes"
                             : kind == ArtworkKind::Logo  ? "/logos"
                             : kind == ArtworkKind::Cover ? "/grids" : "/icons";
        std::string url = std::string(kApiBase) + endpoint + "/game/" + std::to_string(gameId)
                        + "?nsfw=false&humor=false";
        if (kind == ArtworkKind::Cover)
            url += "&dimensions=600x900&types=static&mimes=image/png,image/jpeg";
        else if (kind != ArtworkKind::Icon)
            url += "&types=static";
        url += (kind == ArtworkKind::Hero || kind == ArtworkKind::Cover)
            ? "&mimes=image/png,image/jpeg" : "&mimes=image/png";
        return apiData(url, backend.headers);
    }
    if (kind == ArtworkKind::Logo)
        throw std::runtime_error("Logos need a SteamGridDB API key");
    const char* member = kind == ArtworkKind::Hero ? "heroes" : "grids";
    std::string url = std::string(kProxyBase) + "/v1/games/" + std::to_string(gameId) + "/"
                    + member;
    // Icons are drawn in a square tile, so ask the grid endpoint for the square
    // dimension instead of the default 600x900 portrait covers.
    if (kind == ArtworkKind::Icon)
        url += "?dimensions=1024x1024";
    else if (kind == ArtworkKind::Cover)
        url += "?dimensions=600x900";
    return proxyData(url, member, backend.headers);
}

std::string stripPackagingTags(std::string text) {
    auto eraseCaseInsensitive = [](std::string& s, const std::string& pat) {
        auto it = std::search(
            s.begin(), s.end(), pat.begin(), pat.end(),
            [](char ch1, char ch2) { return std::tolower((unsigned char)ch1) == std::tolower((unsigned char)ch2); });
        while (it != s.end()) {
            s.erase(it, it + pat.size());
            it = std::search(
                s.begin(), s.end(), pat.begin(), pat.end(),
                [](char ch1, char ch2) { return std::tolower((unsigned char)ch1) == std::tolower((unsigned char)ch2); });
        }
    };
    eraseCaseInsensitive(text, "(port)");
    eraseCaseInsensitive(text, "[port]");
    eraseCaseInsensitive(text, "(v0)");
    eraseCaseInsensitive(text, "[v0]");
    eraseCaseInsensitive(text, "(v1.0)");
    eraseCaseInsensitive(text, "(v1.0.0)");

    std::string out;
    bool lastSpace = true;
    for (char c : text) {
        if (std::isspace(static_cast<unsigned char>(c)) || c == '-') {
            if (!lastSpace && !out.empty()) {
                out.push_back(' ');
                lastSpace = true;
            }
        } else {
            out.push_back(c);
            lastSpace = false;
        }
    }
    if (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

[[maybe_unused]] bool cacheUsesCurrentMatcher(std::uint64_t titleId) {
    std::ifstream input(titleDirectory(titleId) + "/metadata.json");
    if (!input.is_open()) return false;
    try {
        nlohmann::json metadata;
        input >> metadata;
        const bool manuallySelected = metadata.contains("selectedHeroId")
                                   || metadata.contains("selectedLogoId")
                                   || metadata.contains("selectedCoverId")
                                   || metadata.contains("selectedIconId");
        return manuallySelected
            || metadata.value("matcherVersion", 0) == kMatcherVersion;
    } catch (...) {
        return false;
    }
}

[[maybe_unused]] bool artworkWasChosenByHand(std::uint64_t titleId) {
    std::ifstream input(titleDirectory(titleId) + "/metadata.json");
    if (!input.is_open()) return false;
    try {
        nlohmann::json metadata;
        input >> metadata;
        return metadata.contains("selectedHeroId")
            || metadata.contains("selectedLogoId")
            || metadata.contains("selectedCoverId")
            || metadata.contains("selectedIconId");
    } catch (...) {
        return false;
    }
}



[[maybe_unused]] void removeCachedArtwork(std::uint64_t titleId) {
    std::error_code ec;
    const std::string hero = SteamGridDbManager::heroPath(titleId);
    const std::string logo = SteamGridDbManager::logoPath(titleId);
    std::filesystem::remove(hero, ec);
    ec.clear();
    std::filesystem::remove(logo, ec);
    ec.clear();
    std::filesystem::remove(hero + ".1280x720.rgba-cache", ec);
    ec.clear();
    std::filesystem::remove(logo + ".640x180.rgba-cache", ec);
    ec.clear();
    std::filesystem::remove(titleDirectory(titleId) + "/metadata.json", ec);
}

const nlohmann::json* chooseImage(const nlohmann::json& images, bool portrait) {
    if (!images.is_array()) return nullptr;
    const nlohmann::json* best = nullptr;
    long bestScore = -1000000;
    for (const auto& image : images) {
        if (!image.is_object() || !image.contains("url")) continue;
        std::string url = image.value("url", std::string());
        std::string lowerUrl = url;
        std::transform(lowerUrl.begin(), lowerUrl.end(), lowerUrl.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        const std::size_t query = lowerUrl.find('?');
        if (query != std::string::npos) lowerUrl.resize(query);
        const bool supported = lowerUrl.ends_with(".png")
                            || lowerUrl.ends_with(".jpg")
                            || lowerUrl.ends_with(".jpeg");
        if (!supported) continue;
        const int w = image.value("width", 0);
        const int h = image.value("height", 0);
        const bool orientationOk = portrait ? (h > w) : (w >= h);
        const long score = image.value("score", 0L)
                         + image.value("upvotes", 0L)
                         - image.value("downvotes", 0L)
                         + (orientationOk ? 100000L : 0L);
        if (!best || score > bestScore) {
            best = &image;
            bestScore = score;
        }
    }
    return best;
}

std::vector<const nlohmann::json*> rankedImages(const nlohmann::json& images,
                                                bool requireLandscape) {
    std::vector<const nlohmann::json*> ranked;
    if (!images.is_array()) return ranked;
    for (const auto& image : images) {
        if (!image.is_object() || !image.contains("url")) continue;
        std::string url = image.value("url", std::string());
        std::transform(url.begin(), url.end(), url.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        const std::size_t query = url.find('?');
        if (query != std::string::npos) url.resize(query);
        if (!url.ends_with(".png") && !url.ends_with(".jpg") && !url.ends_with(".jpeg"))
            continue;
        const int w = image.value("width", 0);
        const int h = image.value("height", 0);
        if (w > 0 && h > 0 && !nxui::image::sizeAllowed(w, h, "candidate"))
            continue;
        if (requireLandscape && w > 0 && h > 0 && w < h)
            continue;
        ranked.push_back(&image);
    }
    std::stable_sort(ranked.begin(), ranked.end(), [](const auto* a, const auto* b) {
        const long scoreA = a->value("score", 0L) + a->value("upvotes", 0L)
                          - a->value("downvotes", 0L);
        const long scoreB = b->value("score", 0L) + b->value("upvotes", 0L)
                          - b->value("downvotes", 0L);
        return scoreA > scoreB;
    });
    return ranked;
}

static std::mutex s_metadataFileMutex;
static std::unordered_map<std::uint64_t, std::uint64_t> s_bindingGenerations;

static bool mutateMetadataLocked(std::uint64_t titleId, const std::function<bool(nlohmann::json&)>& mutator) {
    if (titleId == 0) return false;
    std::error_code ec;
    const std::string dir = titleDirectory(titleId);
    std::filesystem::create_directories(dir, ec);
    const std::string target = dir + "/metadata.json";
    const std::string bak = dir + "/metadata.json.bak";
    nlohmann::json metadata = nlohmann::json::object();
    {
        std::ifstream input(target);
        if (!input.is_open()) {
            input.open(bak);
        }
        if (input.is_open()) {
            try {
                nlohmann::json existing;
                input >> existing;
                if (existing.is_object()) metadata = std::move(existing);
            } catch (...) {}
        }
    }
    if (!mutator(metadata)) return false;
    static std::atomic<std::uint64_t> s_fileSeq{0};
    const std::string tmp = dir + "/metadata.json.tmp." + std::to_string(++s_fileSeq);
    {
        std::ofstream output(tmp, std::ios::trunc);
        if (!output.is_open()) return false;
        output << metadata.dump(2);
        output.flush();
        if (!output.good()) {
            output.close();
            std::filesystem::remove(tmp, ec);
            return false;
        }
    }
    // Rename existing target to .bak first if target exists, preventing data loss on FAT32 replacement
    const bool targetExists = std::filesystem::exists(target, ec);
    bool backupCreated = false;
    if (targetExists) {
        std::error_code bakEc;
        std::filesystem::remove(bak, bakEc);
        std::filesystem::rename(target, bak, bakEc);
        if (bakEc) {
            std::filesystem::remove(tmp, ec);
            return false;
        }
        backupCreated = true;
    }
    ec.clear();
    std::filesystem::rename(tmp, target, ec);
    if (ec) {
        if (backupCreated) {
            std::error_code rstEc;
            std::filesystem::rename(bak, target, rstEc);
        }
        std::filesystem::remove(tmp, ec);
        return false;
    }
    try {
        if (s_postMetaRenameHookFn) s_postMetaRenameHookFn();
    } catch (...) {}
    try {
        if (backupCreated) {
            std::error_code delBakEc;
            std::filesystem::remove(bak, delBakEc);
        }
    } catch (...) {}
    return true;
}

nlohmann::json readMetadata(std::uint64_t titleId) {
    if (titleId == 0) return nlohmann::json::object();
    std::lock_guard<std::mutex> lk(s_metadataFileMutex);
    const std::string target = titleDirectory(titleId) + "/metadata.json";
    const std::string bak = titleDirectory(titleId) + "/metadata.json.bak";
    std::ifstream input(target);
    if (!input.is_open()) {
        input.open(bak);
    }
    if (!input.is_open()) return nlohmann::json::object();
    try {
        nlohmann::json metadata;
        input >> metadata;
        return metadata.is_object() ? metadata : nlohmann::json::object();
    } catch (...) {
        return nlohmann::json::object();
    }
}

static bool stageWithBackupHelper(const std::string& stagedPath, const std::string& destination,
                                    SteamGridDbManager::ArtworkPublicationBackup& pub) {
    std::error_code ec;
    const std::string bak = destination + ".bak";
    const bool targetExists = std::filesystem::exists(destination, ec);
    pub.destination = destination;
    pub.bak = bak;
    pub.backupActive = false;
    pub.destinationPublished = false;

    if (targetExists) {
        std::error_code bakEc;
        std::filesystem::remove(bak, bakEc);
        std::filesystem::rename(destination, bak, bakEc);
        if (bakEc) {
            std::filesystem::remove(stagedPath, ec);
            return false; // Fail closed if backup cannot be established
        }
        pub.backupActive = true;
    }
    ec.clear();
    std::filesystem::rename(stagedPath, destination, ec);
    if (ec) {
        if (pub.backupActive) {
            std::error_code rstEc;
            std::filesystem::rename(bak, destination, rstEc);
            pub.backupActive = false;
        }
        std::filesystem::remove(stagedPath, ec);
        return false;
    }
    pub.destinationPublished = true;
    return true;
}

static bool stageAndRename(const std::string& stagedPath, const std::string& destination) {
    SteamGridDbManager::ArtworkPublicationBackup pub;
    if (!stageWithBackupHelper(stagedPath, destination, pub))
        return false;
    pub.commit();
    return true;
}

bool isValidImageBytes(const std::vector<std::uint8_t>& bytes) {
    if (bytes.size() < 8) return false;
    // PNG signature: 89 50 4E 47 0D 0A 1A 0A
    if (bytes[0] == 0x89 && bytes[1] == 'P' && bytes[2] == 'N' && bytes[3] == 'G' &&
        bytes[4] == 0x0D && bytes[5] == 0x0A && bytes[6] == 0x1A && bytes[7] == 0x0A) {
        return true;
    }
    // JPEG signature: FF D8 FF
    if (bytes[0] == 0xFF && bytes[1] == 0xD8 && bytes[2] == 0xFF) {
        return true;
    }
    // WebP signature: RIFF....WEBP
    if (bytes.size() >= 12 && bytes[0] == 'R' && bytes[1] == 'I' && bytes[2] == 'F' && bytes[3] == 'F' &&
        bytes[8] == 'W' && bytes[9] == 'E' && bytes[10] == 'B' && bytes[11] == 'P') {
        return true;
    }
    return false;
}

bool saveBytes(const std::string& path, const std::vector<std::uint8_t>& bytes) {
    if (bytes.empty() || !isValidImageBytes(bytes)) return false;
    static std::atomic<std::uint64_t> s_saveSeq{0};
    const std::string tmp = path + ".tmp." + std::to_string(++s_saveSeq);
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out.is_open()) return false;
        out.write(reinterpret_cast<const char*>(bytes.data()),
                  static_cast<std::streamsize>(bytes.size()));
        out.flush();
        if (!out.good()) {
            out.close();
            std::error_code rmEc;
            std::filesystem::remove(tmp, rmEc);
            return false;
        }
    }
    return stageAndRename(tmp, path);
}

[[maybe_unused]] bool fetchImage(const nlohmann::json& images, bool portrait,
                const std::string& path,
                const themeshop::http::ProgressCallback& onProgress = {}) {
    const auto* image = chooseImage(images, portrait);
    if (!image) return false;
    const std::string url = image->value("url", std::string());
    if (url.empty()) return false;
    return saveBytes(path, themeshop::http::getBytes(url, {}, onProgress));
}

std::vector<std::string> orderedTitleTokens(const std::string& value) {
    std::vector<std::string> tokens;
    std::string token;
    for (unsigned char c : value) {
        if (c >= 128 || std::isalnum(c)) {
            token.push_back(c < 128 ? static_cast<char>(std::tolower(c)) : static_cast<char>(c));
        } else if (!token.empty()) {
            tokens.push_back(std::move(token));
            token.clear();
        }
    }
    if (!token.empty()) tokens.push_back(std::move(token));
    return tokens;
}

std::string romanToNumber(const std::string& tok) {
    if (tok == "viii") return "8";
    if (tok == "vii") return "7";
    if (tok == "vi") return "6";
    if (tok == "iv") return "4";
    if (tok == "v") return "5";
    if (tok == "iii") return "3";
    if (tok == "ii") return "2";
    if (tok == "ix") return "9";
    return "";
}

} // namespace

void SteamGridDbManager::ArtworkPublicationBackup::commit() {
    destinationPublished = false; // Disarm RAII rollback FIRST
    try {
        if (backupActive) {
            std::error_code ec;
            std::filesystem::remove(bak, ec);
            backupActive = false;
        }
    } catch (...) {}
    try {
        steamgriddb::artwork::clearRefused(destination);
    } catch (...) {}
}

static SteamGridDbManager::AllocRefusalCounterFn s_allocRefusalsFn = nullptr;
static SteamGridDbManager::MetadataRefusalHookFn s_metaRefusalHookFn = nullptr;

unsigned SteamGridDbManager::sampleAllocRefusals() {
    if (s_allocRefusalsFn) return s_allocRefusalsFn();
    return nxui::image::allocRefusals();
}

SteamGridDbManager::ArtworkStatus SteamGridDbManager::probeArtwork(const std::string& path, ArtworkKind kind) {
    if (path.empty()) return ArtworkStatus::Missing;
    std::error_code ec;
    const bool exists = std::filesystem::exists(path, ec);
    if (ec) {
        return ArtworkStatus::Deferred;
    }
    if (!exists) {
        return ArtworkStatus::Missing;
    }

    const bool isReg = std::filesystem::is_regular_file(path, ec);
    if (ec) return ArtworkStatus::Deferred;
    if (!isReg) return ArtworkStatus::Invalid;

    const auto sz = std::filesystem::file_size(path, ec);
    if (ec) return ArtworkStatus::Deferred;

    // Stable 0-byte check
    if (sz == 0) {
        std::FILE* f = std::fopen(path.c_str(), "rb");
        if (!f) return ArtworkStatus::Deferred;
        std::fseek(f, 0, SEEK_END);
        const long endPos = std::ftell(f);
        unsigned char dummy = 0;
        const std::size_t n = std::fread(&dummy, 1, 1, f);
        const bool err = (std::ferror(f) != 0);
        std::fclose(f);
        if (endPos == 0 && n == 0 && !err) {
            return ArtworkStatus::Invalid;
        }
        return ArtworkStatus::Deferred;
    }

    // Work / policy bound (walker limit)
    if (sz > steamgriddb::completeness::kMaxFileBytes) {
        return ArtworkStatus::Deferred;
    }

    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) {
        return ArtworkStatus::Deferred;
    }

    // 1. Structural completeness walk
    unsigned char head[8] = {};
    const std::size_t headRead = std::fread(head, 1, sizeof(head), f);
    if (headRead != (sz < sizeof(head) ? static_cast<std::size_t>(sz) : sizeof(head))) {
        std::fclose(f);
        return ArtworkStatus::Deferred;
    }
    const steamgriddb::completeness::Container container = steamgriddb::completeness::sniff(head, headRead);
    const steamgriddb::completeness::Completeness comp = steamgriddb::completeness::structure(f, container, sz);

    if (comp == steamgriddb::completeness::Completeness::Truncated || comp == steamgriddb::completeness::Completeness::Malformed) {
        std::fclose(f);
        return ArtworkStatus::Invalid;
    }
    if (comp == steamgriddb::completeness::Completeness::Unknown) {
        std::fclose(f);
        return ArtworkStatus::Deferred;
    }

    // 2. Header probe with allocation refusal telemetry seam
    std::rewind(f);
    int width = 0, height = 0, channels = 0;
    const unsigned refusalsBefore = sampleAllocRefusals();
    const int stbiOk = stbi_info_from_file(f, &width, &height, &channels);
    const unsigned refusalsAfter = sampleAllocRefusals();
    std::fclose(f);

    if (refusalsAfter != refusalsBefore) {
        return ArtworkStatus::Deferred;
    }

    if (!stbiOk || width <= 0 || height <= 0) {
        return ArtworkStatus::Invalid;
    }

    const char* tag = (kind == ArtworkKind::Hero) ? "hero"
                    : (kind == ArtworkKind::Logo) ? "logo"
                    : (kind == ArtworkKind::Cover) ? "cover"
                    : (kind == ArtworkKind::Icon) ? "icon" : "artwork";

    if (!nxui::image::sizeAllowed(width, height, tag)) {
        return ArtworkStatus::Invalid;
    }

    return ArtworkStatus::Valid;
}

bool SteamGridDbManager::mutateMetadata(std::uint64_t titleId, const std::function<bool(nlohmann::json&)>& mutator) {
    std::lock_guard<std::mutex> lk(s_metadataFileMutex);
    return mutateMetadataLocked(titleId, mutator);
}

bool SteamGridDbManager::mutateMetadataIfGeneration(std::uint64_t titleId, std::uint64_t expectedGeneration,
                                                   const std::function<bool(nlohmann::json&)>& mutator,
                                                   bool advanceGeneration) {
    if (titleId == 0) return false;
    std::lock_guard<std::mutex> lk(s_metadataFileMutex);
    auto it = s_bindingGenerations.find(titleId);
    const std::uint64_t currentGen = (it != s_bindingGenerations.end()) ? it->second : 1ULL;
    if (expectedGeneration != 0 && currentGen != expectedGeneration) {
        return false;
    }
    if (s_metaRefusalHookFn && s_metaRefusalHookFn(titleId)) {
        return false;
    }
    if (advanceGeneration) {
        s_bindingGenerations[titleId] = currentGen + 1;
    }
    return mutateMetadataLocked(titleId, mutator);
}

std::uint64_t SteamGridDbManager::currentBindingGeneration(std::uint64_t titleId) {
    if (titleId == 0) return 0;
    std::lock_guard<std::mutex> lk(s_metadataFileMutex);
    auto it = s_bindingGenerations.find(titleId);
    if (it == s_bindingGenerations.end()) {
        s_bindingGenerations[titleId] = 1ULL;
        return 1ULL;
    }
    return it->second;
}

std::uint64_t SteamGridDbManager::advanceBindingGeneration(std::uint64_t titleId) {
    if (titleId == 0) return 0;
    TitleGuard titleGuard(titleId);
    std::lock_guard<std::mutex> lk(s_metadataFileMutex);
    auto it = s_bindingGenerations.find(titleId);
    std::uint64_t gen = (it != s_bindingGenerations.end()) ? it->second + 1 : 2ULL;
    s_bindingGenerations[titleId] = gen;
    return gen;
}


std::string SteamGridDbManager::expandQueryAlias(const std::string& query) {
    const std::string cleaned = stripPackagingTags(query);
    const std::string norm = normalized(cleaned);
    static const std::unordered_map<std::string, std::string> kAliases = {
        {"gtav", "Grand Theft Auto V"},
        {"gta5", "Grand Theft Auto V"},
        {"gtaiv", "Grand Theft Auto IV"},
        {"gta4", "Grand Theft Auto IV"},
        {"gtasa", "Grand Theft Auto: San Andreas"},
        {"gtavc", "Grand Theft Auto: Vice City"},
        {"gtaiii", "Grand Theft Auto III"},
        {"gta3", "Grand Theft Auto III"},
        {"gta", "Grand Theft Auto"},
        {"forzahorizon1", "Forza Horizon"},
        {"callofduty4", "Call of Duty 4: Modern Warfare"},
        {"cod4", "Call of Duty 4: Modern Warfare"},
        {"simpsonshitrun", "The Simpsons: Hit & Run"},
        {"simpsonshitandrun", "The Simpsons: Hit & Run"},
        {"sm64render96", "Super Mario 64 Render96"},
        {"supermario64render96", "Super Mario 64 Render96"},
        {"needforspeedunderground2", "Need for Speed: Underground 2"},
        {"nfsu2", "Need for Speed: Underground 2"},
        {"shadowofthecolossus", "Shadow of the Colossus"},
        {"botw", "The Legend of Zelda: Breath of the Wild"},
        {"totk", "The Legend of Zelda: Tears of the Kingdom"},
        {"smb", "Super Mario Bros."},
        {"smw", "Super Mario World"},
        {"sm64", "Super Mario 64"},
        {"smo", "Super Mario Odyssey"},
        {"mk8", "Mario Kart 8"},
        {"mk8d", "Mario Kart 8 Deluxe"},
        {"gow", "God of War"},
        {"rdr2", "Red Dead Redemption 2"},
        {"rdr", "Red Dead Redemption"},
        {"re4", "Resident Evil 4"},
        {"re2", "Resident Evil 2"},
        {"re3", "Resident Evil 3"},
        {"re", "Resident Evil"},
        {"mgs", "Metal Gear Solid"},
        {"mgs3", "Metal Gear Solid 3"},
        {"ffvii", "Final Fantasy VII"},
        {"ff7", "Final Fantasy VII"},
        {"ffx", "Final Fantasy X"},
        {"ff10", "Final Fantasy X"},
        {"ff", "Final Fantasy"},
        {"pkmn", "Pokemon"},
        {"zelda", "The Legend of Zelda"},
        {"tf2", "Team Fortress 2"},
        {"csgo", "Counter-Strike: Global Offensive"},
        {"cs2", "Counter-Strike 2"},
        {"acnh", "Animal Crossing: New Horizons"},
        {"ssbu", "Super Smash Bros. Ultimate"}
    };
    auto it = kAliases.find(norm);
    if (it != kAliases.end()) return it->second;
    if (!cleaned.empty() && cleaned != query) return cleaned;
    return {};
}


SteamGridDbManager::~SteamGridDbManager() {
    cancelAndWait();
}

SteamGridDbManager::BrowseResult SteamGridDbManager::browse(
    const std::string& apiKey, std::uint64_t titleId, const std::string& title,
    const std::string& query, ArtworkKind kind, const std::string& fallbackQuery) {
    BrowseResult result;
    result.titleId = titleId;
    result.title = title;
    result.query = query.empty() ? title : query;
    result.kind = kind;
    result.bindingGeneration = currentBindingGeneration(titleId);
    if (titleId == 0 || result.query.empty() || kind == ArtworkKind::None) {
        result.error = "Invalid SteamGridDB search";
        return result;
    }

    const Backend backend = makeBackend(apiKey);
    try {
        const long long existingId = resolvedGameId(titleId, result.query);
        if (existingId > 0) {
            result.gameId = existingId;
            const auto images = listArtwork(backend, existingId, kind);
            const auto ranked = rankedImages(images, kind == ArtworkKind::Hero);
            constexpr std::size_t kMaxCandidates = 18;
            for (std::size_t i = 0; i < ranked.size() && result.candidates.size() < kMaxCandidates; ++i) {
                Candidate candidate;
                candidate.id = ranked[i]->value("id", 0LL);
                candidate.url = ranked[i]->value("url", std::string());
                candidate.thumbnailUrl = ranked[i]->value("thumb", candidate.url);
                candidate.width = ranked[i]->value("width", 0);
                candidate.height = ranked[i]->value("height", 0);
                candidate.gameId = existingId;
                candidate.matchScore = 1.0f;
                if (!candidate.url.empty()) {
                    result.candidates.push_back(std::move(candidate));
                }
            }
            if (!result.candidates.empty()) {
                result.success = true;
                return result;
            }
        }

        std::vector<std::string> searchQueries;
        const std::string alias = expandQueryAlias(result.query);
        if (!alias.empty() && alias != result.query) {
            searchQueries.push_back(alias);
        }
        searchQueries.push_back(result.query);
        if (!fallbackQuery.empty() && fallbackQuery != result.query && fallbackQuery != alias) {
            const std::string fbAlias = expandQueryAlias(fallbackQuery);
            if (!fbAlias.empty() && fbAlias != fallbackQuery) {
                searchQueries.push_back(fbAlias);
            }
            searchQueries.push_back(fallbackQuery);
        }

        nlohmann::json allGames = nlohmann::json::array();
        std::set<long long> seenGameIds;
        for (const auto& q : searchQueries) {
            try {
                const auto games = searchGames(backend, q);
                if (games.is_array()) {
                    for (const auto& g : games) {
                        if (!g.is_object() || !g.contains("id")) continue;
                        long long gid = g.at("id").get<long long>();
                        if (seenGameIds.insert(gid).second) {
                            allGames.push_back(g);
                        }
                    }
                }
            } catch (...) {
            }
            if (!allGames.empty()) break;
        }

        if (allGames.empty()) {
            throw std::runtime_error("No games found for '" + result.query + "'");
        }

        struct ScoredGame {
            long long id = 0;
            std::string name;
            float score = 0.f;
        };
        std::vector<ScoredGame> scored;
        const auto queryTokens = titleTokens(result.query);
        const auto aliasTokens = !alias.empty() ? titleTokens(alias) : std::set<std::string>{};

        for (const auto& g : allGames) {
            if (!g.is_object() || !g.contains("id")) continue;
            std::string gname = g.value("name", std::string());
            long long gid = g.at("id").get<long long>();
            float s = titleSimilarity(result.query, gname);
            if (!alias.empty()) {
                s = std::max(s, titleSimilarity(alias, gname));
            }
            const auto gTokens = titleTokens(gname);
            if (!queryTokens.empty() && !gTokens.empty()) {
                int matched = 0;
                for (const auto& qt : queryTokens) {
                    if (gTokens.count(qt)) ++matched;
                }
                if (matched == static_cast<int>(queryTokens.size())) {
                    s = std::max(s, 0.82f);
                }
            }
            if (!aliasTokens.empty() && !gTokens.empty()) {
                int matched = 0;
                for (const auto& at : aliasTokens) {
                    if (gTokens.count(at)) ++matched;
                }
                if (matched == static_cast<int>(aliasTokens.size())) {
                    s = std::max(s, 0.88f);
                }
            }
            if (g.value("verified", false) && s < 1.f) {
                s = std::min(1.f, s + 0.02f);
            }
            scored.push_back({gid, std::move(gname), s});
        }

        std::sort(scored.begin(), scored.end(), [](const ScoredGame& a, const ScoredGame& b) {
            return a.score > b.score;
        });

        constexpr std::size_t kMaxCandidates = 18;
        for (const auto& sg : scored) {
            if (result.candidates.size() >= kMaxCandidates) break;
            if (!result.candidates.empty() && sg.score < 0.35f) break;

            try {
                const auto images = listArtwork(backend, sg.id, kind);
                const auto ranked = rankedImages(images, kind == ArtworkKind::Hero);
                for (std::size_t i = 0; i < ranked.size() && result.candidates.size() < kMaxCandidates; ++i) {
                    Candidate candidate;
                    candidate.id = ranked[i]->value("id", 0LL);
                    candidate.url = ranked[i]->value("url", std::string());
                    candidate.thumbnailUrl = ranked[i]->value("thumb", candidate.url);
                    candidate.width = ranked[i]->value("width", 0);
                    candidate.height = ranked[i]->value("height", 0);
                    candidate.gameId = sg.id;
                    candidate.gameName = sg.name;
                    candidate.matchScore = sg.score;
                    if (!candidate.url.empty()) {
                        result.candidates.push_back(std::move(candidate));
                    }
                }
                if (result.gameId == 0) {
                    result.gameId = sg.id;
                    result.gameName = sg.name;
                    result.matchScore = sg.score;
                }
            } catch (...) {
            }
        }

        if (result.candidates.empty()) {
            throw std::runtime_error("No artwork available for '" + result.query + "'");
        }
        result.success = true;
    } catch (const std::exception& ex) {
        result.error = friendlySteamGridDbTransportError(ex.what() ? ex.what() : "");
        DebugLog::log("[steamgriddb] browse failed");
    }
    return result;
}

void SteamGridDbManager::wait() {
    if (m_task.valid()) m_task.wait();
}

void SteamGridDbManager::cancelAndWait() {
    m_cancelRequested.store(true);
    wait();
}

std::string SteamGridDbManager::heroPath(std::uint64_t titleId) {
    return titleDirectory(titleId) + "/hero.img";
}

std::string SteamGridDbManager::logoPath(std::uint64_t titleId) {
    return titleDirectory(titleId) + "/logo.img";
}

std::string SteamGridDbManager::iconPath(std::uint64_t titleId) {
    return titleDirectory(titleId) + "/icon.img";
}

std::string SteamGridDbManager::coverPath(std::uint64_t titleId) {
    char hex[17];
    std::snprintf(hex, sizeof(hex), "%016llX", static_cast<unsigned long long>(titleId));
    return std::string("sdmc:/config/OmniLaunch/covers/") + hex + ".jpg";
}

long long SteamGridDbManager::resolvedGameId(std::uint64_t titleId, const std::string& currentQuery) {
    if (titleId == 0) return 0;
    nlohmann::json metadata = readMetadata(titleId);
    if (metadata.empty() || metadata.value("matcherVersion", 0) != kMatcherVersion) return 0;
    const long long gameId = metadata.value("steamGridDbGameId", 0LL);
    if (gameId <= 0) return 0;
    if (gameId == 5256990LL) {
        // ID 5256990 is specifically the "Grand Theft Auto IV: San Andreas (mod)".
        // It must NEVER match the GTA IV application (titleId 0x05FEED3C1FEC3000ULL).
        if (titleId == 0x05FEED3C1FEC3000ULL) return 0;
        if (currentQuery.empty()) return 0;
        // Require explicit whole word "mod" in title tokens to accept 5256990
        const auto qTokens = titleTokens(currentQuery);
        if (!qTokens.count("mod")) {
            return 0;
        }
    }
    if (!currentQuery.empty()) {
        const std::string boundTitle = metadata.value("steamGridDbQuery", std::string());
        if (boundTitle.empty() || normalized(boundTitle) != normalized(currentQuery)) {
            return 0;
        }
    }
    return gameId;
}

bool SteamGridDbManager::isLogoMetadataCompatible(std::uint64_t titleId, long long canonicalGameId,
                                                 const nlohmann::json& meta) {
    if (meta.empty()) {
        return true;
    }
    const long long targetGameId = canonicalGameId > 0 ? canonicalGameId : meta.value("steamGridDbGameId", 0LL);
    if (titleId == 0x05FEED3C1FEC3000ULL || targetGameId == 1361LL) {
        if (meta.value("selectedLogoId", 0LL) == 1577LL) {
            return false;
        }
    }
    if (targetGameId > 0 && meta.contains("logoGameId")) {
        const long long lGid = meta.value("logoGameId", 0LL);
        if (lGid > 0 && lGid != targetGameId) {
            return false;
        }
    }
    return true;
}

bool SteamGridDbManager::isLogoValidForGame(std::uint64_t titleId, long long canonicalGameId) {
    if (titleId == 0) return false;
    const std::string logo = logoPath(titleId);
    if (probeArtwork(logo, ArtworkKind::Logo) != ArtworkStatus::Valid) {
        return false;
    }
    nlohmann::json meta = readMetadata(titleId);
    return isLogoMetadataCompatible(titleId, canonicalGameId, meta);
}

std::string SteamGridDbManager::validLogoPath(std::uint64_t titleId) {
    if (titleId == 0) return {};
    const long long canonicalGameId = resolvedGameId(titleId);
    if (!isLogoValidForGame(titleId, canonicalGameId)) return {};
    return logoPath(titleId);
}

SteamGridDbManager::KeyCheck SteamGridDbManager::checkKey(const std::string& apiKey) {
    if (apiKey.empty())
        return KeyCheck::Bad;
    try {
        (void)apiData(std::string(kApiBase) + "/search/autocomplete/zelda", makeBackend(apiKey).headers);
        return KeyCheck::Good;
    } catch (const themeshop::http::HttpError& e) {
        DebugLog::log("[sgdb] key check: HTTP %ld", e.code()); // never the key
        return e.code() == 401 || e.code() == 403 ? KeyCheck::Bad : KeyCheck::Offline;
    } catch (const std::exception& e) {
        DebugLog::log("[sgdb] key check: %s", e.what());
        return KeyCheck::Offline;
    } catch (...) {
        return KeyCheck::Offline;
    }
}
