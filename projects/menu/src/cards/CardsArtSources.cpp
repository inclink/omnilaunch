#include <nxui/core/ImageDecode.hpp>
#include <nxui/core/I18n.hpp>
#include <nxui/third_party/stb/stb_image.h>
#include "cards/CardsArtSources.hpp"

#include "cards/CardsArt.hpp"
#include "cards/CardsCatalog.hpp"
#include "cards/GameTdbIndex.hpp"
#include "cards/RetroSystems.hpp"
#include "core/DebugLog.hpp"
#include "core/GridModel.hpp"
#include "steamgriddb/ArtworkCache.hpp"
#include "steamgriddb/ImageCompleteness.hpp"

#include <nlohmann/json.hpp>
#include <sys/stat.h>
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>

namespace cards {

namespace {

constexpr const char* kCoversDir = "sdmc:/config/OmniLaunch/covers";
constexpr const char* kSgdbDir = "sdmc:/config/OmniLaunch/steamgriddb";
std::atomic<std::uint64_t> s_tempCounter{0};

[[maybe_unused]] bool isRegularFile(const std::string& path) {
    struct stat st{};
    return !path.empty() && stat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode);
}

bool isPictureData(std::string_view data) {
    if (data.size() < 64)
        return false;
    const auto b0 = static_cast<unsigned char>(data[0]);
    const auto b1 = static_cast<unsigned char>(data[1]);
    const bool isJpeg = (b0 == 0xFF && b1 == 0xD8);
    const bool isPng = (data.size() > 8 && data[1] == 'P' && data[2] == 'N' && data[3] == 'G');
    return isJpeg || isPng;
}

bool isPictureData(const std::vector<std::uint8_t>& bytes) {
    if (bytes.size() < 64)
        return false;
    return isPictureData(std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()));
}

bool atomicStageWithBackup(const std::string& destPath, const std::vector<std::uint8_t>& bytes,
                           SteamGridDbManager::ArtworkPublicationBackup& pub) {
    if (destPath.empty() || bytes.empty())
        return false;
    std::error_code ec;
    const std::filesystem::path p(destPath);
    std::filesystem::create_directories(p.parent_path(), ec);
    const std::string tmpPath = destPath + ".cards.staged." + std::to_string(++s_tempCounter);
    {
        std::ofstream out(tmpPath, std::ios::binary | std::ios::trunc);
        if (!out.is_open())
            return false;
        out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        out.flush();
        if (!out.good()) {
            out.close();
            std::filesystem::remove(tmpPath, ec);
            return false;
        }
    }
    const bool targetExists = std::filesystem::exists(destPath, ec);
    const std::string bak = destPath + ".bak";
    pub.destination = destPath;
    pub.bak = bak;
    pub.backupActive = false;
    pub.destinationPublished = false;

    if (targetExists) {
        std::error_code bakEc;
        std::filesystem::remove(bak, bakEc);
        std::filesystem::rename(destPath, bak, bakEc);
        if (bakEc) {
            std::filesystem::remove(tmpPath, ec);
            return false;
        }
        pub.backupActive = true;
    }
    ec.clear();
    std::filesystem::rename(tmpPath, destPath, ec);
    if (ec) {
        if (pub.backupActive) {
            std::error_code rstEc;
            std::filesystem::rename(bak, destPath, rstEc);
            pub.backupActive = false;
        }
        std::filesystem::remove(tmpPath, ec);
        return false;
    }
    pub.destinationPublished = true;
    return true;
}

bool atomicWrite(const std::string& destPath, const std::vector<std::uint8_t>& bytes) {
    SteamGridDbManager::ArtworkPublicationBackup pub;
    if (!atomicStageWithBackup(destPath, bytes, pub))
        return false;
    pub.commit();
    return true;
}

std::string titleDir(std::uint64_t titleId) {
    return std::string(kSgdbDir) + "/" + CardsArtSources::hexId(titleId);
}

} // namespace

std::string CardsArtSources::hexId(std::uint64_t titleId) {
    char buf[17];
    std::snprintf(buf, sizeof(buf), "%016llX", static_cast<unsigned long long>(titleId));
    return buf;
}

std::string CardsArtSources::gametdbCoverUrl(std::string_view title, int attempt) {
    auto entry = GameTdbIndex::lookup(title);
    if (!entry.has_value())
        return {};
    return GameTdbIndex::coverUrl(entry->id, entry->region, attempt);
}

std::string CardsArtSources::nlibBannerUrl(std::uint64_t titleId, int width, int height) {
    if (titleId == 0)
        return {};
    return "https://api.nlib.cc/nx/" + hexId(titleId) + "/banner/" +
           std::to_string(width) + "/" + std::to_string(height);
}

