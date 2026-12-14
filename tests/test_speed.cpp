// Uji fitur kecepatan: (1) loop tunggu dilewati tanpa mengubah hasil, (2) deteksi "layar berubah" GPU, (3) Convert 2-piksel == versi per-piksel.
//   g++ -O2 -I../inc test_speed.cpp ../src/R3000.cpp ../src/R3000Blocks.cpp ../src/Gte.cpp ../src/Gpu.cpp -o test_speed && ./test_speed
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "PsxBus.h"      // CR3000 + CGpu

static int gFail = 0;
#define CHECK(c, msg) do { if (!(c)) { printf("GAGAL: %s (baris %d)\n", msg, __LINE__); gFail++; } } while (0)

static unsigned Enc(unsigned op, unsigned rs, unsigned rt, unsigned imm) { return (op << 26) | (rs << 21) | (rt << 16) | (imm & 0xFFFF); }
static const unsigned NOP = 0, CODE = 0x80010000u, FLAG = 0x80040000u;
static unsigned char ram[2][0x200000], bios[0x80000];

// ---------------- 1. loop tunggu ----------------
static void Put(int k, unsigned addr, unsigned w) { *(unsigned*)(ram[k] + (addr & 0x1FFFFF)) = w; }

// program: tunggu sampai [FLAG] != 0, lalu t2 = 0x1234 dan loop tak hingga di tempat (diuji lewat PC).  pola = 0: load, nop, beq, nop ; 1: load di delay slot
static void LoadWait(int k, int pattern)
    {
    unsigned a = CODE;
    Put(k, a, Enc(0x0F, 0, 4, FLAG >> 16)); a += 4;                 // lui a0, hi(FLAG)
    if (pattern == 0)
        {
        const unsigned loop = a;
        Put(k, a, Enc(0x23, 4, 8, FLAG & 0xFFFF)); a += 4;          // lw t0, lo(FLAG)(a0)
        Put(k, a, NOP); a += 4;
        Put(k, a, Enc(0x04, 8, 0, (unsigned)(((int)loop - (int)(a + 4)) >> 2))); a += 4;   // beq t0, zero, loop
        Put(k, a, NOP); a += 4;
        }
    else
        {
        const unsigned loop = a;
        Put(k, a, Enc(0x04, 8, 0, (unsigned)(((int)loop - (int)(a + 4)) >> 2))); a += 4;   // beq t0, zero, loop   (t0 diisi oleh load di delay slot)
        Put(k, a, Enc(0x23, 4, 8, FLAG & 0xFFFF)); a += 4;          // lw t0, lo(FLAG)(a0)   <- delay slot
        }
    Put(k, a, Enc(0x0D, 0, 10, 0x1234)); a += 4;                    // ori t2, zero, 0x1234
    Put(k, a, Enc(0x02, 0, 0, 0) | ((a >> 2) & 0x3FFFFFF)); a += 4; // j (di tempat)
    Put(k, a, NOP);
    }

static void WaitTest(int pattern)
    {
    CR3000 c[2];
    for (int k = 0; k < 2; k++)
        {
        memset(ram[k], 0, sizeof(ram[k]));
        c[k].SetMemory(ram[k], bios); c[k].Reset(); c[k].s.cop0[12] = 0;
        c[k].SetBlockMode(true, false); c[k].iIdleSkip = (k == 1);
        LoadWait(k, pattern); c[k].SetPc(CODE);
        }
    for (int slice = 0; slice < 200; slice++)
        {
        for (int k = 0; k < 2; k++) c[k].Run(256);                     // satu irisan (perangkat tidak berubah di dalamnya)
        if (slice == 150) for (int k = 0; k < 2; k++) Put(k, FLAG, 1); // "interupsi" mengubah variabel -> loop harus keluar
        }
    CHECK(c[1].iDbgIdleSkips > 100, "loop tunggu harus terdeteksi dan dilewati");
    CHECK(c[0].iDbgIdleSkips == 0, "saklar mati = tidak ada lompatan");
    CHECK(c[0].s.r[10] == 0x1234 && c[1].s.r[10] == 0x1234, "loop harus keluar ketika variabel berubah");
    bool same = true;
    for (int i = 0; i < 32; i++) if (c[0].s.r[i] != c[1].s.r[i]) same = false;
    CHECK(same && c[0].s.pc == c[1].s.pc, "register + pc akhir harus sama dengan eksekusi penuh");
    }

