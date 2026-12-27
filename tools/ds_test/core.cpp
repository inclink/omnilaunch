// The DS emulator without its screen: opens a game with the open BIOS, from a
// .nds and a .zip, with and without the JIT, and goes back to where it was left.
#include <pthread.h>
#include <semaphore.h>
#include <unistd.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <chrono>
#include <string>
#include "Config.h"
#include "FrontendUtil.h"
#include "GPU.h"
#include "NDS.h"
#include "NDSCart.h"
#include "Platform.h"
#include "SPI.h"
#include "SPU.h"
#include "CRC32.h"
namespace Config { int ConsoleType = 0, DirectBoot = 1, SavestateRelocSRAM = 0; ConfigEntry PlatformConfigFile[] = {{"", -1, nullptr, 0, nullptr, 0}}; }
void capture_retroachievements_state(FILE*) {}
int restore_retroachievements_state(FILE*) { return 0; }
namespace Platform {
void StopEmu() {}
FILE* OpenFile(const char* p, const char* m, bool) { return fopen(p, m); }
FILE* OpenLocalFile(const char* p, const char* m) { return p[0] ? fopen(p, m) : nullptr; }
FILE* OpenDataFile(const char* p) { return fopen(p, "rb"); }
struct T { pthread_t t; std::function<void()> f; };
Thread* Thread_Create(std::function<void()> f) { T* t = new T{{}, f}; pthread_create(&t->t, nullptr, [](void* a) -> void* { ((T*)a)->f(); return nullptr; }, t); return (Thread*)t; }
void Thread_Free(Thread* t) { delete (T*)t; }
void Thread_Wait(Thread* t) { pthread_join(((T*)t)->t, nullptr); }
Semaphore* Semaphore_Create() { sem_t* s = new sem_t; sem_init(s, 0, 0); return (Semaphore*)s; }
void Semaphore_Free(Semaphore* s) { delete (sem_t*)s; }
void Semaphore_Reset(Semaphore* s) { while (sem_trywait((sem_t*)s) == 0) {} }
void Semaphore_Wait(Semaphore* s) { while (sem_wait((sem_t*)s)) {} }
void Semaphore_Post(Semaphore* s, int n) { while (n-- > 0) sem_post((sem_t*)s); }
Mutex* Mutex_Create() { auto* m = new pthread_mutex_t; pthread_mutex_init(m, nullptr); return (Mutex*)m; }
void Mutex_Free(Mutex* m) { delete (pthread_mutex_t*)m; }
void Mutex_Lock(Mutex* m) { pthread_mutex_lock((pthread_mutex_t*)m); }
void Mutex_Unlock(Mutex* m) { pthread_mutex_unlock((pthread_mutex_t*)m); }
bool Mutex_TryLock(Mutex* m) { return pthread_mutex_trylock((pthread_mutex_t*)m) == 0; }
void Sleep(u64 us) { usleep(us); }
bool MP_Init() { return false; } void MP_DeInit() {} int MP_SendPacket(u8*, int) { return 0; } int MP_RecvPacket(u8*, bool) { return 0; }
bool LAN_Init() { return false; } void LAN_DeInit() {} int LAN_SendPacket(u8*, int) { return 0; } int LAN_RecvPacket(u8*) { return 0; }
}
static void picture(const std::string& name) {
    FILE* f = fopen(name.c_str(), "wb"); fprintf(f, "P6 256 384 255\n");
    for (int s = 0; s < 2; ++s) for (int i = 0; i < 256 * 192; ++i) { const u32 p = GPU::Framebuffer[GPU::FrontBuffer][s][i]; const u8 c[3] = {u8(p >> 16), u8(p >> 8), u8(p)}; fwrite(c, 1, 3, f); }
    fclose(f);
}
static u32 screen() { return CRC32((u8*)GPU::Framebuffer[GPU::FrontBuffer][0], 256 * 192 * 4) ^ CRC32((u8*)GPU::Framebuffer[GPU::FrontBuffer][1], 256 * 192 * 4); }
static double run(int n) { const auto a = std::chrono::steady_clock::now(); for (int i = 0; i < n; ++i) { NDS::SetKeyMask(0xFFF); NDS::RunFrame(); s16 b[2048]; SPU::ReadOutput(b, 1024); } return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - a).count() / n; }
int main(int argc, char** argv) {
    const std::string rom = argv[1], out = argv[2]; const bool jit = atoi(argv[3]); const int frames = argc > 4 ? atoi(argv[4]) : 300;
    Config::Load(); Config::JIT_Enable = jit; SPI_Firmware::DefaultLanguage = 5;
    strcpy(Config::BIOS9Path, "no9"); strcpy(Config::BIOS7Path, "no7"); strcpy(Config::FirmwarePath, "nofw");
    Frontend::Init_ROM(); NDS::Init(); GPU::InitRenderer(0); GPU::RenderSettings rs{false, 1, false}; GPU::SetRenderSettings(0, rs);
    const int r = Frontend::LoadROM(rom.c_str(), 0); printf("load %d free %d size %u sav %s lang %d\n", r, NDS::FreeBIOS, NDSCart::CartROMSize, Frontend::SRAMPath[0], NDS::ARM9Read8(0x027FFCE4) & 7);
    if (r) return 1;
    const double ms = run(frames); const u32 a = screen(); picture(out + ".ppm");
    printf("%.1f ms, screen %08X, pc9 %08X pc7 %08X\n", ms, a, NDS::GetPC(0), NDS::GetPC(1));
    const std::string state = out + ".mla";
    if (!Frontend::SaveState(state.c_str())) return 2;
    run(60); const u32 later = screen(), t1 = CRC32(NDS::MainRAM, 0x400000);
    if (!Frontend::LoadState(state.c_str())) return 3;
    run(60); const u32 again = screen(), t2 = CRC32(NDS::MainRAM, 0x400000);
    printf("resume: %s\n", later == again && t1 == t2 ? "same" : "DIFFERENT");
    printf("reset %d\n", Frontend::Reset()); run(frames); printf("after reset %s\n", screen() == a ? "same" : "different");
    NDS::DeInit(); return 0;
}