std::string CardsArtSources::coverDestination(std::uint64_t titleId) {
    if (titleId == 0)
        return {};
    return std::string(kCoversDir) + "/" + hexId(titleId) + ".jpg";
}

std::string CardsArtSources::heroDestination(std::uint64_t titleId) {
    if (titleId == 0)
        return {};
    return titleDir(titleId) + "/hero.img";
}

std::string CardsArtSources::logoDestination(std::uint64_t titleId) {
    if (titleId == 0)
        return {};
    return titleDir(titleId) + "/logo.img";
}

bool CardsArtSources::hasCover(std::uint64_t titleId) {
    const auto st = SteamGridDbManager::probeArtwork(coverDestination(titleId), SteamGridDbManager::ArtworkKind::Cover);
    return st == SteamGridDbManager::ArtworkStatus::Valid || st == SteamGridDbManager::ArtworkStatus::Deferred;
}

bool CardsArtSources::hasHero(std::uint64_t titleId) {
    const auto st = SteamGridDbManager::probeArtwork(heroDestination(titleId), SteamGridDbManager::ArtworkKind::Hero);
    return st == SteamGridDbManager::ArtworkStatus::Valid || st == SteamGridDbManager::ArtworkStatus::Deferred;
}

bool CardsArtSources::hasLogo(std::uint64_t titleId) {
    const auto st = SteamGridDbManager::probeArtwork(logoDestination(titleId), SteamGridDbManager::ArtworkKind::Logo);
    return st == SteamGridDbManager::ArtworkStatus::Valid || st == SteamGridDbManager::ArtworkStatus::Deferred;
}

bool CardsArtSources::saveCover(std::uint64_t titleId, const std::vector<std::uint8_t>& bytes) {
    if (!isPictureData(bytes))
        return false;
    SteamGridDbManager::TitleGuard guard(titleId);
    if (!atomicWrite(coverDestination(titleId), bytes))
        return false;
    SteamGridDbManager::mutateMetadata(titleId, [titleId](nlohmann::json& meta) {
        meta["titleId"] = titleId;
        meta["cover"] = true;
        if (meta.contains("matcherVersion") && meta.value("matcherVersion", 0) < SteamGridDbManager::kMatcherVersion) {
            meta.erase("steamGridDbGameId");
            meta.erase("steamGridDbName");
            meta.erase("steamGridDbQuery");
        }
        meta["matcherVersion"] = SteamGridDbManager::kMatcherVersion;
        return true;
    });
    SteamGridDbManager::advanceBindingGeneration(titleId);
    return true;
}

bool CardsArtSources::saveHero(std::uint64_t titleId, const std::vector<std::uint8_t>& bytes) {
    if (!isPictureData(bytes))
        return false;
    int w = 0, h = 0, comp = 0;
    if (stbi_info_from_memory(bytes.data(), static_cast<int>(bytes.size()), &w, &h, &comp)) {
        if (!nxui::image::sizeAllowed(w, h, "hero"))
            return false;
    }
    SteamGridDbManager::TitleGuard guard(titleId);
    const std::string path = heroDestination(titleId);
    if (!atomicWrite(path, bytes))
        return false;
    steamgriddb::artwork::remove(path, 1280, 720);
    steamgriddb::artwork::prepare(path, 1280, 720, true);
    SteamGridDbManager::mutateMetadata(titleId, [titleId](nlohmann::json& meta) {
        meta["titleId"] = titleId;
        meta["hero"] = true;
        if (meta.contains("matcherVersion") && meta.value("matcherVersion", 0) < SteamGridDbManager::kMatcherVersion) {
            meta.erase("steamGridDbGameId");
            meta.erase("steamGridDbName");
            meta.erase("steamGridDbQuery");
        }
        meta["matcherVersion"] = SteamGridDbManager::kMatcherVersion;
        return true;
    });
    SteamGridDbManager::advanceBindingGeneration(titleId);
    return true;
}

bool CardsArtSources::saveLogo(std::uint64_t titleId, const std::vector<std::uint8_t>& bytes) {
    if (!isPictureData(bytes))
        return false;
    int w = 0, h = 0, comp = 0;
    if (stbi_info_from_memory(bytes.data(), static_cast<int>(bytes.size()), &w, &h, &comp)) {
        if (!nxui::image::sizeAllowed(w, h, "logo"))
            return false;
    }
    SteamGridDbManager::TitleGuard guard(titleId);
    const std::string path = logoDestination(titleId);
    if (!atomicWrite(path, bytes))
        return false;
    steamgriddb::artwork::remove(path, 640, 180);
    steamgriddb::artwork::prepare(path, 640, 180, false);
    SteamGridDbManager::mutateMetadata(titleId, [titleId](nlohmann::json& meta) {
        meta["titleId"] = titleId;
        meta["logo"] = true;
        if (meta.contains("matcherVersion") && meta.value("matcherVersion", 0) < SteamGridDbManager::kMatcherVersion) {
            meta.erase("steamGridDbGameId");
            meta.erase("steamGridDbName");
            meta.erase("steamGridDbQuery");
        }
        meta["matcherVersion"] = SteamGridDbManager::kMatcherVersion;
        return true;
    });
    SteamGridDbManager::advanceBindingGeneration(titleId);
    return true;
}

