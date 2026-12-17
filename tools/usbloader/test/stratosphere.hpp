// Just enough of Atmosphère's library to build the module's writing code on a
// computer (test.sh). Nothing here goes to the console.
#pragma once
#include <algorithm>
#include <atomic>
#include <cinttypes>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <strings.h>
#include <limits>
#include <memory>
#include <mutex>
#include <new>
#include <utility>
using u8 = uint8_t; using u16 = uint16_t; using u32 = uint32_t; using u64 = uint64_t;
using s32 = int32_t; using s64 = int64_t;
namespace ams {
struct Result { u32 v = 0; bool IsSuccess() const { return v == 0; } };
inline Result ResultSuccess() { return {}; }
constexpr unsigned long long operator""_KB(unsigned long long n) { return n << 10; }
constexpr unsigned long long operator""_MB(unsigned long long n) { return n << 20; }
constexpr unsigned long long operator""_GB(unsigned long long n) { return n << 30; }
struct TimeSpan { s64 ns = 0; };
namespace os {
struct SdkRecursiveMutex : std::recursive_mutex { constexpr SdkRecursiveMutex() = default; bool IsLockedByCurrentThread() const { return true; } };
struct Tick { TimeSpan ToTimeSpan() const { return {}; } Tick operator-(Tick) const { return {}; } };
inline Tick GetSystemTick() { return {}; }
}
namespace util {
inline int SNPrintf(char *d, size_t n, const char *f, ...) { va_list a; va_start(a, f); int r = vsnprintf(d, n, f, a); va_end(a); return r; }
inline void Strlcpy(char *d, const char *s, size_t n) { snprintf(d, n, "%s", s); }
inline int Strnicmp(const char *a, const char *b, int n) { return strncasecmp(a, b, n); }
}
namespace fs {
enum class OperationId { Invalidate, QueryRange };
struct QueryRangeInfo { void Clear() {} };
struct ResultNullptrArgument { operator Result() const { return {1001}; } };
struct ResultInvalidSize { operator Result() const { return {1002}; } };
struct ResultUnsupportedOperation { operator Result() const { return {1003}; } };
struct ResultUnsupportedOperateRangeForFileStorage { operator Result() const { return {1004}; } };
struct IStorage {
    virtual ~IStorage() = default;
    virtual Result Read(s64, void *, size_t) = 0;
    virtual Result Write(s64, const void *, size_t) = 0;
    virtual Result Flush() = 0;
    virtual Result SetSize(s64) = 0;
    virtual Result GetSize(s64 *) = 0;
    virtual Result OperateRange(void *, size_t, OperationId, s64, s64, const void *, size_t) = 0;
    static Result CheckAccessRange(s64 o, s64 n, s64 t) { return {o < 0 || n < 0 || o + n > t ? 1005u : 0u}; }
    static Result CheckOffsetAndSize(s64, s64) { return {}; }
};
namespace impl { struct Newable {}; }
template <class T> std::shared_ptr<T> AllocateShared() { return std::make_shared<T>(); }
}
}
#define R_SUCCEEDED(r) ((r).v == 0)
#define R_FAILED(r) ((r).v != 0)
#define R_SUCCEED() return ::ams::Result{}
#define R_SUCCEED_IF(c) do { if (c) return ::ams::Result{}; } while (0)
#define R_THROW(r) return ::ams::Result(r)
#define R_RETURN(r) return (r)
#define R_UNLESS(c, r) do { if (!(c)) return ::ams::Result(r); } while (0)
#define R_TRY(r) do { const ::ams::Result r_ = (r); if (r_.v) return r_; } while (0)
#define R_DISCARD(r) static_cast<void>(r)
#define AMS_ASSERT(...) static_cast<void>(0)
#define AMS_UNUSED(...) ::ams::unused(__VA_ARGS__)
namespace ams { template <class... T> void unused(T &&...) {} }
#define NON_COPYABLE(c) c(const c &) = delete; c &operator=(const c &) = delete
#define NON_MOVEABLE(c) c(c &&) = delete
#define R_DEFINE_NAMESPACE_RESULT_MODULE(ns, n) static_assert(true)
#define R_DEFINE_ERROR_RESULT(name, n) struct Result##name { operator ::ams::Result() const { return {n}; } static bool Includes(::ams::Result r) { return r.v == n; } }
