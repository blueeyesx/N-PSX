// g++ -O2 -I../inc test_spu.cpp ../src/Spu.cpp ../src/PsxBus.cpp ../src/Cdrom.cpp ../src/Gpu.cpp ../src/Gte.cpp ../src/R3000.cpp -o test_spu && ./test_spu [keluaran.wav]
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "PsxBus.h"
static int fails = 0;
#define CHECK(cond, msg) do { if (!(cond)) { printf("GAGAL: %s (baris %d)\n", msg, __LINE__); fails++; } else printf("ok    : %s\n", msg); } while (0)
static unsigned char ram[0x200000], bios[0x80000];
static r_s16 Last(CSpu& s, int frames) { r_s16 b[2 * 4096]; int n = s.ReadSamples(b, frames); return n ? b[(n - 1) * 2] : 0; }
static void Blk(CSpu& s, int addr, int flags, int nibble, int shift = 0, int filter = 0)
    { r_u8* b = s.Ram() + addr; b[0] = (r_u8)(shift | (filter << 4)); b[1] = (r_u8)flags; for (int i = 0; i < 14; i++) b[2 + i] = (r_u8)(nibble | (nibble << 4)); }
static void Setup(CPsxBus& bus, int voice, int start, int pitch)
    {
    CSpu& s = bus.Spu(); int o = voice * 16;
    s.Write(0x180, 0x3FFF, 2); s.Write(0x182, 0x3FFF, 2); s.Write(0x1AA, 0xC000, 2);       // volume utama + SPU hidup & tidak mute
    s.Write(o + 0, 0x3FFF, 2); s.Write(o + 2, 0x3FFF, 2); s.Write(o + 4, pitch, 2); s.Write(o + 6, start / 8, 2);
    s.Write(o + 8, 0x000F, 2); s.Write(o + 10, 0x0000, 2);                                  // attack instan, sustain tertinggi
    }