std::vector<std::pair<std::string, std::string>> CardsArtSources::picturesOf(std::uint64_t titleId) {
    std::vector<std::pair<std::string, std::string>> out;
    constexpr std::size_t kRoot = 6; // "sdmc:/"
    const auto add = [&out](const std::string& there, const std::string& here) {
        std::error_code ec;
        if (here.size() > kRoot && std::filesystem::is_regular_file(here, ec))
            out.emplace_back(there.substr(kRoot), here.substr(kRoot));
    };
    if (titleId == 0)
        return out;
    add(coverDestination(titleId), CardsArt::coverPath(titleId)); // also one beside the ROM
    const std::string dir = titleDir(titleId);
    for (const char* name : {"/hero.img", "/logo.img", "/icon.img"})
        add(dir + name, dir + name);
    const bool pictures = std::any_of(out.begin(), out.end(), [](const auto& p) { return p.first.find("/steamgriddb/") != std::string::npos; });
    if (pictures)
        add(dir + "/metadata.json", dir + "/metadata.json");
    const std::string tile = CardsCatalog::customTileIcon(titleId);
    add(tile, tile);
    return out;
}

void CardsArtSources::movePictures(std::uint64_t from, std::uint64_t to) {
    if (from == 0 || to == 0 || from == to)
        return;
    std::error_code ec;
    const auto move = [&ec](const std::string& a, const std::string& b) {
        if (std::filesystem::exists(a, ec) && !std::filesystem::exists(b, ec))
            std::filesystem::rename(a, b, ec);
        ec.clear();
    };
    move(coverDestination(from), coverDestination(to));
    move(titleDir(from), titleDir(to));
    if (const std::string tile = CardsCatalog::customTileIcon(from); !tile.empty() && CardsCatalog::customTileIcon(to).empty())
        move(tile, std::string(CardsCatalog::tileIconDir()) + "/" + hexId(to) + tile.substr(tile.rfind('.')));
}

void CardsArtSources::forgetArt(std::uint64_t titleId) {
    if (titleId == 0)
        return;
    SteamGridDbManager::TitleGuard guard(titleId);
    std::error_code ec;
    std::filesystem::remove(coverDestination(titleId), ec);
    ec.clear();
    const std::string hero = heroDestination(titleId);
    std::filesystem::remove(hero, ec);
    ec.clear();
    std::filesystem::remove(hero + ".1280x720.rgba-cache", ec);
    ec.clear();
    const std::string logo = logoDestination(titleId);
    std::filesystem::remove(logo, ec);
    ec.clear();
    std::filesystem::remove(logo + ".640x180.rgba-cache", ec);
    ec.clear();
    SteamGridDbManager::clearMetadata(titleId);
}

std::vector<std::uint8_t> CardsArtSources::fetchGametdbCover(net::NetService& net,
                                                             std::string_view title,
                                                             const std::atomic<bool>* cancel) {
    auto entry = GameTdbIndex::lookup(title);
    if (!entry.has_value())
        return {};
    for (int attempt = 0; attempt < 3; ++attempt) {
        if (cancel && cancel->load(std::memory_order_acquire))
            break;
        const std::string url = GameTdbIndex::coverUrl(entry->id, entry->region, attempt);
        if (url.empty())
            break;
        net::Request req;
        req.url = url;
        req.timeoutMs = 12000;
        req.attempts = 1;
        req.cancel = cancel;
        auto res = net.request(req);
        if (res.ok() && isPictureData(res.body)) {
            return std::vector<std::uint8_t>(res.body.begin(), res.body.end());
        }
    }
    return {};
}

std::vector<std::uint8_t> CardsArtSources::fetchNlibBanner(net::NetService& net,
                                                           std::uint64_t titleId,
                                                           int width, int height,
                                                           const std::atomic<bool>* cancel) {
    const std::string url = nlibBannerUrl(titleId, width, height);
    if (url.empty())
        return {};
    net::Request req;
    req.url = url;
    req.timeoutMs = 12000;
    req.attempts = 1;
    req.cancel = cancel;
    auto res = net.request(req);
    if (res.ok() && isPictureData(res.body)) {
        return std::vector<std::uint8_t>(res.body.begin(), res.body.end());
    }
    return {};
}

