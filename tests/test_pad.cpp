// g++ -O2 -I../inc test_pad.cpp ../src/Cdrom.cpp ../src/Gpu.cpp ../src/PsxBus.cpp ../src/R3000.cpp -o test_pad && ./test_pad
#include <stdio.h>
#include <string.h>
#include "PsxBus.h"
static int fails = 0;
#define CHECK(cond, msg) do { if (!(cond)) { printf("GAGAL: %s (baris %d)\n", msg, __LINE__); fails++; } else printf("ok    : %s\n", msg); } while (0)
static unsigned char ram[0x200000], bios[0x80000];
int main()
    {
    CPsxBus bus; bus.SetMemory(ram, bios); bus.Reset(); bus.s.imask = 0x80;
    bus.SetPad(0, 0x4008);                                                  // Silang + Start ditekan
    bus.Write32(0xBF80104A, 0x1003);                                        // TXEN + /JOY aktif + ACK-IRQ, slot 1
    unsigned char tx[5] = { 0x01, 0x42, 0x00, 0x00, 0x00 }, rx[5];
    for (int i = 0; i < 5; i++)
        {
        bus.Write32(0xBF801040, tx[i]); bus.RunTimed(3000);
        CHECK(bus.Read32(0xBF801044) & 2, "RX FIFO terisi setelah kirim byte");
        rx[i] = (unsigned char)bus.Read32(0xBF801040);
        CHECK(!(bus.Read32(0xBF801044) & 2), "membaca JOY_DATA mengosongkan RX FIFO");
        bus.Write32(0xBF80104A, 0x1013);                                    // ack IRQ, tetap aktif
        }
    CHECK(rx[1] == 0x41 && rx[2] == 0x5A, "ID pad digital 0x41 + 0x5A");
    CHECK(rx[3] == (unsigned char)~0x08 && rx[4] == (unsigned char)~0x40, "tombol aktif-rendah: Start (rendah), Silang (tinggi)");
    CHECK(bus.s.istat & 0x80, "ACK memicu IRQ7");
    bus.Write32(0xBF80104A, 0x3003);                                        // slot 2: tak ada perangkat
    bus.Write32(0xBF801040, 0x01); bus.RunTimed(3000);
    CHECK((bus.Read32(0xBF801040) & 0xFF) == 0xFF, "slot 2 tanpa perangkat: 0xFF");
    printf("\n%s (%d gagal)\n", fails ? "ADA YANG GAGAL" : "SEMUA UJI LULUS", fails);
    return fails ? 1 : 0;
    }
