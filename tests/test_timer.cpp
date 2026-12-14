// g++ -O2 -I../inc test_timer.cpp ../src/MemCard.cpp ../src/Spu.cpp ../src/PsxBus.cpp ../src/Cdrom.cpp ../src/Gpu.cpp ../src/Gte.cpp ../src/R3000.cpp -o test_timer && ./test_timer
#include <stdio.h>
#include <string.h>
#include "PsxBus.h"
static int fails = 0;
#define CHECK(cond, msg) do { if (!(cond)) { printf("GAGAL: %s (baris %d)\n", msg, __LINE__); fails++; } else printf("ok    : %s\n", msg); } while (0)
static unsigned char ram[0x200000], bios[0x80000];
int main()
    {
    CPsxBus bus; bus.SetMemory(ram, bios); bus.Reset();
    // BIOS kosong (semua nop): CPU hanya menggeser waktu
    bus.Write16(0xBF801124, 0x0200 | 0x10 | 0x08 | 0x40); bus.Write16(0xBF801128, 100);          // timer2: sysclk/8, IRQ di target, reset di target, berulang
    bus.RunTimed(8 * 100 + 8);
    CHECK(bus.s.istat & (1u << 6), "timer2: IRQ6 di target 100 (sysclk/8 -> 800 siklus)");
    CHECK(bus.Read16(0xBF801120) < 100, "timer2: counter di-reset setelah mencapai target");
    bus.s.istat = 0; bus.RunTimed(8 * 100); CHECK(bus.s.istat & (1u << 6), "timer2 berulang: IRQ muncul lagi");

    bus.s.istat = 0; bus.Write16(0xBF801114, 0x0010 | 0x0000); bus.Write16(0xBF801118, 50);       // timer1 sysclk, IRQ di target, satu kali
    bus.RunTimed(60); CHECK(bus.s.istat & (1u << 5), "timer1: IRQ5 satu kali di target 50");
    bus.s.istat = 0; bus.RunTimed(70000); CHECK(!(bus.s.istat & (1u << 5)), "timer1 mode sekali: tidak berulang");

    bus.s.istat = 0; bus.Write16(0xBF801104, 0x0020 | 0x0040);                                     // timer0: IRQ di 0xFFFF, berulang
    bus.RunTimed(65536 + 100); CHECK(bus.s.istat & (1u << 4), "timer0: IRQ4 saat melewati 0xFFFF");

    bus.Write16(0xBF801104, 0x0000); bus.RunTimed(1000);
    { unsigned c = bus.Read16(0xBF801100); CHECK(c >= 990 && c <= 1010, "counter bebas = jumlah siklus (~1000)"); }
    bus.Write16(0xBF801104, 0x0008); bus.Write16(0xBF801108, 20); bus.RunTimed(25);
    { unsigned m = bus.Read16(0xBF801104); CHECK(m & 0x800, "mode: bit 'target tercapai' (11) terset");  CHECK(!(bus.Read16(0xBF801104) & 0x800), "bit 11 terhapus setelah dibaca"); }
    bus.Write16(0xBF801124, 0x0001); bus.Write16(0xBF801120, 5); bus.RunTimed(1000);              // timer2 sinkron mode 0 = berhenti
    CHECK(bus.Read16(0xBF801120) == 5, "timer2 sinkron mode 0: counter berhenti");
    printf("\n%s (%d gagal)\n", fails ? "ADA YANG GAGAL" : "SEMUA UJI LULUS", fails);
    return fails ? 1 : 0;
    }