namespace {
using Kind = SteamGridDbManager::ArtworkKind;

// Big SteamGridDB backgrounds pass NetService's usual 4 MB (OmniLaunch-Mod:
// they always ended in "could not download").
constexpr std::size_t kMaxPictureBytes = 16u << 20;

// Only Nintendo's own title ids exist in GameTDB (Switch) and nlib.
bool isSwitchTitle(std::uint64_t id) { return (id >> 56) == 0x01; }

// A picture, checked. In the libretro library some names are links: the file
// then holds the name of the real one beside it, which `url` becomes.
std::vector<std::uint8_t> fetchPicture(net::NetService& net, std::string& url, const std::atomic<bool>* cancel,
                                       ArtError& err, long timeoutMs = 15000, int attempts = 1) {
    for (int hop = 0; hop < 3; ++hop) {
        net::Request req;
        req.url = url;
        req.timeoutMs = timeoutMs;
        req.attempts = attempts;
        req.maxBytes = kMaxPictureBytes;
        req.cancel = cancel;
        auto res = net.request(req);
        if (!res.ok()) {
            err = res.status == 404 ? ArtError::NotFound : res.error == "response too large" ? ArtError::TooBig : ArtError::Network;
            return {};
        }
        const std::size_t slash = url.rfind('/');
        if (res.body.size() < 300 && res.body.size() > 4 && slash != std::string::npos &&
            res.body.compare(res.body.size() - 4, 4, ".png") == 0 && res.body.find_first_of("/\n") == std::string::npos) {
            std::string name;
            static const char* kHex = "0123456789ABCDEF";
            for (unsigned char c : res.body) {
                if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') name += static_cast<char>(c);
                else { name += '%'; name += kHex[c >> 4]; name += kHex[c & 15]; }
            }
            url = url.substr(0, slash + 1) + name;
            continue;
        }
        std::vector<std::uint8_t> bytes(res.body.begin(), res.body.end());
        err = CardsArtSources::checkPicture(bytes);
        if (err != ArtError::None)
            bytes.clear();
        return bytes;
    }
    err = ArtError::NotFound;
    return {};
}

// A ROM's pictures in the libretro library. The index in romfs says which
// exist, so each request is for a real one.
class RomPictures {
public:
    RomPictures(net::NetService& net, std::string rom, std::string query, const std::atomic<bool>* cancel)
        : m_net(net), m_rom(std::move(rom)), m_query(std::move(query)), m_cancel(cancel) {}

    // For the picker: known without downloading anything.
    std::vector<std::string> urls(retro::ThumbKind kind, std::size_t max) const {
        std::vector<std::string> out;
        for (const auto& n : retro::thumbnailMatches(m_rom, m_query, kind, max, false))
            out.push_back(retro::thumbnailUrl(n, kind));
        return out;
    }
    // The picture to use without asking: the same game, or none.
    std::vector<std::uint8_t> first(retro::ThumbKind kind) {
        for (const auto& n : retro::thumbnailMatches(m_rom, m_query, kind, 2, true)) {
            if (m_cancel && m_cancel->load(std::memory_order_acquire)) break;
            std::string url = retro::thumbnailUrl(n, kind);
            ArtError err = ArtError::None;
            auto bytes = fetchPicture(m_net, url, m_cancel, err, 20000, 2);
            DebugLog::log("[art] libretro %s: %d", url.c_str(), static_cast<int>(err));
            if (!bytes.empty()) return bytes;
        }
        return {};
    }

private:
    net::NetService& m_net;
    std::string m_rom, m_query;
    const std::atomic<bool>* m_cancel;
};

// Publishes a checked picture as the owner's choice for a card, whatever its
// tab: file, metadata and the prepared copies. The old one is put back if any
// step fails.
ArtError publishPicture(std::uint64_t titleId, Kind kind, const std::vector<std::uint8_t>& bytes,
                        std::uint64_t expectedGeneration, const std::function<void(nlohmann::json&)>& describe) {
    SteamGridDbManager::TitleGuard guard(titleId);
    if (expectedGeneration != 0 && SteamGridDbManager::currentBindingGeneration(titleId) != expectedGeneration)
        return ArtError::Superseded; // a newer choice: never overwritten
    const std::string dest = CardsArtSources::destination(titleId, kind);
    SteamGridDbManager::ArtworkPublicationBackup pub;
    if (dest.empty() || !atomicStageWithBackup(dest, bytes, pub))
        return ArtError::Save;
    const bool metaOk = SteamGridDbManager::mutateMetadataIfGeneration(titleId, expectedGeneration, [&](nlohmann::json& meta) {
        meta["titleId"] = titleId;
        if (meta.contains("matcherVersion") && meta.value("matcherVersion", 0) < SteamGridDbManager::kMatcherVersion) {
            meta.erase("steamGridDbGameId");
            meta.erase("steamGridDbName");
            meta.erase("steamGridDbQuery");
        }
        meta["matcherVersion"] = SteamGridDbManager::kMatcherVersion;
        meta[kind == Kind::Hero ? "hero" : kind == Kind::Logo ? "logo" : kind == Kind::Icon ? "icon" : "cover"] = true;
        describe(meta);
        return true;
    }, /*advanceGeneration=*/true);
    if (!metaOk) {
        std::string why;
        if (!pub.rollback(&why))
            DebugLog::log("[cards] rollback failed after metadata refusal: %s", why.c_str());
        return ArtError::Save;
    }
    pub.commit();
    if (kind == Kind::Hero) {
        steamgriddb::artwork::remove(dest, 1280, 720);
        steamgriddb::artwork::prepare(dest, 1280, 720, true);
    } else if (kind == Kind::Logo) {
        steamgriddb::artwork::remove(dest, 640, 180);
        steamgriddb::artwork::prepare(dest, 640, 180, false);
    } else if (kind == Kind::Icon) {
        CardsCatalog::clearTileIcon(titleId); // an older icon from the SD card would win
    }
    return ArtError::None;
}

const char* selectedKey(Kind kind) {
    return kind == Kind::Hero ? "selectedHeroId" : kind == Kind::Logo ? "selectedLogoId"
         : kind == Kind::Icon ? "selectedIconId" : "selectedCoverId";
}
constexpr long long kLocalPictureId = 9200001; // "from the SD card" in the metadata
} // namespace

