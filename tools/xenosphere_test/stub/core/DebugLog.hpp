#pragma once
#include <cstdio>
struct DebugLog { template <class... T> static void log(const char* f, T... a) { std::printf("      "); std::printf(f, a...); std::puts(""); } };