int main(int argc, char** argv)
    {
    CPsxBus bus; memset(ram, 0, sizeof(ram)); memset(bios, 0, sizeof(bios)); bus.SetMemory(ram, bios); bus.Reset();
    CSpu& spu = bus.Spu();

    { r_s32 o = 0, o2 = 0; r_s16 out[28]; r_u8 b[16] = { 0x10, 0, 0x11, 0x11, 0x11, 0x11, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };   // filter 1, shift 0
      CSpu::DecodeBlock(b, o, o2, out);
      CHECK(out[0] == 0x1000 && out[1] == 0x1000 + ((0x1000 * 60 + 32) >> 6), "ADPCM filter 1: sampel pertama & kedua benar");
      r_u8 c[16] = { 0x0C, 0, 0x7F, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }; o = o2 = 0; CSpu::DecodeBlock(c, o, o2, out);
      CHECK(out[0] == -1 && out[1] == 7, "ADPCM shift 12: nibble F (-1) lalu 7 (nibble rendah dulu)"); }

    { spu.Reset(); Blk(spu, 0x1000, 0x04, 7); Blk(spu, 0x1010, 0x03, 7); Setup(bus, 0, 0x1000, 0x1000); spu.Write(0x188, 1, 2);
      spu.Advance(768 * 40); r_s16 v = Last(spu, 4096);
      CHECK(v > 28600 && v < 28700, "voice loop: amplitudo stabil ~28670 (sampel 0x7000 x level x volume)");
      spu.Advance(768 * 5000); r_s16 v2 = Last(spu, 4096); CHECK(v2 > 28600 && v2 < 28700, "loop berulang terus (5000 sampel kemudian masih berbunyi)");
      CHECK(spu.Read(0x19C, 2) & 1, "ENDX voice 0 terset saat melewati blok loop-end"); }

    { spu.Reset(); Blk(spu, 0x2000, 0x01, 7); Setup(bus, 0, 0x2000, 0x1000); spu.Write(0x188, 1, 2);   // satu blok, loop end tanpa repeat
      spu.Advance(768 * 20); r_s16 mid = Last(spu, 4096);
      spu.Advance(768 * 40); r_s16 end = Last(spu, 4096);
      CHECK(mid > 28000, "satu blok: masih berbunyi di sampel ke-20"); CHECK(end == 0 && (spu.Read(0x19C, 2) & 1), "setelah blok habis: senyap + ENDX voice 0 terset"); }

    { spu.Reset(); Blk(spu, 0x2000, 0x01, 7); Setup(bus, 0, 0x2000, 0x2000); spu.Write(0x188, 1, 2);   // pitch 2x
      spu.Advance(768 * 20); r_s16 v = Last(spu, 4096);
      CHECK(v == 0, "pitch 0x2000: blok habis dua kali lebih cepat (senyap di sampel ke-20)"); }

    { spu.Reset(); Blk(spu, 0x1000, 0x04, 7); Blk(spu, 0x1010, 0x03, 7); Setup(bus, 0, 0x1000, 0x1000); spu.Write(0x188, 1, 2);
      spu.Advance(768 * 30); Last(spu, 4096); spu.Write(0x18C, 1, 2); spu.Advance(768 * 10); r_s16 v = Last(spu, 4096);
      CHECK(v == 0, "key off: release menurunkan level ke 0"); }

    { spu.Reset(); Blk(spu, 0x1000, 0x04, 7); Blk(spu, 0x1010, 0x03, 7); Setup(bus, 0, 0x1000, 0x1000); spu.Write(0x1AA, 0x8000, 2); spu.Write(0x188, 1, 2);
      spu.Advance(768 * 40); r_s16 v = Last(spu, 4096); CHECK(v == 0, "SPUCNT bit14 = 0: output di-mute"); }

    { spu.Reset(); Blk(spu, 0x1000, 0x04, 7); Blk(spu, 0x1010, 0x03, 7); Blk(spu, 0x1020, 0x04, 7); Blk(spu, 0x1030, 0x03, 7);
      Setup(bus, 0, 0x1000, 0x1000); Setup(bus, 1, 0x1020, 0x1000); spu.Write(0x188, 3, 2); spu.Advance(768 * 40); r_s16 v = Last(spu, 4096);
      CHECK(v == 32767, "dua voice (28670 x2) dijumlahkan lalu jenuh ke 32767"); }

    { spu.Reset(); bus.Write16(0xBF801DA6, 0x100); bus.Write16(0xBF801DAA, 0xC020);        // alamat transfer 0x800, mode DMA tulis
      for (int i = 0; i < 16; i++) bus.Write32(0x80003000 + i * 4, 0x01010101u * (i + 1));
      bus.Write32(0xBF8010F0, 0x07654321 | (1u << 19));                                    // aktifkan kanal 4
      bus.Write32(0xBF8010C0, 0x3000); bus.Write32(0xBF8010C4, 0x00010010); bus.Write32(0xBF8010C8, 0x01000201);
      CHECK(spu.Ram()[0x800] == 1 && spu.Ram()[0x800 + 63] == 16, "DMA kanal 4: RAM -> SPU RAM");
      bus.Write16(0xBF801DA6, 0x100); bus.Write32(0xBF8010C0, 0x4000); bus.Write32(0xBF8010C4, 0x00010010); bus.Write32(0xBF8010C8, 0x01000200);
      CHECK(ram[0x4000] == 1 && ram[0x4000 + 63] == 16, "DMA kanal 4: SPU RAM -> RAM"); }

    { spu.Reset(); bus.Write16(0xBF801DA6, 0x80); bus.Write16(0xBF801DA8, 0xBEEF);
      CHECK(spu.Ram()[0x400] == 0xEF && spu.Ram()[0x401] == 0xBE, "transfer manual lewat FIFO (0x1A8)");
      bus.Write16(0xBF801D84, 0x1234); CHECK(spu.Read(0x184, 2) == 0x1234, "register dapat dibaca kembali");
      bus.Write16(0xBF801DAA, 0xC03F); CHECK((spu.Read(0x1AE, 2) & 0x3F) == 0x3F, "SPUSTAT mencerminkan SPUCNT"); }

    { spu.Reset(); bus.s.imask = 1u << 9; bus.s.istat = 0; Blk(spu, 0x1000, 0x04, 7); Blk(spu, 0x1010, 0x03, 7); Setup(bus, 0, 0x1000, 0x1000);
      bus.Write16(0xBF801DA4, 0x1000 / 8); bus.Write16(0xBF801DAA, 0xC040); bus.Write16(0xBF801D88, 1);
      CHECK(spu.Read(0x1AE, 2) & 0x40, "IRQ SPU: voice membaca alamat IRQ -> flag SPUSTAT"); bus.RunTimed(256); }

    if (argc > 1)                                                                          // keluaran WAV 1 detik: nada kotak dari ADPCM
        {
        spu.Reset(); for (int b = 0; b < 2; b++) { r_u8* p = spu.Ram() + 0x1000 + b * 16; p[0] = 0; p[1] = (b == 0) ? 4 : 3; for (int i = 0; i < 14; i++) p[2 + i] = (r_u8)((i & 1) ? 0x77 : 0x99); }
        Setup(bus, 0, 0x1000, 0x0800); spu.Write(0x188, 1, 2); spu.Advance(768 * 44100);
        static r_s16 pcm[44100 * 2]; int n = spu.ReadSamples(pcm, 44100);
        FILE* f = fopen(argv[1], "wb"); unsigned dl = n * 4, sr = 44100, br = 44100 * 4; unsigned short fmt = 1, ch = 2, ba = 4, bps = 16; unsigned fl = 16, rl = 36 + dl;
        fwrite("RIFF", 1, 4, f); fwrite(&rl, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f); fwrite(&fl, 4, 1, f); fwrite(&fmt, 2, 1, f); fwrite(&ch, 2, 1, f); fwrite(&sr, 4, 1, f); fwrite(&br, 4, 1, f); fwrite(&ba, 2, 1, f); fwrite(&bps, 2, 1, f);
        fwrite("data", 1, 4, f); fwrite(&dl, 4, 1, f); fwrite(pcm, 4, n, f); fclose(f); printf("WAV ditulis: %d frame\n", n);
        }
    printf("\n%s (%d gagal)\n", fails ? "ADA YANG GAGAL" : "SEMUA UJI LULUS", fails);
    return fails ? 1 : 0;
    }
