#pragma once
#include <cstdarg>
#include <cstdio>
struct DebugLog { static void log(const char* f, ...) { va_list a; va_start(a, f); std::printf("   log "); std::vprintf(f, a); std::printf("\n"); va_end(a); } };
