// Pictures from the SD card (OmniLaunch-Mod): pick one from Prisma HOME/Imagenes
// (where Receive files puts them) as the icon, cover, background or logo of any
// card, including the System tiles. Stored where downloaded ones go.

#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsArt.hpp"
#include "cards/CardsArtSources.hpp"
#include "cards/CardsPages.hpp"
#include "core/DebugLog.hpp"
#include "core/PrismaFolder.hpp"
#include "home/HomeCore.hpp"
#include "steamgriddb/SteamGridDbManager.hpp"
#include <nxui/core/I18n.hpp>
#include <algorithm>
#include <filesystem>
#include <cstdio>

namespace cards {

void CardsHomeActivity::openLocalImagePicker(std::uint64_t titleId, SteamGridDbManager::ArtworkKind kind) {
    using Row = CardsSheet::Row;
    using Art = SteamGridDbManager::ArtworkKind;
    auto& tr = nxui::I18n::instance();
    std::vector<std::string> files;
    std::error_code ec;
    for (const char* dir : {prisma::kImages, prisma::kOldImages, prisma::kOldWallpapers}) {
        if (!std::filesystem::is_directory(dir, ec)) { ec.clear(); continue; }
        for (const auto& e : std::filesystem::directory_iterator(dir, ec)) {
            if (ec) break;
            std::string ext = e.path().extension().string();
            std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return std::tolower(c); });
            if (ext == ".jpg" || ext == ".jpeg" || ext == ".png")
                files.push_back(e.path().string());
        }
        ec.clear();
    }
    std::sort(files.begin(), files.end());

    if (kind == Art::Icon && pages::isSystemId(titleId)) {
        openLocalIconPicker(titleId, files);
        return;
    }
    CardsSheet::Section sec;
    sec.title = kind == Art::Icon ? tr.tr("cards.icon_from_sd", "Icon from the SD card")
              : kind == Art::Hero ? tr.tr("cards.bg_from_sd", "Background from the SD card")
                                  : tr.tr("cards.art_from_sd", "From the micro SD card");
    // A game's own sheet has this row already (openArtKindSheet).
    if (pages::isSystemId(titleId) && CardsArtSources::hasOwn(titleId, kind)) {
        Row none;
        none.label = tr.tr("cards.bg_remove", "Remove the background");
        none.onA = [this, titleId, kind]() {
            CardsArtSources::removeOwn(titleId, kind);
            m_tileArt.erase(titleId);
            m_art.invalidate();
            m_sheet.close();
            showToast(nxui::I18n::instance().tr("cards.bg_removed", "Background removed"));
        };
        sec.rows.push_back(std::move(none));
    }
    if (files.empty()) {
        Row empty;
        empty.label = tr.tr("cards.bg_sd_empty", "No pictures yet");
        empty.detail = tr.tr("cards.bg_sd_empty_desc", "Put JPG or PNG files in Prisma HOME/Imagenes, or send them with Receive files");
        empty.enabled = false;
        sec.rows.push_back(std::move(empty));
    }
    for (const auto& f : files) {
        Row r;
        r.label = std::filesystem::path(f).filename().string();
        r.onA = [this, titleId, f, kind]() {
            m_sheet.close();
            applyLocalPicture(titleId, f, kind);
        };
        sec.rows.push_back(std::move(r));
    }
    m_audio.playSfx(Sfx::ModalShow);
    m_sheet.open(sec.title, {std::move(sec)});
}

// Checked and copied on the pool; pollArtJobs shows it, or says what is wrong.
void CardsHomeActivity::applyLocalPicture(std::uint64_t titleId, const std::string& file,
                                          SteamGridDbManager::ArtworkKind kind) {
    if (m_applyFuture.valid() || !m_core.threadPool().acceptingTasks()) {
        showToast(nxui::I18n::instance().tr("cards.art_busy", "Wait for the other picture to finish"));
        return;
    }
    m_applyTitleId = titleId;
    m_applyKind = kind;
    auto promise = std::make_shared<std::promise<ArtError>>();
    m_applyFuture = promise->get_future();
    m_core.threadPool().submit([titleId, file, kind, promise]() {
        try {
            promise->set_value(CardsArtSources::applyLocalPicture(titleId, kind, file));
        } catch (...) {
            promise->set_value(ArtError::TooBig); // no memory for it
        }
    });
}

