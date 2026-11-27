// Benchmark + pemeriksa determinisme: boot BIOS N frame, cetak MIPS dan hash keadaan (RAM, VRAM, register CPU).
//   g++ -O2 -I../inc bench.cpp <semua src inti> -o bench && ./bench BIOS.bin [frame]
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "PsxBus.h"
static unsigned long long Fnv(const void* p, size_t n, unsigned long long h = 1469598103934665603ULL)
    { const unsigned char* b = (const unsigned char*)p; for (size_t i = 0; i < n; i++) { h ^= b[i]; h *= 1099511628211ULL; } return h; }
int main(int argc, char** argv)
    {
    static unsigned char ram[0x200000], bios[0x80000]; static r_u16 vram[1024 * 512];
    FILE* f = fopen(argv[1], "rb"); if (!f || fread(bios, 1, sizeof(bios), f) != sizeof(bios)) return 1; fclose(f);
    int frames = argc > 2 ? atoi(argv[2]) : 300;
    CGpu gpu(vram); CPsxBus bus; bus.SetMemory(ram, bios); bus.SetGpu(&gpu); bus.Reset();
    const char* mode = getenv("NPSX_MODE"); if (!mode) mode = "fast";                        // interp | exact | fast
    if (!strcmp(mode, "interp")) bus.SetBlockMode(false); else if (!strcmp(mode, "exact")) bus.SetBlockMode(true, true); else bus.SetBlockMode(true, false);
    timespec a, b; clock_gettime(CLOCK_MONOTONIC, &a);
    for (int i = 0; i < frames; i++) { if (!strcmp(mode, "switch") && i % 7 == 0) bus.SetBlockMode((i / 7) % 2 == 0, true); bus.RunTimed(560000); bus.RaiseIrq(0); }   // "switch": ganti mode tiap 7 frame
    clock_gettime(CLOCK_MONOTONIC, &b);
    double t = (b.tv_sec - a.tv_sec) + (b.tv_nsec - a.tv_nsec) / 1e9;
    unsigned long long h = Fnv(ram, sizeof(ram)); h = Fnv(&bus.s.r, sizeof(bus.s.r), h);
    h = Fnv(&bus.s.pc, 4, h); h = Fnv(bus.s.cop0, sizeof(bus.s.cop0), h);
    unsigned long long hv = Fnv(vram, sizeof(vram));
    printf("[%s] %.2f s  %.1f MIPS   cpu=%016llx  vram=%016llx  pc=%08X\n", mode, t, frames * 560000.0 / t / 1e6, h, hv, bus.s.pc);
    return 0;
    }
