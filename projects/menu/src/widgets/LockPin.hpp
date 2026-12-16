#pragma once
// Optional PIN of the lock screen (OmniLaunch-Mod): 4 to 8 digits, kept as a
// salted SHA-256 plus its length in sdmc:/config/OmniLaunch/lock_pin.
// Forgotten PIN: delete that file from a computer. There is no button combo
// that clears it on purpose, or anybody holding the console could.
// It keeps curious people out of the menu; it does not protect the card.
#include <cstddef>
#include <string>

namespace lockpin {

inline constexpr const char* kPath = "sdmc:/config/OmniLaunch/lock_pin";
inline constexpr std::size_t kMin = 4, kMax = 8;

/// Digits of the stored PIN, 0 when there is none.
std::size_t storedLength();
bool check(const std::string& pin);
/// An empty `pin` removes it. False on a bad PIN or a write that failed.
bool save(const std::string& pin);

} // namespace lockpin
