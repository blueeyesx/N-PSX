// g++ -O2 -I../inc test_gte.cpp ../src/Gte.cpp ../src/R3000.cpp -o test_gte && ./test_gte
// Nilai harapan diturunkan dari spesifikasi GTE (psx-spx) -- BELUM dibandingkan dengan perangkat keras / emulator lain.
#include <stdio.h>
#include <string.h>
#include "R3000.h"
#include "Gte.h"

static int fails = 0;
#define CHECK(cond, msg) do { if (!(cond)) { printf("GAGAL: %s (baris %d)\n", msg, __LINE__); fails++; } else printf("ok    : %s\n", msg); } while (0)
static r_u32 D[32], C[32];
static CGte G(D, C);
static void Reset() { memset(D, 0, sizeof(D)); memset(C, 0, sizeof(C)); }
static void Ident() { C[0] = 0x1000; C[2] = 0x1000; C[4] = 0x1000; }              // RT = identitas (4.12)
static r_u32 Cmd(int sf, int op, int lm = 0, int mx = 0, int v = 0, int cv = 0)
    { return ((r_u32)sf << 19) | ((r_u32)mx << 17) | ((r_u32)v << 15) | ((r_u32)cv << 13) | ((r_u32)lm << 10) | (r_u32)op; }
static int Abs(int v) { return v < 0 ? -v : v; }

