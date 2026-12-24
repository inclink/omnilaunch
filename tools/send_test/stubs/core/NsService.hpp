#pragma once
// A console with a few games: 1 on the micro SD, 2 in the memory, 3 in both.
#include <cstdint>
#include <cstring>
#include <switch.h>
extern "C" {
#include "switch/services/ncm_types.h"
}
struct NsApplicationOccupiedSize { u8 unk_x0[0x80]; };
inline Result nsCalculateApplicationOccupiedSize(std::uint64_t id, NsApplicationOccupiedSize* o) {
    std::memset(o, 0, sizeof(*o)); const auto put = [&](int k, int where, s64 v) { o->unk_x0[k * 0x20] = u8(where); std::memcpy(o->unk_x0 + k * 0x20 + 8, &v, 8); };
    if (id != 2) put(0, 5, s64(id * 1700 + 350) << 20); if (id == 2 || id == 3) put(1, 4, s64(id * 900) << 20); if (id == 7) put(2, 2, s64(9) << 30); return id == 6; }
inline Result nsGetFreeSpaceSize(NcmStorageId w, s64* v) { *v = w == 5 ? s64(61) << 30 : s64(2) << 30; return 0; }
inline Result nsGetTotalSpaceSize(NcmStorageId w, s64* v) { *v = w == 5 ? s64(238) << 30 : s64(26) << 30; return 0; }
namespace switchu::menu { inline Result ensureNsService(const char*) { return 0; } }
