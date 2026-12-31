#pragma once
// The console's vector instructions, on another processor.
#define SIMDE_ENABLE_NATIVE_ALIASES
#include <simde/arm/neon.h>
#undef vst4q_u8
#undef vld2q_u8
static inline void vst4q_u8(uint8_t* p, uint8x16x4_t v) { simde_vst4q_u8(p, v); }
static inline uint8x16x2_t vld2q_u8(const uint8_t* p) { uint8_t a[16], b[16]; for (int i = 0; i < 16; i++) { a[i] = p[i * 2]; b[i] = p[i * 2 + 1]; } return {{vld1q_u8(a), vld1q_u8(b)}}; }
#undef vst2q_u8
static inline void vst2q_u8(uint8_t* p, uint8x16x2_t v) { uint8_t a[16], b[16]; vst1q_u8(a, v.val[0]); vst1q_u8(b, v.val[1]); for (int i = 0; i < 16; i++) { p[i * 2] = a[i]; p[i * 2 + 1] = b[i]; } }
#ifndef vshrn_n_u16
#define vshrn_n_u16(a, n) vmovn_u16(vshrq_n_u16(a, n))
#define vshrn_high_n_u16(r, a, n) vcombine_u8(r, vmovn_u16(vshrq_n_u16(a, n)))
#endif