int main()
    {
    { Reset(); G.WriteData(1, 0x8000); CHECK(G.ReadData(1) == 0xFFFF8000u, "VZ0 dibaca dengan sign-extend");
      G.WriteData(15, 0xA); G.WriteData(15, 0xB); G.WriteData(15, 0xC);
      CHECK(D[12] == 0xA && D[13] == 0xB && D[14] == 0xC && G.ReadData(15) == 0xC, "SXYP: tulis mendorong FIFO, baca = SXY2");
      G.WriteData(28, 0x7FFF); CHECK(D[9] == 0xF80 && D[11] == 0xF80 && G.ReadData(29) == 0x7FFF, "IRGB -> IR, ORGB kembali");
      G.WriteData(30, 0); CHECK(G.ReadData(31) == 32, "LZCR(0) = 32");
      G.WriteData(30, 0x00FF0000); CHECK(G.ReadData(31) == 8, "LZCR bit nol di depan = 8");
      G.WriteData(30, 0xFFFFFF00); CHECK(G.ReadData(31) == 24, "LZCR bit satu di depan = 24");
      G.WriteCtrl(26, 0xFFFF); CHECK(G.ReadCtrl(26) == 0xFFFFFFFFu, "H dibaca sign-extend (keanehan perangkat keras)"); }

    { Reset(); Ident(); C[26] = 500; D[0] = (200u << 16) | 100; D[1] = 300;
      G.Execute(Cmd(1, 0x01));
      int sx = (int)(short)(D[14] & 0xFFFF), sy = (int)(short)(D[14] >> 16);
      CHECK((int)D[25] == 100 && (int)D[26] == 200 && (int)D[27] == 300, "RTPS identitas: MAC = vektor");
      CHECK(D[19] == 300, "RTPS: SZ3 = z");
      CHECK(Abs(sx - 166) <= 1 && Abs(sy - 333) <= 1, "RTPS: proyeksi x=100*500/300, y=200*500/300");
      CHECK(C[31] == 0, "RTPS: tanpa flag"); }

    { Reset(); Ident(); C[26] = 1000; D[0] = 100; D[1] = 1000; G.Execute(Cmd(1, 0x01));
      CHECK(Abs((int)(short)(D[14] & 0xFFFF) - 100) <= 1, "RTPS H=Z: x kembali ke 100");
      D[1] = 400; G.Execute(Cmd(1, 0x01)); CHECK(C[31] & (1u << 17), "RTPS: overflow pembagian -> flag 17"); }

    { Reset(); Ident(); C[26] = 500; D[0] = (200u << 16) | 100; D[1] = 300; D[2] = (4u << 16) | 3; D[3] = 400; D[4] = (6u << 16) | 5; D[5] = 500;
      G.Execute(Cmd(1, 0x30)); CHECK(D[17] == 300 && D[18] == 400 && D[19] == 500, "RTPT: FIFO SZ berisi tiga titik berurutan"); }

    { Reset(); D[12] = 0; D[13] = 0x0000000A; D[14] = 0x000A0000; G.Execute(0x06);
      CHECK((int)D[24] == 100, "NCLIP: luas bertanda = 100"); }

    { Reset(); Ident(); C[5] = 5; C[6] = 6; C[7] = 7; D[0] = (20u << 16) | 10; D[1] = 30; G.Execute(Cmd(1, 0x12));
      CHECK((int)D[25] == 15 && (int)D[26] == 26 && (int)D[27] == 37, "MVMVA: M*V + TR");
      CHECK((int)D[9] == 15 && (int)D[11] == 37, "MVMVA: IR = MAC"); }

    { Reset(); D[17] = D[18] = D[19] = 30; C[29] = 0x555; G.Execute(0x2D);
      CHECK(D[7] == 29 && (int)D[24] == 122850, "AVSZ3: OTZ = ZSF3*(sum SZ)/4096"); }

    { Reset(); C[0] = 0x7FFF; D[0] = 0x7FFF; G.Execute(Cmd(1, 0x12));
      CHECK((C[31] & (1u << 24)) && (C[31] >> 31), "IR1 jenuh -> flag 24 + bit error");
      Reset(); C[0] = 0x7FFF; C[5] = 0x7FFFFFFF; D[0] = 0x7FFF; G.Execute(Cmd(0, 0x12));
      CHECK(C[31] & (1u << 30), "MAC1 lebih dari 43 bit positif -> flag 30"); }

    { Reset(); D[6] = 0xAB302010; D[8] = 0x1000; C[21] = 0x800; C[22] = 0x400; C[23] = 0x200; G.Execute(Cmd(1, 0x10));
      CHECK(D[22] == 0xAB204080u, "DPCS IR0=1000h: warna = far color / 16");
      Reset(); D[6] = 0xAB302010; D[8] = 0; C[21] = 0x800; G.Execute(Cmd(1, 0x10));
      CHECK(D[22] == 0xAB302010u, "DPCS IR0=0: warna asli, kode dipertahankan"); }

    { Reset(); D[6] = 0xCD000000; D[9] = 0x100; D[10] = 0x200; D[11] = 0x300; D[8] = 0x1000; G.Execute(Cmd(1, 0x3D));
      CHECK(D[22] == 0xCD302010u, "GPF: IR*IR0 -> warna"); }

    { Reset(); D[9] = 3; D[10] = 4; D[11] = 5; G.Execute(Cmd(0, 0x28));
      CHECK((int)D[25] == 9 && (int)D[26] == 16 && (int)D[27] == 25, "SQR: kuadrat IR"); }

    { Reset(); C[0] = 2; C[2] = 3; C[4] = 4; D[9] = 1; D[10] = 2; D[11] = 3; G.Execute(Cmd(0, 0x0C));
      CHECK((int)D[25] == 1 && (int)D[26] == -2 && (int)D[27] == 1, "OP: hasil silang"); }

    { Reset(); Ident(); C[26] = 500; D[0] = (200u << 16) | 100; D[1] = 300;                  // NCS: cahaya sederhana
      C[8] = 0x1000; C[10] = 0x1000; C[12] = 0x1000;                                         // LLM identitas
      C[16] = 0x1000; C[18] = 0x1000; C[20] = 0x1000;                                        // LCM identitas
      D[6] = 0x11000000; G.Execute(Cmd(1, 0x1E));                                            // V0=(100,200,300) -> warna = v/16
      CHECK((D[22] & 0xFF) == 6 && ((D[22] >> 8) & 0xFF) == 12 && ((D[22] >> 16) & 0xFF) == 18 && (D[22] >> 24) == 0x11, "NCS: cahaya identitas -> warna = vektor/16 + kode"); }

    { // integrasi CPU: ctc2/mtc2/RTPS/mfc2, serta COP2 tidak aktif
      static unsigned char ram[0x200000], bios[0x80000]; CR3000 cpu; cpu.SetMemory(ram, bios);
      const unsigned BASE = 0x80010000u;
      #define MTC2(rt, rd) ((0x12u << 26) | (4u << 21) | ((rt) << 16) | ((rd) << 11))
      #define CTC2(rt, rd) ((0x12u << 26) | (6u << 21) | ((rt) << 16) | ((rd) << 11))
      #define MFC2(rt, rd) ((0x12u << 26) | (0u << 21) | ((rt) << 16) | ((rd) << 11))
      unsigned code[] = { CTC2(8, 0), CTC2(8, 2), CTC2(8, 4), CTC2(9, 26), MTC2(10, 0), MTC2(11, 1),
                          0x4A080001u, MFC2(2, 19), 0, (0u << 21) | (2u << 16) | (3u << 11) | 0x21 };   // ... mfc2 v0,SZ3 ; nop ; addu v1,zero,v0
      cpu.Reset(); cpu.s.cop0[12] = 0x40000000u; cpu.SetPc(BASE);
      for (unsigned i = 0; i < sizeof(code) / 4; i++) cpu.Write32(BASE + i * 4, code[i]);
      cpu.s.r[8] = 0x1000; cpu.s.r[9] = 500; cpu.s.r[10] = (200u << 16) | 100; cpu.s.r[11] = 300;
      cpu.Run(10);
      CHECK(cpu.s.r[3] == 300, "CPU: ctc2/mtc2 + RTPS + mfc2 (dengan load delay) -> SZ3 = 300");
      cpu.Reset(); cpu.s.cop0[12] = 0; cpu.SetPc(BASE); cpu.Run(7);
      CHECK(((cpu.s.cop0[13] >> 2) & 31) == 11 && ((cpu.s.cop0[13] >> 28) & 3) == 2, "COP2 tidak aktif -> eksepsi 11 (CE=2)"); }

    printf("\n%s (%d gagal)\n", fails ? "ADA YANG GAGAL" : "SEMUA UJI LULUS", fails);
    return fails ? 1 : 0;
    }