ArtError CardsArtSources::checkPicture(const std::vector<std::uint8_t>& bytes) {
    namespace cp = steamgriddb::completeness;
    if (bytes.size() < 64)
        return ArtError::Damaged;
    if (bytes.size() > kMaxPictureBytes)
        return ArtError::TooBig;
    const auto type = cp::sniff(bytes.data(), bytes.size());
    if (type == cp::Container::Other)
        return ArtError::Format;
    const cp::MemSource src{bytes.data(), bytes.size()};
    if (!cp::accepts(type == cp::Container::Png ? cp::pngStructure(src, bytes.size()) : cp::jpegStructure(src, bytes.size())))
        return ArtError::Damaged;
    int w = 0, h = 0, comp = 0;
    if (!stbi_info_from_memory(bytes.data(), static_cast<int>(bytes.size()), &w, &h, &comp) || w <= 0 || h <= 0)
        return ArtError::Damaged;
    return nxui::image::sizeAllowed(w, h, "artwork") ? ArtError::None : ArtError::TooBig;
}

std::string CardsArtSources::destination(std::uint64_t titleId, SteamGridDbManager::ArtworkKind kind) {
    if (titleId == 0)
        return {};
    switch (kind) {
    case Kind::Cover: return coverDestination(titleId);
    case Kind::Hero: return heroDestination(titleId);
    case Kind::Logo: return logoDestination(titleId);
    case Kind::Icon: return SteamGridDbManager::iconPath(titleId);
    default: return {};
    }
}

bool CardsArtSources::hasOwn(std::uint64_t titleId, SteamGridDbManager::ArtworkKind kind) {
    return isRegularFile(destination(titleId, kind)) ||
           (kind == Kind::Icon && !CardsCatalog::customTileIcon(titleId).empty());
}

void CardsArtSources::removeOwn(std::uint64_t titleId, SteamGridDbManager::ArtworkKind kind) {
    const std::string dest = destination(titleId, kind);
    if (dest.empty())
        return;
    SteamGridDbManager::TitleGuard guard(titleId);
    std::error_code ec;
    std::filesystem::remove(dest, ec);
    if (kind == Kind::Icon) CardsCatalog::clearTileIcon(titleId);
    if (kind == Kind::Hero) steamgriddb::artwork::remove(dest, 1280, 720);
    if (kind == Kind::Logo) steamgriddb::artwork::remove(dest, 640, 180);
    SteamGridDbManager::mutateMetadata(titleId, [kind](nlohmann::json& meta) {
        meta.erase(selectedKey(kind));
        meta.erase(kind == Kind::Hero ? "hero" : kind == Kind::Logo ? "logo" : kind == Kind::Icon ? "icon" : "cover");
        return true;
    });
    SteamGridDbManager::advanceBindingGeneration(titleId);
}

