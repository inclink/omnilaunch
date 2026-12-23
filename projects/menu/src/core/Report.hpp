#pragma once
// "Save report" (Ronda 87): every log of Prisma in one ZIP, with a summary that
// says first whether something is wrong. Only files and text, no console calls:
// tools/report_test runs it on the PC.
//
// Never in it: config.json (it has the SteamGridDB key), the key shared with
// another console, prod.keys, the PIN, passwords or captures. The key is also
// taken out of any line that has it.
#include <cstdint>
#include <ctime>
#include <string>
#include <utility>
#include <vector>

namespace report {

struct Input {
    std::string root = "sdmc:/";
    std::string folder;                 // where the ZIP goes
    std::vector<std::pair<std::string, std::string>> facts; // of the console now
    std::vector<std::string> problems;  // seen now, not in a log
    std::vector<std::string> secrets;
    std::time_t now = 0;
    bool spanish = true;
};
struct Output {
    bool ok = false;
    std::string path, error;            // the ZIP; why not
    std::uint64_t size = 0;
    std::vector<std::string> problems;  // short, for the screen; none = all well
};
/// Blocks (it reads some megabytes): on a worker.
Output make(const Input& in);

} // namespace report
