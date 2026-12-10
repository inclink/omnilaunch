// Background from the SD card (OmniLaunch-Mod): pick a picture from /imagenes
// (where Receive files puts them) as the background of any card, including
// the System tiles. It is stored where downloaded backgrounds go.

#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsArt.hpp"
#include "core/DebugLog.hpp"
#include "home/HomeCore.hpp"
#include "steamgriddb/SteamGridDbManager.hpp"
#include <nxui/core/I18n.hpp>
#include <algorithm>
#include <filesystem>

namespace cards {

void CardsHomeActivity::openLocalImagePicker(std::uint64_t titleId) {
    using Row = CardsSheet::Row;
    auto& tr = nxui::I18n::instance();
    std::vector<std::string> files;
    std::error_code ec;
    for (const char* dir : {"sdmc:/imagenes", "sdmc:/switch/OmniLaunch/wallpapers"}) {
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

    CardsSheet::Section sec;
    sec.title = tr.tr("cards.bg_from_sd", "Background from the SD card");
    const std::string dest = SteamGridDbManager::heroPath(titleId);
    if (!CardsArt::heroPath(titleId).empty()) {
        Row none;
        none.label = tr.tr("cards.bg_remove", "Remove the background");
        none.onA = [this, titleId, dest]() {
            std::error_code e;
            std::filesystem::remove(dest, e);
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
        empty.detail = tr.tr("cards.bg_sd_empty_desc", "Put JPG or PNG files in the imagenes folder, or send them with Receive files");
        empty.enabled = false;
        sec.rows.push_back(std::move(empty));
    }
    for (const auto& f : files) {
        Row r;
        r.label = std::filesystem::path(f).filename().string();
        r.onA = [this, titleId, f, dest]() {
            std::error_code e;
            std::filesystem::create_directories(std::filesystem::path(dest).parent_path(), e);
            e.clear();
            std::filesystem::copy_file(f, dest, std::filesystem::copy_options::overwrite_existing, e);
            DebugLog::log("[cards] local background %s -> %s (%s)", f.c_str(), dest.c_str(), e ? "failed" : "ok");
            m_tileArt.erase(titleId);
            m_art.invalidate();
            m_bgChangedAt = m_time;
            m_sheet.close();
            auto& t = nxui::I18n::instance();
            showToast(e ? t.tr("cards.bg_failed", "The picture could not be copied") : t.tr("cards.bg_set", "Background set"));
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
    for (const char* dir : {"sdmc:/imagenes", "sdmc:/switch/OmniLaunch/wallpapers"}) {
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
        empty.detail = tr.tr("cards.bg_sd_empty_desc", "Put JPG or PNG files in the imagenes folder, or send them with Receive files");
        empty.enabled = false;
        sec.rows.push_back(std::move(empty));
    }
    m_sheet.open(sec.title, {std::move(sec)});
}

} // namespace cards
