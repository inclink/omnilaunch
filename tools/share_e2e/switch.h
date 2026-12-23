#pragma once
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <time.h>
#include <arpa/inet.h>
typedef uint32_t u32; typedef int64_t s64; typedef uint32_t Result;
enum TT{AppletType_None}; 
#define R_FAILED(x) ((x)!=0)
#define R_SUCCEEDED(x) ((x)==0)
#define MAKERESULT(a,b) 1
#define MAKEHOSVERSION(a,b,c) 1
struct SetSysFirmwareVersion{int major,minor,micro;}; struct SetSysDeviceNickName{char nickname[0x80];};
struct SocketInitConfig{int num_bsd_sessions,tcp_tx_buf_size,tcp_rx_buf_size,tcp_tx_buf_max_size,tcp_rx_buf_max_size,udp_tx_buf_size,udp_rx_buf_size,sb_efficiency;};
enum{NifmServiceType_User};
static inline Result ok(){return 0;}
#define smInitialize ok
#define setsysInitialize ok
#define fsInitialize ok
#define fsdevMountSdmc ok
#define fsdevUnmountAll ok
#define fsExit ok
#define smExit ok
#define setsysExit ok
#define nifmExit ok
#define socketExit ok
#define diagAbortWithResult(x) abort()
static inline Result setsysGetFirmwareVersion(SetSysFirmwareVersion*){return 0;}
static inline void hosversionSet(int){}
static inline Result setsysGetDeviceNickname(SetSysDeviceNickName*n){strcpy(n->nickname,getenv("NICK"));return 0;}
static inline Result nifmInitialize(int){return 0;}
static inline Result nifmGetCurrentIpAddress(u32*i){*i=inet_addr(getenv("IP"));return 0;}
static inline const SocketInitConfig* socketGetDefaultInitConfig(){static SocketInitConfig c;return &c;}
static inline Result socketInitialize(const SocketInitConfig*){return 0;}
static inline void svcSleepThread(s64 n){timespec t{n/1000000000,n%1000000000};nanosleep(&t,0);}
static inline Result fsdevCommitDevice(const char*){return 0;}
struct SetSysSerialNumber { char number[0x18]; };
static inline Result setsysGetSerialNumber(SetSysSerialNumber* s) { memset(s, 0, sizeof *s); strcpy(s->number, getenv("SERIAL") ? getenv("SERIAL") : getenv("NICK")); return 0; }
// Ronda 84: what main.cpp asks for files (games are in tools/share_e2e/Games.hpp).
#include <sys/statvfs.h>
typedef uint8_t u8; typedef uint64_t u64;
enum { NcmStorageId_BuiltInUser = 4, NcmStorageId_SdCard = 5 };
struct FsFileSystem { int x; };
static inline FsFileSystem* fsdevGetDeviceFileSystem(const char*) { static FsFileSystem f; return &f; }
static inline Result fsFsGetFreeSpace(FsFileSystem*, const char*, s64* out) { struct statvfs v; statvfs(".", &v); *out = s64(v.f_bavail) * s64(v.f_frsize); return 0; }
