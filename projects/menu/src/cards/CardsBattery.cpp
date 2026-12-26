// Settings > System > Battery (2.8): the charge, the health the console gives
// and the charge limit, which the daemon applies (battery_care.cpp).

#include "cards/CardsHomeActivity.hpp"
#include "core/DebugLog.hpp"
#include "home/HomeCore.hpp"
#include <nxui/core/I18n.hpp>
#include <nxui/core/ThreadPool.hpp>
#include <switchu/battery_limit.hpp>
#include <switchu/sd_commit.hpp>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <memory>
#include <switch.h>

namespace cards {
namespace {
struct Battery {
    std::atomic<int> percent{-1}, health{-1}, plugged{-1}, charging{-1}, limit{-1};
    std::atomic<bool> busy{false};
    std::chrono::steady_clock::time_point askedAt{};
    // What it says is read away from the frame, only while its rows are drawn.
    static void read(const std::shared_ptr<Battery>& b, nxui::ThreadPool& pool) {
        const auto now = std::chrono::steady_clock::now();
        if (b->busy || now - b->askedAt < std::chrono::seconds(3) || !pool.acceptingTasks())
            return;
        b->askedAt = now;
        b->busy = true;
        try {
            (void)pool.submit([b]() {
                if (b->limit < 0)
                    b->limit = switchu::battery::readLimit();
                if (R_SUCCEEDED(psmInitialize())) {
                    u32 percent = 0;
                    if (R_SUCCEEDED(psmGetBatteryChargePercentage(&percent))) b->percent = static_cast<int>(percent > 100 ? 100 : percent);
                    double age = 0.0;
                    if (R_SUCCEEDED(psmGetBatteryAgePercentage(&age)) && age > 0.0 && age <= 110.0)
                        b->health = static_cast<int>(std::lround(age > 100.0 ? 100.0 : age));
                    PsmChargerType charger = PsmChargerType_Unconnected;
                    if (R_SUCCEEDED(psmGetChargerType(&charger))) b->plugged = charger != PsmChargerType_Unconnected ? 1 : 0;
                    u8 on = 1; // IPsmServer 4, IsBatteryChargingEnabled
                    if (R_SUCCEEDED(serviceDispatchOut(psmGetServiceSession(), 4, on))) b->charging = on & 1;
                    psmExit();
                }
                b->busy = false;
            });
        } catch (...) {
            b->busy = false;
        }
    }
};

bool writeLimit(int limit) {
    if (limit == 0) {
        std::remove(switchu::battery::kLimitFile);
    } else {
        std::FILE* f = std::fopen(switchu::battery::kLimitFile, "w");
        if (!f) return false;
        const bool ok = std::fprintf(f, "%d\n", limit) > 0;
        if (std::fclose(f) != 0 || !ok) return false;
    }
    switchu::commitSdCard("battery limit");
    return switchu::battery::readLimit() == limit;
}
} // namespace

void CardsHomeActivity::addBatterySettings(SettingsMap& all) {
    auto& t = nxui::I18n::instance();
    using Row = CardsSheet::Row;
    auto battery = std::make_shared<Battery>();
    const auto percent = [](int v) { return v < 0 ? std::string("-") : std::to_string(v) + " %"; };
    auto& rows = all["battery"].rows;
    Row level;
    level.label = t.tr("cards.batt_level", "Charge level");
    level.value = [this, battery, percent]() {
        Battery::read(battery, m_core.threadPool());
        return percent(battery->percent);
    };
    level.subline = [battery]() {
        auto& i = nxui::I18n::instance();
        if (battery->plugged < 0) return std::string();
        if (battery->plugged == 0) return i.tr("cards.batt_unplugged", "Not connected");
        if (battery->charging == 0) return i.tr("cards.batt_held", "Connected, charge limited");
        return battery->percent >= 100 ? i.tr("cards.batt_full", "Fully charged") : i.tr("cards.batt_charging", "Charging");
    };
    rows.push_back(std::move(level));
    Row health;
    health.label = t.tr("cards.batt_health", "Battery health");
    health.detail = t.tr("cards.batt_health_desc", "Maximum capacity compared with a new battery");
    health.value = [battery, percent]() { return percent(battery->health); };
    rows.push_back(std::move(health));
    Row limit;
    limit.label = t.tr("cards.batt_limit", "Charge limit");
    limit.detail = t.tr("cards.batt_limit_desc", "While the console is on. In sleep mode it charges to 100%");
    limit.value = [battery]() {
        const int v = battery->limit;
        return v > 0 ? std::to_string(v) + " %" : nxui::I18n::instance().tr("cards.batt_no_limit", "No limit");
    };
    limit.onChange = [this, battery](int d) {
        static constexpr int kSteps[] = {0, 80, 85, 90, 95};
        if (battery->limit < 0) return; // not read yet
        int at = 0;
        for (int i = 0; i < 5; ++i)
            if (kSteps[i] == battery->limit) at = i;
        const int next = kSteps[(at + (d < 0 ? 4 : 1)) % 5];
        const bool ok = writeLimit(next);
        if (ok) battery->limit = next;
        else showToast(nxui::I18n::instance().tr("cards.batt_limit_failed", "The limit could not be saved"));
        DebugLog::log("[battery] limit -> %d ok=%d", next, ok ? 1 : 0);
    };
    rows.push_back(std::move(limit));
}

} // namespace cards
