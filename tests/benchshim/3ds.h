// Host shim of the libctru calls used by bench/bench_3ds.cpp (tests/bench_host.sh): lets the whole
// benchmark flow run on a PC to catch crashes and logic errors. Timings on the PC mean nothing.
#pragma once
#include <chrono>
#include <cstdint>
#include <cstdio>
typedef uint8_t u8; typedef uint32_t u32; typedef uint64_t u64; typedef int32_t Result;
#define R_SUCCEEDED(r) ((r) >= 0)
#define SYSCLOCK_ARM11 268111856ULL
enum { MEMREGION_APPLICATION = 1, GFX_BOTTOM = 1, KEY_START = 8 };
inline u64 svcGetSystemTick() {
    using namespace std::chrono;
    return (u64)(duration_cast<nanoseconds>(steady_clock::now().time_since_epoch()).count() * (SYSCLOCK_ARM11 / 1e9));
}
inline Result CFGU_GetSystemModel(u8* m) { *m = 1; return 0; }
inline Result APT_CheckNew3DS(bool* b) { *b = false; return 0; }
inline u32 osGetMemRegionFree(int) { return 40u << 20; }
inline u32 linearSpaceFree() { return 20u << 20; }
inline u32 vramSpaceFree() { return 4u << 20; }
inline Result ndspInit() { return -1; }
inline void ndspExit() {}
inline void* consoleInit(int, void*) { return nullptr; }
inline bool aptMainLoop() { return true; }
inline void hidScanInput() {}
inline u32 hidKeysDown() { return KEY_START; }
inline void gspWaitForVBlank() {}
