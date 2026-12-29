#pragma once

#include <cstdint>
#include <string>

namespace switchu::activity {

/// Names of titles, also of those that are no longer installed.
class ActivityLogManager {
public:
    static std::uint64_t canonicalTitleId(std::uint64_t titleId);
    static std::string resolveTitleName(std::uint64_t titleId);
};

} // namespace switchu::activity