// loop penunda berhitung (register berubah tiap iterasi) TIDAK boleh dilewati
static void DelayTest()
    {
    CR3000 c[2];
    for (int k = 0; k < 2; k++)
        {
        memset(ram[k], 0, sizeof(ram[k]));
        c[k].SetMemory(ram[k], bios); c[k].Reset(); c[k].s.cop0[12] = 0;
        c[k].SetBlockMode(true, false); c[k].iIdleSkip = (k == 1);
        unsigned a = CODE;
        Put(k, a, Enc(0x0D, 0, 8, 3000)); a += 4;                  // ori t0, zero, 3000
        const unsigned loop = a;
        Put(k, a, Enc(0x09, 8, 8, 0xFFFF)); a += 4;                // addiu t0, t0, -1
        Put(k, a, Enc(0x05, 8, 0, (unsigned)(((int)loop - (int)(a + 4)) >> 2))); a += 4;   // bne t0, zero, loop
        Put(k, a, NOP); a += 4;
        Put(k, a, Enc(0x0D, 0, 9, 0x77)); a += 4;                  // ori t1, zero, 0x77
        Put(k, a, Enc(0x02, 0, 0, 0) | ((a >> 2) & 0x3FFFFFF)); a += 4; Put(k, a, NOP);
        c[k].SetPc(CODE);
        }
    unsigned skipsBeforeDone = 0; bool done = false;
    for (int slice = 0; slice < 100; slice++)
        {
        for (int k = 0; k < 2; k++) c[k].Run(256);
        if (!done) { if (c[1].s.r[9] == 0x77) done = true; else skipsBeforeDone = c[1].iDbgIdleSkips; }   // setelah selesai, 'j .' di akhir program memang loop idle
        }
    CHECK(done && skipsBeforeDone == 0, "loop penunda berhitung tidak boleh dilewati");
    CHECK(c[0].s.r[9] == 0x77 && c[1].s.r[9] == 0x77 && c[1].s.r[8] == 0, "loop penunda harus selesai");
    }

// ---------------- 2. deteksi layar berubah ----------------
static void DirtyTest()
    {
    static r_u16 vram[1024 * 512];
    CGpu g(vram);
    g.Gp1(0x08000001u);                                     // 320 x 240
    g.Gp1(0x03000000u);                                     // tampil nyala
    g.Gp1(0x05000000u);                                     // area tampil di (0,0)
    CGpu::TakeDirty();
    g.Gp0(0xE3000000u); g.Gp0(0xE4000000u | (511u << 10) | 1023u); g.Gp0(0xE5000000u);   // draw area penuh, offset 0
    // segi tiga di bawah area tampil (y >= 256): tidak menyentuh layar
    g.Gp0(0x20FFFFFFu); g.Gp0((300u << 16) | 10u); g.Gp0((300u << 16) | 60u); g.Gp0((340u << 16) | 30u);
    CHECK(!CGpu::TakeDirty(), "gambar di luar area tampil tidak boleh menandai perubahan");
    // segi tiga di dalam area tampil
    g.Gp0(0x20FFFFFFu); g.Gp0((100u << 16) | 10u); g.Gp0((100u << 16) | 60u); g.Gp0((140u << 16) | 30u);
    CHECK(CGpu::TakeDirty(), "gambar di dalam area tampil harus menandai perubahan");
    CHECK(!CGpu::TakeDirty(), "penanda harus bersih setelah diambil");
    // fill rect di luar, lalu di dalam
    g.Gp0(0x02000000u); g.Gp0((400u << 16) | 0u); g.Gp0((16u << 16) | 64u);
    CHECK(!CGpu::TakeDirty(), "fill di luar");
    g.Gp0(0x02000000u); g.Gp0((10u << 16) | 0u); g.Gp0((16u << 16) | 64u);
    CHECK(CGpu::TakeDirty(), "fill di dalam");
    // transfer CPU->VRAM 2x2 piksel (1 kata per 2 piksel) di dalam area tampil: ditandai saat selesai
    g.Gp0(0xA0000000u); g.Gp0((50u << 16) | 50u); g.Gp0((2u << 16) | 2u); g.Gp0(0x11111111u); g.Gp0(0x22222222u);
    CHECK(CGpu::TakeDirty(), "transfer ke VRAM di area tampil");
    // VRAM->VRAM ke area tampil
    g.Gp0(0x80000000u); g.Gp0((300u << 16) | 600u); g.Gp0((20u << 16) | 20u); g.Gp0((4u << 16) | 4u);
    CHECK(CGpu::TakeDirty(), "copy VRAM->VRAM ke area tampil");
    // ganti awal tampilan (flip double buffer) harus menandai
    g.Gp1(0x05000000u | (240u << 10));
    CHECK(CGpu::TakeDirty(), "ganti awal tampilan");
    // setelah flip, area tampil di y=240..479: gambar di y<240 tidak berpengaruh
    g.Gp0(0x20FFFFFFu); g.Gp0((100u << 16) | 10u); g.Gp0((100u << 16) | 60u); g.Gp0((140u << 16) | 30u);
    CHECK(!CGpu::TakeDirty(), "gambar di buffer belakang");
    g.Gp1(0x03000001u);                                     // tampilan dimatikan -> berubah
    CHECK(CGpu::TakeDirty(), "matikan tampilan");
    }