// The tile's own icon from the SD card (OmniLaunch-Mod): System and Media
// tiles get a picture of yours, drawn edge to edge like a game's icon.
void CardsHomeActivity::openLocalIconPicker(std::uint64_t titleId, const std::vector<std::string>& files) {
    using Row = CardsSheet::Row;
    auto& tr = nxui::I18n::instance();
    CardsSheet::Section sec;
    sec.title = tr.tr("cards.icon_from_sd", "Icon from the SD card");
    char idHex[17];
    std::snprintf(idHex, sizeof(idHex), "%016llX", static_cast<unsigned long long>(titleId));
    const std::string base = std::string(CardsCatalog::tileIconDir()) + "/" + idHex;
    auto clearOwn = [base]() {
        std::error_code e;
        for (const char* ext : {".png", ".jpg", ".jpeg"})
            std::filesystem::remove(base + ext, e);
    };
    auto refresh = [this, titleId]() {
        m_catalog.dropIcon(titleId);
        m_pinIcons.erase(titleId);
        m_catalog.rebuild(m_core.config());
        m_selected = std::clamp(m_selected, 0, std::max(0, m_catalog.count() - 1));
    };
    if (!CardsCatalog::customTileIcon(titleId).empty()) {
        Row none;
        none.label = tr.tr("cards.icon_remove", "Use the original icon");
        none.onA = [this, clearOwn, refresh]() {
            clearOwn();
            refresh();
            m_sheet.close();
            showToast(nxui::I18n::instance().tr("cards.icon_removed", "Original icon back"));
        };
        sec.rows.push_back(std::move(none));
    }
    if (files.empty()) {
        Row empty;
        empty.label = tr.tr("cards.bg_sd_empty", "No pictures yet");
        empty.detail = tr.tr("cards.bg_sd_empty_desc", "Put JPG or PNG files in Prisma HOME/Imagenes, or send them with Receive files");
        empty.enabled = false;
        sec.rows.push_back(std::move(empty));
    }
    for (const auto& f : files) {
        Row r;
        r.label = std::filesystem::path(f).filename().string();
        r.onA = [this, f, base, clearOwn, refresh]() {
            std::string ext = std::filesystem::path(f).extension().string();
            std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return std::tolower(c); });
            std::error_code e;
            std::filesystem::create_directories(CardsCatalog::tileIconDir(), e);
            e.clear();
            clearOwn();
            std::filesystem::copy_file(f, base + ext, std::filesystem::copy_options::overwrite_existing, e);
            DebugLog::log("[cards] tile icon %s -> %s%s (%s)", f.c_str(), base.c_str(), ext.c_str(), e ? "failed" : "ok");
            refresh();
            m_sheet.close();
            auto& t = nxui::I18n::instance();
            showToast(e ? t.tr("cards.bg_failed", "The picture could not be copied") : t.tr("cards.icon_set", "Icon set"));
        };
        sec.rows.push_back(std::move(r));
    }
    m_audio.playSfx(Sfx::ModalShow);
    m_sheet.open(sec.title, {std::move(sec)});
}

// Settings > Default background: the drawn deep blue, or a picture.
void CardsHomeActivity::openDefaultBgPicker() {
    using Row = CardsSheet::Row;
    auto& tr = nxui::I18n::instance();
    CardsSheet::Section sec;
    sec.title = tr.tr("cards.set_default_bg", "Default background");
    Row blue;
    blue.label = tr.tr("cards.default_bg_blue", "Deep blue (drawn)");
    blue.onA = [this]() {
        m_core.config().defaultBgPicture.clear();
        saveConfig("cards default bg");
        loadDefaultBackground();
        m_sheet.close();
    };
    sec.rows.push_back(std::move(blue));
    std::error_code ec;
    std::vector<std::string> files;
    for (const char* dir : {prisma::kImages, prisma::kOldImages, prisma::kOldWallpapers}) {
        if (!std::filesystem::is_directory(dir, ec)) { ec.clear(); continue; }
        for (const auto& e : std::filesystem::directory_iterator(dir, ec)) {
            if (ec) break;
            std::string ext = e.path().extension().string();
            std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return std::tolower(c); });
            if (ext == ".jpg" || ext == ".jpeg" || ext == ".png")
                files.push_back(e.path().string());
        }
        ec.clear();
    }
    std::sort(files.begin(), files.end());
    for (const auto& f : files) {
        Row r;
        r.label = std::filesystem::path(f).filename().string();
        r.onA = [this, f]() {
            m_core.config().defaultBgPicture = f;
            saveConfig("cards default bg");
            loadDefaultBackground();
            m_sheet.close();
        };
        sec.rows.push_back(std::move(r));
    }
    if (files.empty()) {
        Row empty;
        empty.label = tr.tr("cards.bg_sd_empty", "No pictures yet");
        empty.detail = tr.tr("cards.bg_sd_empty_desc", "Put JPG or PNG files in Prisma HOME/Imagenes, or send them with Receive files");
        empty.enabled = false;
        sec.rows.push_back(std::move(empty));
    }
    m_sheet.open(sec.title, {std::move(sec)});
}

} // namespace cards
