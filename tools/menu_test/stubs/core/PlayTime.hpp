#pragma once
namespace switchu::menu::playtime { inline std::string format(std::uint64_t s) { return std::to_string(s / 3600) + " h " + std::to_string(s / 60 % 60) + " min"; } }
