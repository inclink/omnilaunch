// Prisma's overlay (Ronda 80): turning it on and off from Settings.
//
// The overlay is Prisma's own overlay applet (projects/overlay): the volume
// bar and the power menu, above the games too. It takes the place of
// Nintendo's only while it is in atmosphere/contents/010000000000100C, and the
// console reads that folder when it starts: every change needs a restart.
//
// The build leaves it in switch/OmniLaunch/bin/overlay. On: copied from
// there (with a mark that says it is Prisma's). Off: removed. A folder there
// without the mark belongs to something else and is never touched.
// After an update, a newer copy in bin replaces the installed one (it runs
// from the following start).
#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsHomeShared.hpp"
#include "core/DebugLog.hpp"
#include "home/HomeCore.hpp"
#include "widgets/OverlayDialog.hpp"
#include <nxui/core/I18n.hpp>
#include <switchu/sd_commit.hpp>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

namespace cards {

namespace {
constexpr const char* kOvlDir = "sdmc:/atmosphere/contents/010000000000100C";
constexpr const char* kOvlExefs = "sdmc:/atmosphere/contents/010000000000100C/exefs";
constexpr const char* kOvlMark = "sdmc:/atmosphere/contents/010000000000100C/prisma.txt";
constexpr const char* kOvlSource = "sdmc:/switch/OmniLaunch/bin/overlay";
const char* const kOvlFiles[2] = {"main.npdm", "main"};

bool readAll(const std::string& path, std::string& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f.is_open())
        return false;
    out.assign(std::istreambuf_iterator<char>(f), {});
    return !f.bad();
}

// Written beside it, read back, and only then given its name.
bool copyChecked(const std::string& from, const std::string& to) {
    std::string data;
    if (!readAll(from, data) || data.empty())
        return false;
    const std::string part = to + ".part";
    {
        std::ofstream f(part, std::ios::binary | std::ios::trunc);
        f << data;
        f.close();
        if (f.fail())
            return false;
    }
    std::string back;
    std::error_code ec;
    if (!readAll(part, back) || back != data) {
        std::filesystem::remove(part, ec);
        return false;
    }
    std::filesystem::remove(to, ec);
    ec.clear();
    std::filesystem::rename(part, to, ec);
    return !ec;
}

bool sourceThere() {
    std::error_code ec;
    for (const char* f : kOvlFiles)
        if (!std::filesystem::is_regular_file(std::string(kOvlSource) + "/" + f, ec))
            return false;
    return true;
}

// Something that is not Prisma's in the overlay's place.
bool someoneElsesThere() {
    std::error_code ec;
    if (std::filesystem::exists(kOvlMark, ec))
        return false;
    return std::filesystem::exists(kOvlExefs, ec) ||
           std::filesystem::exists(std::string(kOvlDir) + "/exefs.nsp", ec);
}

bool placeFiles() {
    std::error_code ec;
    std::filesystem::create_directories(kOvlExefs, ec);
    if (ec)
        return false;
    for (const char* f : kOvlFiles)
        if (!copyChecked(std::string(kOvlSource) + "/" + f, std::string(kOvlExefs) + "/" + f))
            return false;
    return true;
}
} // namespace

bool CardsHomeActivity::overlayOn() {
    std::error_code ec;
    return std::filesystem::exists(kOvlMark, ec) && std::filesystem::exists(std::string(kOvlExefs) + "/main", ec);
}

