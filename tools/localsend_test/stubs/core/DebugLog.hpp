#pragma once
#include <cstdio>
namespace DebugLog { template <class... A> void log(const char* f, A... a) { std::printf("    "); std::printf(f, a...); std::printf("\n"); std::fflush(stdout); } }
