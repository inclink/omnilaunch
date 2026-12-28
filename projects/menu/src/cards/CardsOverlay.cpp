// Prisma's overlay (Ronda 80): keeping it in its place.
//
// The overlay is Prisma's own overlay applet (projects/overlay): the panel of
// holding HOME, the volume bar, the power menu and the notices, above the games too. It takes the place of
// Nintendo's only while it is in atmosphere/contents/010000000000100C, and the
// console reads that folder when it starts: every change needs a restart.
//
// The build leaves it in switch/OmniLaunch/bin/overlay, and the menu copies it from
// there at its first start (with a mark that says it is Prisma's). A folder there
// without the mark belongs to something else and is never touched.
// After an update, a newer copy in bin replaces the installed one (it runs
// from the following start).
#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsHomeShared.hpp"
#include "core/DebugLog.hpp"
#include "home/HomeCore.hpp"
#include "themeshop/ZipReader.hpp"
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
constexpr const char* kOvlLog = "sdmc:/config/OmniLaunch/overlay.log";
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

namespace {
bool takeOut() {
    std::error_code ec;
    for (const char* f : kOvlFiles) {
        std::filesystem::remove(std::string(kOvlExefs) + "/" + f, ec);
        std::filesystem::remove(std::string(kOvlExefs) + "/" + f + ".part", ec);
    }
    std::filesystem::remove(kOvlExefs, ec);
    std::filesystem::remove(kOvlMark, ec);
    std::filesystem::remove(kOvlDir, ec); // only if nothing else is in it
    return !std::filesystem::exists(std::string(kOvlExefs) + "/main", ec);
}

// The mark first: a half copy is still Prisma's, and can be taken out.
bool mark() {
    std::error_code ec;
    std::filesystem::create_directories(kOvlDir, ec);
    std::FILE* f = std::fopen(kOvlMark, "w");
    if (!f)
        return false;
    std::fputs("Prisma HOME: panel, volumen, encendido y avisos\n", f);
    return std::fclose(f) == 0;
}

// The files in bin are the same ones as in its place.
bool upToDate() {
    for (const char* f : kOvlFiles) {
        std::string a, b;
        if (!readAll(std::string(kOvlSource) + "/" + f, a) || !readAll(std::string(kOvlExefs) + "/" + f, b) || a != b)
            return false;
    }
    return true;
}
} // namespace

// It has run at least once since it was put in its place: it writes its log as
// the console starts. Before that, its panel does not answer yet.
bool CardsHomeActivity::overlayRunning() {
    std::error_code ec;
    return overlayOn() && std::filesystem::exists(kOvlLog, ec);
}

// Prisma's panels are part of Prisma (4.1; they were an option). Put in their
// place the first time, and again when an update brings newer ones. Something of
// somebody else's there is left alone. False: they are not in their place.
bool CardsHomeActivity::ensureOverlay() {
    if (someoneElsesThere() || !sourceThere())
        return overlayOn();
    const bool first = !overlayOn();
    if (!first && upToDate())
        return true;
    bool ok = mark() && placeFiles();
    std::error_code ec;
    if (first && ok)
        std::filesystem::remove(kOvlLog, ec); // of another time it was on: see overlayRunning
    if (first && !ok)
        takeOut();
#ifdef SWITCHU_MENU
    switchu::commitSdCard("overlay");
#endif
    DebugLog::log("[overlay] %s %s, from the next start", first ? "first copy" : "new version", ok ? "placed" : "FAILED");
    return ok || !first;
}

void CardsHomeActivity::syncOverlay() {
    if (m_core.config().safeMode())
        return;
    try {
        (void)m_core.threadPool().submit([]() { ensureOverlay(); });
    } catch (...) {} // pool shutting down: at the next start
}

// Ronda 81, parte 3: the overlay out of a downloaded update, placed right
// before the update's restart. syncOverlay only copies it once the menu has
// started again, and the console reads it when it starts: it took a second
// restart (build 128's HOME menu did not show after updating).
void CardsHomeActivity::placeUpdateOverlay() {
#ifdef SWITCHU_MENU
    if (someoneElsesThere())
        return;
    constexpr const char* kZip = "sdmc:/config/OmniLaunch/update/update.zip";
    constexpr const char* kTmp = "sdmc:/config/OmniLaunch/update/overlay-tmp";
    std::error_code ec;
    if (!std::filesystem::exists(kZip, ec))
        return;
    const bool first = !overlayOn();
    std::filesystem::remove_all(kTmp, ec);
    themeshop::ZipExtractPolicy policy;
    policy.allowExecutablePayload = true;
    policy.requiredRoots = {"atmosphere/", "switch/"};
    policy.onlyRoots = {"switch/OmniLaunch/bin/overlay/"};
    const auto result = themeshop::extractZipFile(kZip, kTmp, {}, policy);
    const std::string from = std::string(kTmp) + "/switch/OmniLaunch/bin/overlay/";
    bool ok = result.success;
    for (const char* f : kOvlFiles)
        ok = ok && std::filesystem::is_regular_file(from + f, ec);
    if (ok) {
        ok = mark();
        std::filesystem::create_directories(kOvlExefs, ec);
        for (const char* f : kOvlFiles)
            ok = ok && copyChecked(from + f, std::string(kOvlExefs) + "/" + f);
        if (!ok && first)
            takeOut();
    }
    std::filesystem::remove_all(kTmp, ec);
    switchu::commitSdCard("update overlay");
    DebugLog::log("[overlay] update's overlay %s before the restart", ok ? "placed" : "NOT placed (next start copies it)");
#endif
}

} // namespace cards
