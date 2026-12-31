#pragma once
#include <cstdint>
#include <cstring>
using u64 = std::uint64_t; using s32 = std::int32_t; using Result = int;
#define R_SUCCEEDED(x) ((x) == 0)
#define R_FAILED(x) ((x) != 0)
extern std::uint32_t g_version; extern std::uint8_t g_build[8]; extern std::uint8_t g_on;
enum { NcmContentMetaType_Application = 0x80, NcmContentMetaType_Patch = 0x81 };
struct NsApplicationContentMetaStatus { int meta_type; std::uint32_t version; };
namespace switchu { inline bool commitSdCard(const char*) { return true; } namespace menu { inline Result ensureNsService(const char*) { return 0; } } }
inline Result nsListApplicationContentMetaStatus(u64, s32, NsApplicationContentMetaStatus* o, s32, s32* n) { o[0] = {0x80, 0}; o[1] = {0x81, g_version}; *n = 2; return 0; }
struct LoaderModuleInfo { std::uint8_t build_id[32]; u64 a, b; };
inline Result pmdmntInitialize() { return 0; } inline void pmdmntExit() {} inline Result pmdmntGetProcessId(u64* p, u64) { *p = 9; return 0; }
inline Result ldrDmntInitialize() { return 0; } inline void ldrDmntExit() {}
inline Result ldrDmntGetProcessModuleInfo(u64, LoaderModuleInfo* m, std::size_t, s32* n) { std::memcpy(m[1].build_id, g_build, 8); *n = 2; return 0; }
inline Result setsysGetSettingsItemValue(const char*, const char*, void* o, std::size_t, u64* n) { *static_cast<std::uint8_t*>(o) = g_on; *n = 1; return 0; }