int CardsHomeActivity::setOverlay(bool on) {
    std::error_code ec;
    if (on) {
        if (someoneElsesThere())
            return 2;
        if (!sourceThere())
            return 3;
        // The mark first: a half copy is still Prisma's, and is removed by Off.
        {
            std::filesystem::create_directories(kOvlDir, ec);
            std::FILE* f = std::fopen(kOvlMark, "w");
            if (!f)
                return 1;
            std::fputs("Prisma HOME overlay (Ajustes > Sistema)\n", f);
            if (std::fclose(f) != 0)
                return 1;
        }
        const bool ok = placeFiles();
#ifdef SWITCHU_MENU
        switchu::commitSdCard("overlay on");
#endif
        DebugLog::log("[overlay] on: %s, from the next start", ok ? "placed" : "FAILED");
        if (!ok) {
            setOverlay(false);
            return 1;
        }
        return 0;
    }
    if (!std::filesystem::exists(kOvlMark, ec))
        return someoneElsesThere() ? 2 : 0;
    for (const char* f : kOvlFiles) {
        std::filesystem::remove(std::string(kOvlExefs) + "/" + f, ec);
        std::filesystem::remove(std::string(kOvlExefs) + "/" + f + ".part", ec);
    }
    std::filesystem::remove(kOvlExefs, ec);
    std::filesystem::remove(kOvlMark, ec);
    std::filesystem::remove(kOvlDir, ec); // only if nothing else is in it
#ifdef SWITCHU_MENU
    switchu::commitSdCard("overlay off");
#endif
    const bool gone = !std::filesystem::exists(std::string(kOvlExefs) + "/main", ec);
    DebugLog::log("[overlay] off: %s, from the next start", gone ? "removed" : "FAILED");
    return gone ? 0 : 1;
}

void CardsHomeActivity::syncOverlay() {
    // At start, in the background: after an update the copy in bin is newer.
    m_core.threadPool().submit([]() {
        if (!overlayOn() || !sourceThere())
            return;
        bool same = true;
        for (const char* f : kOvlFiles) {
            std::string a, b;
            if (!readAll(std::string(kOvlSource) + "/" + f, a) || !readAll(std::string(kOvlExefs) + "/" + f, b) || a != b)
                same = false;
        }
        if (same)
            return;
        const bool ok = placeFiles();
#ifdef SWITCHU_MENU
        switchu::commitSdCard("overlay update");
#endif
        DebugLog::log("[overlay] new version %s, from the next start", ok ? "placed" : "FAILED");
    });
}

void CardsHomeActivity::askOverlay() {
    if (!m_userSelect)
        return;
    auto& t = nxui::I18n::instance();
    const bool on = !overlayOn();
    auto apply = [this, on]() {
        auto& i18n = nxui::I18n::instance();
        const int r = setOverlay(on);
        if (r != 0) {
            showToast(r == 2   ? i18n.tr("cards.ovl_other", "Something else is in its place")
                      : r == 3 ? i18n.tr("cards.ovl_missing", "Its files are missing. Update Prisma")
                               : i18n.tr("cards.ovl_failed", "The change could not be saved"),
                      "power");
            return;
        }
        // It changes when the console starts: restart now or later.
        std::vector<OverlayDialog::ButtonDef> options;
        options.push_back({i18n.tr("cards.ovl_later", "Later"),
                           [this]() {
                               showToast(nxui::I18n::instance().tr("cards.ovl_saved", "Applies when the console restarts"),
                                         "power");
                           },
                           true});
        options.push_back({i18n.tr("cards.power_reboot", "Restart"),
                           [this]() { startPowerOut(true, [this]() { m_core.launcher().reboot(); }); }, true});
        m_audio.playSfx(Sfx::ModalShow);
        m_userSelect->show(i18n.tr("cards.ovl", "Prisma menus"),
                           i18n.tr("cards.ovl_restart_body", "Applies when the console restarts."), std::move(options), 0,
                           {});
        focusManager().setFocus(m_userSelect.get());
    };
    if (!on) {
        apply();
        return;
    }
    std::vector<OverlayDialog::ButtonDef> options;
    options.push_back({t.tr("button.cancel", "Cancel"), []() {}, true});
    options.push_back({t.tr("cards.ovl_go", "Turn on"), apply, true});
    m_audio.playSfx(Sfx::ModalShow);
    m_userSelect->show(t.tr("cards.ovl", "Prisma menus"),
                       t.tr("cards.ovl_body",
                            "The volume bar and the power menu will be Prisma's, over games too. For now, holding HOME "
                            "opens nothing and the capture notice does not show. Applies after a restart."),
                       std::move(options), 0, {});
    focusManager().setFocus(m_userSelect.get());
}

} // namespace cards
