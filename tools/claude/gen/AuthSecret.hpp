#pragma once
namespace switchu::auth {
inline constexpr const char* kAuthKeyId = "";
inline constexpr const char* kAuthSecret = "";
inline constexpr bool hasAuthSecret() { return kAuthSecret[0] != 0; }
}