ArtError CardsArtSources::applyLocalPicture(std::uint64_t titleId, SteamGridDbManager::ArtworkKind kind,
                                            const std::string& file) {
    std::error_code ec;
    const auto size = std::filesystem::file_size(file, ec);
    if (ec)
        return ArtError::Damaged;
    if (size > kMaxPictureBytes)
        return ArtError::TooBig;
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    std::ifstream in(file, std::ios::binary);
    if (!in.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())))
        return ArtError::Damaged;
    ArtError err = checkPicture(bytes);
    if (err == ArtError::None)
        err = publishPicture(titleId, kind, bytes, 0, [kind](nlohmann::json& meta) {
            meta[selectedKey(kind)] = kLocalPictureId;
            if (kind == Kind::Logo)
                meta.erase("logoGameId"); // not tied to a SteamGridDB game
        });
    DebugLog::log("[art] local picture %s for %016llX: %d", file.c_str(), static_cast<unsigned long long>(titleId),
                  static_cast<int>(err));
    return err;
}

SteamGridDbManager::BrowseResult CardsArtSources::browseAll(
    net::NetService& net,
    const std::string& apiKey,
    std::uint64_t titleId,
    const std::string& title,
    const std::string& query,
    SteamGridDbManager::ArtworkKind kind,
    const std::string& fallbackTitle,
    bool retroLibrary) {
    const std::string effFallback = !query.empty() ? query : fallbackTitle;
    auto& tr = nxui::I18n::instance();
    SteamGridDbManager::BrowseResult res;
    auto candidate = [](long long id, const std::string& url, int w, int h) {
        SteamGridDbManager::Candidate c;
        c.id = id;
        c.url = url;
        c.thumbnailUrl = url;
        c.width = w;
        c.height = h;
        return c;
    };

    if (retroLibrary && retro::isRomId(titleId)) {
        // A RetroArch game (OmniLaunch-Mod): the libretro library.
        res.titleId = titleId;
        res.bindingGeneration = SteamGridDbManager::currentBindingGeneration(titleId);
        res.title = title;
        res.gameName = title;
        res.query = effFallback.empty() ? title : effFallback;
        res.kind = kind;
        const std::string rom = retro::romPathOf(titleId);
        // A name typed by the owner; the card's own name means "by the file".
        const std::string typed = !query.empty() && query != title ? query : std::string();
        RomPictures pics(net, rom, typed, nullptr);
        auto add = [&](retro::ThumbKind type, std::size_t max) {
            for (const auto& url : pics.urls(type, max))
                res.candidates.push_back(candidate(9100001 + static_cast<long long>(res.candidates.size()), url, 512, 512));
        };
        using T = retro::ThumbKind;
        switch (kind) {
        case Kind::Logo: add(T::Logo, 8); break;
        case Kind::Hero: add(T::Title, 6); add(T::Snap, 6); add(T::Box, 6); break;
        // The library has no square icons: any of its pictures is cropped.
        case Kind::Icon: add(T::Box, 6); add(T::Title, 4); add(T::Snap, 4); add(T::Logo, 4); break;
        default: add(T::Box, 10); add(T::Title, 4); add(T::Snap, 4); break;
        }
        DebugLog::log("[art] ROM %016llX %s: %zu libretro pictures", static_cast<unsigned long long>(titleId), rom.c_str(),
                      res.candidates.size());
        res.success = !res.candidates.empty();
        if (!res.success)
            res.error = tr.tr("cards.rom_art_none", "No results. Change the name with Y or use SteamGridDB");
        return res;
    }

    if (kind == Kind::Logo && apiKey.empty()) {
        // Its free relay has no logos: say so instead of "nothing found".
        res.titleId = titleId;
        res.title = title;
        res.gameName = title;
        res.query = effFallback.empty() ? title : effFallback;
        res.kind = kind;
        res.error = tr.tr("cards.art_logo_key", "Requires a SteamGridDB key (Settings › Pictures)");
        return res;
    }
    res = SteamGridDbManager::browse(apiKey, titleId, title, effFallback, kind);

    // A Switch title: the box cover and the eShop pictures too, after
    // SteamGridDB's. (They were being offered to ROMs instead.)
    if (isSwitchTitle(titleId) && (kind == Kind::Cover || kind == Kind::Hero)) {
        std::vector<SteamGridDbManager::Candidate> extra;
        if (kind == Kind::Cover) {
            const std::string box = gametdbCoverUrl(title, 0);
            if (!box.empty())
                extra.push_back(candidate(9000001, box, 600, 900));
            extra.push_back(candidate(9000002, nlibBannerUrl(titleId, 640, 360), 640, 360));
        } else {
            extra.push_back(candidate(9000003, nlibBannerUrl(titleId, 1280, 720), 1280, 720));
            for (int i = 1; i <= 3; ++i)
                extra.push_back(candidate(9000100 + i, "https://api.nlib.cc/nx/" + hexId(titleId) + "/screen/" +
                                                           std::to_string(i), 1280, 720));
        }
        constexpr std::size_t kShown = 18; // what the picker has room for
        if (res.candidates.size() + extra.size() > kShown)
            res.candidates.resize(kShown - extra.size());
        res.candidates.insert(res.candidates.end(), extra.begin(), extra.end());
        res.success = true;
        res.error.clear();
        if (res.gameName.empty())
            res.gameName = title;
    }
    return res;
}

