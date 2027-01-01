#pragma once
// Where "Send to Prisma HOME" leaves a report (Ronda 141): tools/report_server/worker.js,
// which keeps the key of GitHub and a private repository. No key goes in here.
// Empty: the service does not exist yet and the menu does not offer it.
namespace report {
inline constexpr const char* kServer = "https://prisma-reportes.grobuts12.workers.dev/reporte";
inline constexpr unsigned long long kMostToSend = 6ull * 1024 * 1024; // MAX in worker.js
} // namespace report
