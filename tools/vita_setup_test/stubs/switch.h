#pragma once
#include <cstdint>
struct SetSysFirmwareVersion { int major = 22, minor = 5, micro = 0; };
enum SplConfigItem : int {};
#define R_SUCCEEDED(x) ((x) == 0)
inline int setsysGetFirmwareVersion(SetSysFirmwareVersion*) { return 0; }
inline int splGetConfig(SplConfigItem, std::uint64_t* o) { *o = 0; return 0; }
