#pragma once
#include <cstdint>
#include <string>
namespace switchu::menu::playtime { inline std::string format(std::uint64_t ns) { const auto m = ns / 60000000000ULL; return ns == 0 ? "" : m >= 60 ? std::to_string(m / 60) + " h " + std::to_string(m % 60) + " min" : std::to_string(m) + " min"; } }
