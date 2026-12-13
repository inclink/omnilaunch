#pragma once
#include <x86intrin.h>
#define __crc32b(a,b) ((unsigned)(a)^(unsigned)(b))
#define __crc32h(a,b) ((unsigned)(a)^(unsigned)(b))
#define __crc32w(a,b) ((unsigned)(a)^(unsigned)(b))
#define __crc32d(a,b) ((unsigned)(a)^(unsigned)(b))
#define __crc32cb(a,b) ((unsigned)(a)^(unsigned)(b))
#define __crc32ch(a,b) ((unsigned)(a)^(unsigned)(b))
#define __crc32cw(a,b) ((unsigned)(a)^(unsigned)(b))
#define __crc32cd(a,b) ((unsigned)(a)^(unsigned)(b))
