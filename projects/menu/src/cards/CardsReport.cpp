// Settings › System › Save report (Ronda 87): the logs of Prisma in one ZIP
// (core/Report), what it found wrong on the screen, and sending it with
// LocalSend. The menu and the daemon let go of their logs first (rotateLogs);
// the overlay copies its own when it sees report_ask.txt.

#include "cards/CardsHomeActivity.hpp"
#include "core/DebugLog.hpp"
#include "core/PrismaFolder.hpp"
#include "core/Report.hpp"
#include "core/ReportServer.hpp"
#include "home/HomeCore.hpp"
#include "launcher/AppletLauncher.hpp"
#include "net/NetService.hpp"
#include "settings/TextEntryScreen.hpp"
#include "widgets/OverlayDialog.hpp"
#include <nxui/Application.hpp>
#include <nxui/core/Font.hpp>
#include <nxui/core/I18n.hpp>
#include <nlohmann/json.hpp>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <thread>
#ifdef SWITCHU_MENU
#include <switch.h>
#include <switchu/sd_commit.hpp>
#include <sys/statvfs.h>
#endif

namespace cards {

#ifdef SWITCHU_MENU

namespace {
constexpr const char* kAsk = "sdmc:/config/OmniLaunch/report_ask.txt";
constexpr const char* kOverlayCopy = "sdmc:/config/OmniLaunch/overlay-reporte.log";
constexpr const char* kFolder = "sdmc:/Prisma HOME/Reportes";

template <class... A> std::string text(const char* f, A... a) {
    char b[160];
    std::snprintf(b, sizeof(b), f, a...);
    return b;
}
} // namespace

struct CardsHomeActivity::ReportJob {
    std::shared_ptr<report::Output> out = std::make_shared<report::Output>();
    std::future<void> work; // the menu waits for it to end before it closes
};

struct CardsHomeActivity::ReportSend {
    std::string path, note;
    bool ask = true, sending = false;
    std::atomic<bool> done{false};
    int status = 0, number = 0; // what the service answered; 0: nothing did
};

void CardsHomeActivity::startReport() {
    auto& t = nxui::I18n::instance();
    if (m_report)
        return;
    report::Input in;
    in.folder = kFolder;
    in.now = std::time(nullptr);
    const std::string language = t.tr("cards.report_language", "en");
    in.spanish = language == "es";
    in.secrets.push_back(m_core.config().steamGridDbApiKey);
    auto fact = [&](const char* name, std::string value) { in.facts.emplace_back(name, std::move(value)); };
    fact("Prisma HOME", localVersion() + " (build " + std::to_string(localBuild()) + ")");
    SetSysFirmwareVersion fw{};
    if (R_SUCCEEDED(setsysGetFirmwareVersion(&fw))) fact("Firmware", fw.display_version);
    u64 ams = 0;
    if (R_SUCCEEDED(splGetConfig(static_cast<SplConfigItem>(65000), &ams)))
        fact("Atmosphere", text("%u.%u.%u", static_cast<unsigned>((ams >> 56) & 0xFF), static_cast<unsigned>((ams >> 48) & 0xFF),
                                static_cast<unsigned>((ams >> 40) & 0xFF)));
    SetSysProductModel model = SetSysProductModel_Invalid;
    if (R_SUCCEEDED(setsysGetProductModel(&model))) fact("Model", text("%d", static_cast<int>(model)));
    fact("Mode", appletGetOperationMode() == AppletOperationMode_Console ? "TV" : "handheld");
    fact("Battery", text("%d %%%s", m_status.batteryPercent, m_status.charging ? ", charging" : ""));
    fact("Wi-Fi", text("%d", m_status.wifiBars));
    u64 total = 0, used = 0;
    svcGetInfo(&total, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0);
    svcGetInfo(&used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);
    fact("Menu memory", text("%llu of %llu MB", static_cast<unsigned long long>(used >> 20), static_cast<unsigned long long>(total >> 20)));
    auto& gpu = app().gpu();
    fact("Images", text("%llu of %llu MB, texts %zu KB, pinned %d", static_cast<unsigned long long>(gpu.imageMemoryUsed() >> 20),
                        static_cast<unsigned long long>(gpu.imageMemoryBudget() >> 20), nxui::Font::totalCacheBytes() / 1024,
                        nxui::GpuDevice::resourcesPinned() ? 1 : 0));
    fact("Menu open for", text("%d min", static_cast<int>(m_time / 60.f)));
    fact("Games", std::to_string(m_catalog.installedCount()));
    fact("Overlay", overlayOn() ? "on" : "off");
    fact("External storage", text("%d, module %u", usbDrive().count, usbDrive().module));
    struct statvfs st{};
    if (statvfs("sdmc:/", &st) == 0) {
        const double free = static_cast<double>(st.f_bavail) * static_cast<double>(st.f_frsize) / 1e9;
        fact("micro SD free", text("%.1f GB of %.1f GB", free, static_cast<double>(st.f_blocks) * static_cast<double>(st.f_frsize) / 1e9));
        if (free < 1.0)
            in.problems.push_back(t.tr("cards.report_low_space", "Little space left on the micro SD card") + text(": %.1f GB", free));
    }

    std::error_code ec;
    std::filesystem::remove(kOverlayCopy, ec);
    const bool overlay = overlayOn();
    if (overlay)
        if (std::FILE* f = std::fopen(kAsk, "w")) std::fclose(f);
    m_core.launcher().rotateLogs();
    m_report = std::make_shared<ReportJob>();
    auto job = m_report;
    try {
        job->work = std::async(std::launch::async, [out = job->out, in, overlay]() {
            // The daemon starts a new log at once; the overlay looks now and then.
            std::error_code e;
            for (int i = 0; i < 24 && (i < 5 || (overlay && !std::filesystem::exists(kOverlayCopy, e))); ++i)
                std::this_thread::sleep_for(std::chrono::milliseconds(200));
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
            std::filesystem::remove(kAsk, e);
            *out = report::make(in);
            switchu::commitSdCard("report");
        });
    } catch (...) {
        m_report.reset();
        showToast(t.tr("cards.report_failed", "The report could not be saved"));
        return;
    }
    m_audio.playSfx(Sfx::ConfirmPositive);
    showToast(t.tr("cards.report_making", "Creating the report..."), "copy");
}

// What goes and to whom, before anything leaves the console.
void CardsHomeActivity::askSendReport() {
    auto& t = nxui::I18n::instance();
    m_reportSend->ask = false;
    std::string body = t.tr("cards.report_send_body", "The report goes to the developer of Prisma HOME. It has the logs of the console, its version and the names of installed games. It has no passwords, keys or captures.");
    if (!m_reportSend->note.empty()) body += "\n\n" + t.tr("cards.report_send_said", "What happened:") + " " + m_reportSend->note;
    m_audio.playSfx(Sfx::ModalShow);
    m_userSelect->show(t.tr("cards.report_send_title", "Send the report?"), body,
                       {{t.tr("cards.report_send_no", "Cancel"), [this]() { m_reportSend.reset(); }, true},
                        {t.tr("cards.report_send_note", "Describe the problem"), [this]() {
                             auto& tr = nxui::I18n::instance();
                             requestText(tr.tr("cards.report_send_note", "Describe the problem"),
                                         tr.tr("cards.report_send_guide", "What was being done and what happened. Do not write personal data."),
                                         m_reportSend->note, [this](const std::string& v) {
                                             if (m_reportSend) { m_reportSend->note = v; m_reportSend->ask = true; }
                                         }, 200);
                             if (m_text) m_text->onCancel([this]() { if (m_reportSend) m_reportSend->ask = true; });
                         }, true},
                        {t.tr("cards.send_go", "Send"), [this]() { sendReport(); }, true}}, 2, [this]() { m_reportSend.reset(); });
    focusManager().setFocus(m_userSelect.get());
}

void CardsHomeActivity::sendReport() {
    auto& t = nxui::I18n::instance();
    auto job = m_reportSend;
    if (!job || job->sending) return;
    job->sending = true;
    net::NetService* service = &m_core.net();
    try {
        (void)m_core.threadPool().submit([job, service]() {
            try {
                std::ifstream f(job->path, std::ios::binary);
                net::Request req;
                req.method = "POST";
                req.url = report::kServer;
                req.body.assign(std::istreambuf_iterator<char>(f), {});
                req.headers = {"Content-Type: application/zip", "Expect:"};
                std::string note;
                for (const char c : job->note) { // a header only takes plain letters
                    char hex[4];
                    std::snprintf(hex, sizeof(hex), "%%%02X", static_cast<unsigned>(static_cast<unsigned char>(c)));
                    note += hex;
                }
                if (!note.empty()) req.headers.push_back("X-Prisma-Note: " + note);
                req.maxBytes = 16u << 10;
                req.timeoutMs = 180000;
                req.waitOnlineMs = 8000;
                if (!req.body.empty()) {
                    const net::Response res = service->request(req);
                    job->status = static_cast<int>(res.status);
                    if (res.ok()) job->number = nlohmann::json::parse(res.body).value("number", 0);
                    DebugLog::log("[report] sent %zu bytes: HTTP %d %s, number %d", req.body.size(), job->status, res.error.c_str(), job->number);
                }
            } catch (const std::exception& e) {
                DebugLog::log("[report] send: %s", e.what());
            } catch (...) {
            }
            job->done.store(true);
        });
    } catch (...) {
        job->done.store(true);
    }
    showToast(t.tr("cards.report_sending", "Sending the report..."), "copy");
}

void CardsHomeActivity::pollReportSend() {
    if (!m_reportSend || !m_userSelect || m_userSelect->isActive() || (m_text && m_text->isActive())) return;
    if (m_reportSend->ask) { askSendReport(); return; }
    if (!m_reportSend->sending || !m_reportSend->done.load()) return;
    const auto job = std::exchange(m_reportSend, nullptr);
    auto& t = nxui::I18n::instance();
    const bool sent = job->number > 0;
    std::string body;
    if (sent) body = t.tr("cards.report_sent_body", "Keep this number to ask about the report:") + " " + std::to_string(job->number);
    else if (job->status == 413) body = t.tr("cards.report_too_big", "The report is too large. It can be sent with LocalSend.");
    else if (job->status == 429) body = t.tr("cards.report_later", "Too many reports were sent. Try again later.");
    else body = t.tr("cards.report_not_sent_body", "The service could not be reached. The report is still saved on the micro SD card.");
    m_audio.playSfx(sent ? Sfx::ConfirmPositive : Sfx::ToggleOff);
    m_userSelect->show(sent ? t.tr("cards.report_sent", "Report sent") : t.tr("cards.report_not_sent", "The report was not sent"), body,
                       {{t.tr("cards.report_close", "Close"), []() {}, true}}, 0, {});
    focusManager().setFocus(m_userSelect.get());
}

void CardsHomeActivity::pollReport() {
    pollReportSend();
    if (!m_report || m_report->work.wait_for(std::chrono::seconds(0)) != std::future_status::ready || !m_userSelect ||
        m_userSelect->isActive())
        return;
    auto& t = nxui::I18n::instance();
    try { m_report->work.get(); } catch (...) { *m_report->out = {}; }
    const report::Output out = std::move(*m_report->out);
    m_report.reset();
    DebugLog::log("[report] ok=%d %llu bytes, %zu problems", out.ok ? 1 : 0, static_cast<unsigned long long>(out.size), out.problems.size());
    if (!out.ok) {
        m_audio.playSfx(Sfx::ToggleOff);
        showToast(t.tr("cards.report_failed", "The report could not be saved"));
        return;
    }
    std::string body;
    if (out.problems.empty()) {
        body = t.tr("cards.report_fine", "No known problems in the last 7 days.");
    } else {
        body = t.tr("cards.report_found", "Found in the last 7 days:");
        constexpr std::size_t kLines = 4;
        for (std::size_t i = 0; i < out.problems.size() && i < kLines; ++i) body += "\n" + out.problems[i];
        if (out.problems.size() > kLines) body += "\n+" + std::to_string(out.problems.size() - kLines);
    }
    body += "\n\n" + t.tr("cards.report_where", "Saved in Prisma HOME/Reportes");
    m_audio.playSfx(Sfx::ModalShow);
    const bool online = report::kServer[0] != '\0' && !m_reportSend && out.size <= report::kMostToSend;
    std::vector<OverlayDialog::ButtonDef> buttons{{t.tr("cards.report_close", "Close"), []() {}, true},
        {online ? t.tr("cards.report_localsend", "To a phone or PC") : t.tr("cards.send_go", "Send"), [this, path = out.path]() {
             m_sheet.close();
             openMusicShare({path}, true);
         }, true}};
    if (online)
        buttons.push_back({t.tr("cards.report_send_go", "To Prisma HOME"), [this, path = out.path]() {
                               m_reportSend = std::make_shared<ReportSend>();
                               m_reportSend->path = path; // asked when this window is gone
                           }, true});
    const int last = static_cast<int>(buttons.size()) - 1;
    m_userSelect->show(t.tr("cards.report_done", "Report saved"), body, std::move(buttons), last, {});
    focusManager().setFocus(m_userSelect.get());
}

#endif

} // namespace cards