// ---------------- 3. Convert ----------------
static unsigned short RefPix(unsigned short v) { unsigned r = v & 31, g = (v >> 5) & 31, b = (v >> 10) & 31; return (unsigned short)((r << 11) | (((g << 1) | (g >> 4)) << 5) | b); }

static void ConvertTest()
    {
    static r_u16 vram[1024 * 512]; static r_u16 out[1024 * 512], out2[1024 * 512];
    CGpu g(vram);
    srand(7); for (int i = 0; i < 1024 * 512; i++) vram[i] = (r_u16)(rand() ^ (rand() << 7));
    const int modes[] = { 0x00, 0x01, 0x02, 0x03, 0x40, 0x04 | 0x03 };       // 256/320/512/640/368, 640x480
    const int xs[] = { 0, 2, 100, 1 };                                        // x ganjil -> jalur lambat
    int checked = 0;
    for (unsigned m = 0; m < sizeof(modes) / sizeof(modes[0]); m++)
        for (unsigned xi = 0; xi < sizeof(xs) / sizeof(xs[0]); xi++)
            {
            g.Gp1(0x08000000u | (unsigned)modes[m]); g.Gp1(0x03000000u); g.Gp1(0x05000000u | (unsigned)xs[xi] | (8u << 10));
            int w, h; g.DisplaySize(w, h);
            memset(out, 0, sizeof(out)); g.Convert(out, w);                    // stride rapat = lebar tampil (dipakai core)
            memset(out2, 0, sizeof(out2)); g.Convert(out2, 1024);              // stride 1024 (screenshot)
            for (int y = 0; y < h; y++)
                for (int x = 0; x < w; x++)
                    {
                    const unsigned short ref = RefPix(vram[((8 + y) & 511) * 1024 + ((xs[xi] + x) & 1023)]);
                    if (out[y * w + x] != ref || out2[y * 1024 + x] != ref) { printf("beda di mode %d x %d (%d,%d)\n", modes[m], xs[xi], x, y); gFail++; y = h; break; }
                    checked++;
                    }
            }
    CHECK(checked > 100000, "Convert harus membandingkan banyak piksel");
    }

int main()
    {
    WaitTest(0); WaitTest(1); DelayTest(); DirtyTest(); ConvertTest();
    if (gFail) { printf("%d GAGAL\n", gFail); return 1; }
    printf("SEMUA UJI LULUS (0 gagal)\n");
    return 0;
    }
