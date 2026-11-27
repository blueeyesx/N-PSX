// g++ -O2 -I../inc test_memcard.cpp ../src/MemCard.cpp ../src/Spu.cpp ../src/PsxBus.cpp ../src/Cdrom.cpp ../src/Gpu.cpp ../src/Gte.cpp ../src/R3000.cpp -o test_memcard && ./test_memcard
#include <stdio.h>
#include <string.h>
#include "PsxBus.h"
static int fails = 0;
#define CHECK(cond, msg) do { if (!(cond)) { printf("GAGAL: %s (baris %d)\n", msg, __LINE__); fails++; } else printf("ok    : %s\n", msg); } while (0)

// Jalankan satu transaksi pada kartu; kembalikan semua balasan
static int Run(CMemCard& c, const r_u8* tx, int n, r_u8* rx, bool* lastAck = 0)
    { bool ack = true; c.Reset(); for (int i = 0; i < n; i++) { rx[i] = c.Transfer(tx[i], ack); } if (lastAck) *lastAck = ack; return n; }

int main()
    {
    CMemCard card;
    { const r_u8* d = card.Data(); r_u8 x = 0; for (int i = 0; i < 127; i++) x ^= d[i];
      CHECK(d[0] == 'M' && d[1] == 'C' && d[127] == x, "format: header 'MC' + checksum");
      CHECK(d[128] == 0xA0 && d[128 + 8] == 0xFF && d[15 * 128] == 0xA0, "format: direktori 15 blok bebas (0xA0)"); }

    { r_u8 tx[140], rx[140]; memset(tx, 0, sizeof(tx)); tx[0] = 0x81; tx[1] = 0x52; tx[4] = 0x00; tx[5] = 0x00;       // baca sektor 0
      bool ack; Run(card, tx, 140, rx, &ack);
      CHECK(rx[1] == 0x08 && rx[2] == 0x5A && rx[3] == 0x5D, "baca: FLAG kartu-baru (08h), ID 5A 5D");
      CHECK(rx[6] == 0x5C && rx[7] == 0x5D && rx[8] == 0x00 && rx[9] == 0x00, "baca: ack 5C 5D + alamat terkonfirmasi");
      CHECK(memcmp(rx + 10, card.Data(), 128) == 0, "baca: 128 byte data sama dengan isi kartu");
      r_u8 x = 0; for (int i = 0; i < 128; i++) x ^= card.Data()[i];
      CHECK(rx[138] == x && rx[139] == 0x47 && !ack, "baca: checksum benar, penutup 47h ('G'), byte terakhir tanpa ACK"); }

    { r_u8 tx[140], rx[140]; memset(tx, 0, sizeof(tx)); r_u8 data[128]; for (int i = 0; i < 128; i++) data[i] = (r_u8)(i * 3 + 1);
      tx[0] = 0x81; tx[1] = 0x57; tx[4] = 0x00; tx[5] = 0x05;                                                          // tulis sektor 5
      memcpy(tx + 6, data, 128); r_u8 chk = 0x00 ^ 0x05; for (int i = 0; i < 128; i++) chk ^= data[i]; tx[134] = chk;
      bool ack; Run(card, tx, 138, rx, &ack);
      CHECK(rx[135] == 0x5C && rx[136] == 0x5D && rx[137] == 0x47 && !ack, "tulis: respons 5C 5D lalu status 47h (baik)");
      CHECK(rx[6] == 0x05 && rx[7] == data[0] && rx[134] == data[127], "tulis: balasan tiap byte = byte sebelumnya");
      CHECK(memcmp(card.Data() + 5 * 128, data, 128) == 0 && card.Dirty(), "tulis: data tersimpan, kartu ditandai berubah");
      r_u8 t2[140], r2[140]; memset(t2, 0, sizeof(t2)); t2[0] = 0x81; t2[1] = 0x52; t2[5] = 0x05; Run(card, t2, 140, r2);
      CHECK(r2[1] == 0x00, "FLAG: bit kartu-baru terhapus setelah penulisan pertama");
      CHECK(memcmp(r2 + 10, data, 128) == 0, "baca ulang sektor 5 = data yang ditulis");
      tx[134] ^= 0xFF; card.ClearDirty(); r_u8 before[128]; memcpy(before, card.Data() + 5 * 128, 128); for (int i = 0; i < 128; i++) tx[6 + i] ^= 0x55;
      Run(card, tx, 138, rx); CHECK(rx[137] == 0x4E && !card.Dirty() && memcmp(card.Data() + 5 * 128, before, 128) == 0, "tulis dengan checksum salah: status 4Eh, data tidak berubah");
      memset(tx, 0, sizeof(tx)); tx[0] = 0x81; tx[1] = 0x57; tx[4] = 0x04; tx[5] = 0x00; tx[134] = 0x04; Run(card, tx, 138, rx);
      CHECK(rx[137] == 0xFF, "tulis sektor di luar 3FFh: status FFh"); }

    { r_u8 tx[140], rx[140]; memset(tx, 0, sizeof(tx)); tx[0] = 0x81; tx[1] = 0x52; tx[4] = 0x04; tx[5] = 0x00; bool ack; Run(card, tx, 12, rx, &ack);
      CHECK(rx[8] == 0xFF && rx[9] == 0xFF && !ack, "baca sektor di luar 3FFh: alamat FFFFh, berhenti"); }

    { r_u8 tx[10] = { 0x81, 0x53, 0, 0, 0, 0, 0, 0, 0, 0 }, rx[10]; bool ack; Run(card, tx, 10, rx, &ack);
      CHECK(rx[2] == 0x5A && rx[3] == 0x5D && rx[4] == 0x5C && rx[5] == 0x5D && rx[6] == 0x04 && rx[9] == 0x80 && !ack, "Get ID: 5A 5D 5C 5D 04 00 00 80"); }

    { r_u8 tx[3] = { 0x81, 0x99, 0 }, rx[3]; bool ack; Run(card, tx, 3, rx, &ack); CHECK(rx[2] == 0xFF && !ack, "perintah tak dikenal: FFh tanpa ACK"); }

    // --- lewat bus SIO0 ---
    { static unsigned char ram[0x200000], bios[0x80000]; CPsxBus bus; bus.SetMemory(ram, bios); bus.Reset(); bus.s.imask = 0x80;
      bus.SetPad(0, 0x4008);
      auto Xfer = [&](r_u32 ctrl, int tx) -> int { bus.Write16(0xBF80104A, ctrl); bus.Write16(0xBF801040, tx); bus.RunTimed(3000); return (int)bus.Read16(0xBF801040) & 0xFF; };
      CHECK(Xfer(0x1003, 0x81) == 0xFF && (bus.Read16(0xBF801044) & 0x200), "bus: 0x81 memilih memory card slot 1 (ACK)");
      CHECK(Xfer(0x1003, 0x52) == 0x08, "bus: perintah 'R' dibalas FLAG 08h");
      bus.Write16(0xBF80104A, 0x0000);                                                                                 // lepas /JOY
      CHECK(Xfer(0x1003, 0x01) == 0xFF && Xfer(0x1003, 0x42) == 0x41, "bus: setelah /JOY dilepas, pad 0x01 masih berfungsi");
      bus.Write16(0xBF80104A, 0x0010); bus.Write16(0xBF80104A, 0x0000);                                              // ack IRQ lalu lepas /JOY
      CHECK(Xfer(0x3003, 0x81) == 0xFF && !(bus.Read16(0xBF801044) & 0x200), "bus: slot 2 tanpa kartu: tidak ada ACK");
      bus.SetCardPresent(1, true); bus.Write16(0xBF80104A, 0x0010); bus.Write16(0xBF80104A, 0x0000);
      CHECK(Xfer(0x3003, 0x81) == 0xFF && (bus.Read16(0xBF801044) & 0x200), "bus: slot 2 setelah kartu dipasang: ACK"); }

    printf("\n%s (%d gagal)\n", fails ? "ADA YANG GAGAL" : "SEMUA UJI LULUS", fails);
    return fails ? 1 : 0;
    }
