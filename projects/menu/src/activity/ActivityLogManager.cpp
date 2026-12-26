#include "ActivityLogManager.hpp"
#include "core/DebugLog.hpp"
#include "core/PlayTime.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <ctime>
#include <fstream>
#include <mutex>

#ifdef __SWITCH__
#include <switch.h>
#endif
#ifdef SWITCHU_MENU
#include <switchu/control_cache.hpp>
#endif

namespace switchu::activity {

namespace {

static std::mutex s_namesMutex;
static std::unordered_map<std::uint64_t, std::string> s_resolvedNames;
static std::unordered_map<std::uint64_t, std::uint64_t> s_canonicalAliases;
static bool s_mappingsInitialized = false;

struct KnownPortDef {
    std::uint64_t altId;
    std::uint64_t canonicalId;
    const char* name;
};

static const KnownPortDef kKnownPortDefs[] = {
    {0x05BC0A1F4DA64000ULL, 0x05BC0A1F4DA84000ULL, "Grand Theft Auto - San Andreas (Android Port)"},
    {0x05BC0A1F4DA84000ULL, 0x05BC0A1F4DA84000ULL, "Grand Theft Auto - San Andreas (Android Port)"},
    {0x05BECF2629BB0000ULL, 0x05BECF2629BA0000ULL, "Super Mario 64 - Render 96 (Port)"},
    {0x05BECF2629BA0000ULL, 0x05BECF2629BA0000ULL, "Super Mario 64 - Render 96 (Port)"},
    {0x05BECF2629BD0000ULL, 0x05BECF2629BC0000ULL, "Simpsons Hit & Run (Port)"},
    {0x05BECF2629BC0000ULL, 0x05BECF2629BC0000ULL, "Simpsons Hit & Run (Port)"},
    {0x05BECF2629B8C000ULL, 0x05BECF2629B8D000ULL, "The Legend of Zelda - Ocarina of Time (Port)"},
    {0x05BECF2629B8D000ULL, 0x05BECF2629B8D000ULL, "The Legend of Zelda - Ocarina of Time (Port)"},
    {0x05BECF2629BF0000ULL, 0x05BECF2629BF2000ULL, "The Legend of Zelda - Majoras Mask (Port)"},
    {0x05BECF2629BF2000ULL, 0x05BECF2629BF2000ULL, "The Legend of Zelda - Majoras Mask (Port)"},
    {0x0539210E01A62000ULL, 0x0539210E01B62000ULL, "The Legend of Zelda - Link's Awakening DX HD"},
    {0x0539210E01B62000ULL, 0x0539210E01B62000ULL, "The Legend of Zelda - Link's Awakening DX HD"},
    {0x05BECF2629C50000ULL, 0x05BECF2629C40000ULL, "The Legend of Zelda - A Link to the Past (Port)"},
    {0x05BECF2629C40000ULL, 0x05BECF2629C40000ULL, "The Legend of Zelda - A Link to the Past (Port)"},
    {0x054195EEBB4F2000ULL, 0x054195EEBB5F2000ULL, "The Legend of Zelda - Twilight Princess (Port)"},
    {0x054195EEBB5F2000ULL, 0x054195EEBB5F2000ULL, "The Legend of Zelda - Twilight Princess (Port)"},
    {0x05454A7359780000ULL, 0x05454A7359880000ULL, "Bully - Anniversary Edition (Port)"},
    {0x05454A7359880000ULL, 0x05454A7359880000ULL, "Bully - Anniversary Edition (Port)"},
    {0x052CC68B92306000ULL, 0x052CC68B92306000ULL, "Counter Strike Source (Android Port)"},
};

inline std::uint64_t toPosixTimestamp(std::uint64_t ts) {
    if (ts == 0) return 0;
    if (ts > 1000000000ULL) return ts;
    return ts * 60 + 946598400ULL;
}

} // namespace

std::uint64_t ActivityLogManager::canonicalTitleId(std::uint64_t titleId) {
    if (titleId == 0) return 0;
    std::lock_guard<std::mutex> lock(s_namesMutex);
    auto it = s_canonicalAliases.find(titleId);
    if (it != s_canonicalAliases.end()) {
        return it->second;
    }
    for (const auto& d : kKnownPortDefs) {
        if (d.altId == titleId) return d.canonicalId;
    }
    return titleId;
}

std::string ActivityLogManager::resolveTitleName(std::uint64_t titleId) {
    if (titleId == 0) return "";
    {
        std::lock_guard<std::mutex> lock(s_namesMutex);
        auto it = s_resolvedNames.find(titleId);
        if (it != s_resolvedNames.end() && !it->second.empty()) {
            return it->second;
        }
        auto cit = s_canonicalAliases.find(titleId);
        if (cit != s_canonicalAliases.end() && cit->second != titleId) {
            auto nit = s_resolvedNames.find(cit->second);
            if (nit != s_resolvedNames.end() && !nit->second.empty()) {
                return nit->second;
            }
        }
    }

#ifdef SWITCHU_MENU
    // Check control_cache
    switchu::control_cache::Meta meta{};
    if (switchu::control_cache::readMeta(titleId, meta) && meta.name[0] != '\0') {
        std::string n = meta.name;
        std::lock_guard<std::mutex> lock(s_namesMutex);
        s_resolvedNames[titleId] = n;
        return n;
    }
    std::uint64_t canon = canonicalTitleId(titleId);
    if (canon != titleId && switchu::control_cache::readMeta(canon, meta) && meta.name[0] != '\0') {
        std::string n = meta.name;
        std::lock_guard<std::mutex> lock(s_namesMutex);
        s_resolvedNames[titleId] = n;
        s_resolvedNames[canon] = n;
        return n;
    }
#ifdef __SWITCH__
    // Query NS if available
    auto* controlData = new (std::nothrow) NsApplicationControlData();
    if (controlData) {
        size_t controlSize = 0;
        Result rc = nsGetApplicationControlData(NsApplicationControlSource_Storage,
                                                titleId,
                                                controlData,
                                                sizeof(NsApplicationControlData),
                                                &controlSize);
        if (R_FAILED(rc) && canon != titleId) {
            rc = nsGetApplicationControlData(NsApplicationControlSource_Storage,
                                             canon,
                                             controlData,
                                             sizeof(NsApplicationControlData),
                                             &controlSize);
        }
        if (R_SUCCEEDED(rc) && controlSize > sizeof(controlData->nacp)) {
            NacpLanguageEntry* preferred = nullptr;
            if (R_SUCCEEDED(nacpGetLanguageEntry(&controlData->nacp, &preferred)) && preferred && preferred->name[0] != '\0') {
                std::string n = preferred->name;
                switchu::control_cache::writeFromControlData(titleId, *controlData, controlSize);
                delete controlData;
                std::lock_guard<std::mutex> lock(s_namesMutex);
                s_resolvedNames[titleId] = n;
                return n;
            }
        }
        delete controlData;
    }
#endif
#endif

    return "";
}

} // namespace switchu::activity