bool CardsArtSources::applyCandidate(
    net::NetService& net,
    const SteamGridDbManager::BrowseResult& browse,
    const SteamGridDbManager::Candidate& candidate,
    const std::atomic<bool>* cancel,
    const ProgressCallback& onProgress,
    ArtError* error) {
    ArtError err = ArtError::NotFound;
    if (!candidate.url.empty()) {
        if (onProgress)
            onProgress("Downloading candidate artwork...", 0.05f);
        std::string url = candidate.url;
        const auto bytes = fetchPicture(net, url, cancel, err, 30000, 2);
        if (cancel && cancel->load(std::memory_order_acquire))
            err = ArtError::Superseded;
        if (err == ArtError::None) {
            if (onProgress)
                onProgress("Saving artwork...", 0.70f);
            const long long gameId = candidate.gameId > 0 ? candidate.gameId : browse.gameId;
            const std::string gameName = !candidate.gameName.empty() ? candidate.gameName : browse.gameName;
            const float score = candidate.matchScore > 0.f ? candidate.matchScore : browse.matchScore;
            err = publishPicture(browse.titleId, browse.kind, bytes, browse.bindingGeneration, [&](nlohmann::json& meta) {
                if (!browse.title.empty()) meta["title"] = browse.title;
                meta[selectedKey(browse.kind)] = candidate.id;
                if (browse.kind == Kind::Logo)
                    meta["logoGameId"] = gameId;
                // Only a SteamGridDB picture ties the title to one of its games.
                if (gameId > 0 && candidate.id < 9000000LL && score >= 0.35f) {
                    meta["steamGridDbGameId"] = gameId;
                    if (!gameName.empty()) meta["steamGridDbName"] = gameName;
                    if (!browse.query.empty()) meta["steamGridDbQuery"] = browse.query;
                    meta["matchScore"] = score;
                }
            });
        }
        DebugLog::log("[art] apply %016llX kind %d %s: %d", static_cast<unsigned long long>(browse.titleId),
                      static_cast<int>(browse.kind), url.c_str(), static_cast<int>(err));
    }
    if (error)
        *error = err;
    if (err == ArtError::None && onProgress)
        onProgress("Artwork applied", 1.0f);
    return err == ArtError::None;
}

CardsArtSources::SingleTitleResult CardsArtSources::downloadTitleArt(
    net::NetService& net,
    const std::string& apiKey,
    std::uint64_t titleId,
    const std::string& title,
    bool boxArt,
    bool titlePics,
    bool force,
    const std::atomic<bool>* cancel,
    const std::string& fallbackTitle) {
    SingleTitleResult result;
    if (titleId == 0)
        return result;
    if (cancel && cancel->load(std::memory_order_acquire))
        return result;

    // SteamGridDB's best match, when the name really is the same.
    auto fromSteamGrid = [&](Kind kind) {
        if (cancel && cancel->load(std::memory_order_acquire))
            return false;
        try {
            // "Metal Slug 4 (ms4plus)": a ROM's tag is not part of its name.
            const std::string name = retro::isRomId(titleId) ? title.substr(0, title.find(" (")) : title;
            const auto browse = SteamGridDbManager::browse(apiKey, titleId, name, fallbackTitle, kind);
            return !browse.candidates.empty() && browse.candidates.front().matchScore >= 0.7f &&
                   applyCandidate(net, browse, browse.candidates.front(), cancel);
        } catch (...) {
            return false;
        }
    };

    // A ROM (OmniLaunch-Mod): the box art goes next to it (roms/<system>/covers,
    // where the card looks; it is the icon too until another is chosen), the
    // title screen or a snapshot is its background, and its logo. From the
    // libretro library, and what it lacks from SteamGridDB.
    if (retro::isRomId(titleId)) {
        const std::string rom = retro::romPathOf(titleId);
        if (rom.empty())
            return result;
        RomPictures pics(net, rom, {}, cancel);
        result.cover = !force && (isRegularFile(coverDestination(titleId)) || !retro::romCover(rom).empty());
        if (!result.cover) {
            const auto bytes = pics.first(retro::ThumbKind::Box);
            if (!bytes.empty()) {
                const std::filesystem::path p(rom);
                result.cover = atomicWrite((p.parent_path() / "covers" / (p.stem().string() + ".png")).string(), bytes);
            }
            if (!result.cover) result.cover = fromSteamGrid(Kind::Cover);
        }
        result.hero = !force && hasHero(titleId);
        if (!result.hero) {
            auto bytes = pics.first(retro::ThumbKind::Title);
            if (bytes.empty())
                bytes = pics.first(retro::ThumbKind::Snap);
            result.hero = !bytes.empty() && saveHero(titleId, bytes);
            if (!result.hero) result.hero = fromSteamGrid(Kind::Hero);
        }
        if (titlePics && (force || !hasLogo(titleId))) {
            const auto bytes = pics.first(retro::ThumbKind::Logo);
            result.logo = !bytes.empty() && saveLogo(titleId, bytes);
            if (!result.logo && !apiKey.empty()) result.logo = fromSteamGrid(Kind::Logo);
        }
        return result;
    }

    // Every other game.
    const bool onSwitch = isSwitchTitle(titleId);
    // 1. Cover
    if (force || !hasCover(titleId)) {
        std::vector<std::uint8_t> bytes;
        if (boxArt && onSwitch) {
            bytes = fetchGametdbCover(net, title, cancel);
        }
        if (bytes.empty() && onSwitch) {
            bytes = fetchNlibBanner(net, titleId, 640, 360, cancel);
        }
        if (!bytes.empty()) {
            result.cover = saveCover(titleId, bytes);
        }
        if (!result.cover)
            result.cover = fromSteamGrid(Kind::Cover);
    } else {
        result.cover = true;
    }

    // 2. Hero Background (prefer 16:9 widescreen 1280x720 / 1920x1080)
    if (force || !hasHero(titleId)) {
        std::vector<std::uint8_t> bytes;
        if (onSwitch)
            bytes = fetchNlibBanner(net, titleId, 1280, 720, cancel);
        if (bytes.empty() && onSwitch) {
            const std::string hid = hexId(titleId);
            for (int s = 1; s <= 4; ++s) {
                if (cancel && cancel->load(std::memory_order_acquire))
                    break;
                net::Request req;
                req.url = "https://api.nlib.cc/nx/" + hid + "/screen/" + std::to_string(s);
                req.timeoutMs = 12000;
                req.attempts = 1;
                req.cancel = cancel;
                auto res = net.request(req);
                if (res.ok() && isPictureData(res.body)) {
                    bytes = std::vector<std::uint8_t>(res.body.begin(), res.body.end());
                    break;
                }
            }
        }
        if (!bytes.empty()) {
            result.hero = saveHero(titleId, bytes);
        }
        if (!result.hero)
            result.hero = fromSteamGrid(Kind::Hero);
    } else {
        result.hero = true;
    }

    // 3. Logo (if titlePics enabled and API key is present)
    if (titlePics && !apiKey.empty() && (force || !hasLogo(titleId))) {
        if (!cancel || !cancel->load(std::memory_order_acquire)) {
            try {
                auto browse = SteamGridDbManager::browse(apiKey, titleId, title, fallbackTitle,
                                                         SteamGridDbManager::ArtworkKind::Logo);
                if (!browse.candidates.empty()) {
                    result.logo = applyCandidate(net, browse, browse.candidates.front(), cancel);
                }
            } catch (...) {
            }
        }
    }

    return result;
}

void CardsArtSources::runSaveAll(
    net::NetService& net,
    const std::string& apiKey,
    const std::vector<AppEntry>& apps,
    bool boxArt,
    bool titlePics,
    bool forceAll,
    std::atomic<int>& done,
    std::atomic<int>& total,
    std::atomic<int>& saved,
    std::atomic<bool>& stop,
    const std::string& language) {
    std::vector<AppEntry> eligible;
    for (const auto& a : apps) {
        if (a.titleId != 0 && a.isApplication())
            eligible.push_back(a);
    }
    total.store(static_cast<int>(eligible.size()), std::memory_order_release);
    done.store(0, std::memory_order_release);
    saved.store(0, std::memory_order_release);

    for (const auto& app : eligible) {
        if (stop.load(std::memory_order_acquire))
            break;
        const auto queries = app.steamGridDbQueries(language);
        auto r = downloadTitleArt(net, apiKey, app.titleId, queries.first,
                                  boxArt, titlePics, forceAll, &stop,
                                  queries.second);
        if (r.cover || r.hero || r.logo)
            saved.fetch_add(1, std::memory_order_relaxed);
        done.fetch_add(1, std::memory_order_release);
    }
}

} // namespace cards
