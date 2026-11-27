// g++ -O2 -I../inc test_mdec.cpp ../src/Mdec.cpp ../src/R3000.cpp ../src/R3000Blocks.cpp ../src/Gte.cpp ../src/Gpu.cpp ../src/Cdrom.cpp ../src/Spu.cpp ../src/MemCard.cpp ../src/PsxBus.cpp -o test_mdec
// Pembanding: IDCT 2D & konversi warna dengan aritmetika floating point. Format aliran (run/level, zigzag, kuantisasi) dibuat sesuai pemahaman spesifikasi;
// uji ini memeriksa konsistensi hitungan, BUKAN kesesuaian dengan perangkat keras (itu diuji dengan FMV game sungguhan).
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <vector>
#include "PsxBus.h"
static int fails = 0;
#define CHECK(cond, msg) do { if (!(cond)) { printf("GAGAL: %s (baris %d)\n", msg, __LINE__); fails++; } else printf("ok    : %s\n", msg); } while (0)
static unsigned rng = 7; static unsigned R() { rng = rng * 1664525u + 1013904223u; return rng >> 8; }
static const int zz[64] = { 0,1,8,16,9,2,3,10,17,24,32,25,18,11,4,5,12,19,26,33,40,48,41,34,27,20,13,6,7,14,21,28,35,42,49,56,57,50,43,36,29,22,15,23,30,37,44,51,58,59,52,45,38,31,39,46,53,60,61,54,47,55,62,63 };

struct Blk { int qs; int dc; std::vector<std::pair<int,int> > ac; };   // ac: (run, level)

static unsigned short Hw(int run, int level) { return (unsigned short)(((run & 63) << 10) | (level & 0x3FF)); }
static void Emit(const Blk& b, std::vector<unsigned short>& s)
    { s.push_back((unsigned short)((b.qs << 10) | (b.dc & 0x3FF))); for (size_t i = 0; i < b.ac.size(); i++) s.push_back(Hw(b.ac[i].first, b.ac[i].second)); s.push_back(0xFE00); }

static void SetQuant(CMdec& m, int lum, int chr)
    { m.WriteWord(0x40000001u); for (int t = 0; t < 2; t++) for (int i = 0; i < 16; i++) { unsigned q = (unsigned)(t ? chr : lum); m.WriteWord(q | q << 8 | q << 16 | q << 24); } }
static void SendStream(CMdec& m, const std::vector<unsigned short>& s, int depth, bool sgn = false, bool b15 = false)
    {
    std::vector<unsigned short> v = s; if (v.size() & 1) v.push_back(0xFE00);
    m.WriteWord(0x20000000u | (b15 ? 1u << 25 : 0) | (sgn ? 1u << 26 : 0) | ((unsigned)depth << 27) | (unsigned)(v.size() / 2));
    for (size_t i = 0; i < v.size(); i += 2) m.WriteWord(v[i] | ((unsigned)v[i + 1] << 16));
    }

// pembanding floating point untuk satu blok (setelah dekuantisasi yang sama dengan spesifikasi)
static void RefBlock(const Blk& b, int qtab, double* out)
    {
    int coef[64]; memset(coef, 0, sizeof(coef));
    int dc = (int)((b.dc & 0x3FF) << 22) >> 22; coef[0] = b.qs == 0 ? dc * 2 : dc * qtab;
    int k = 0;
    for (size_t i = 0; i < b.ac.size(); i++)
        { k += b.ac[i].first + 1; if (k > 63) break; int lv = (int)((b.ac[i].second & 0x3FF) << 22) >> 22; int v = b.qs == 0 ? lv * 2 : (lv * b.qs * qtab + 4) / 8; if (v < -1024) v = -1024; if (v > 1023) v = 1023; coef[zz[k]] = v; }
    for (int y = 0; y < 8; y++) for (int x = 0; x < 8; x++)
        { double s = 0; for (int v = 0; v < 8; v++) for (int u = 0; u < 8; u++)
            { double cu = u ? 1.0 : 1.0 / sqrt(2.0), cv = v ? 1.0 : 1.0 / sqrt(2.0); s += cu * cv * coef[v * 8 + u] * cos((2 * x + 1) * u * M_PI / 16) * cos((2 * y + 1) * v * M_PI / 16); }
          s /= 4.0; if (s < -128) s = -128; if (s > 127) s = 127; out[y * 8 + x] = s; }
    }
static int C8(double v) { int i = (int)floor(v + 0.5); return i < -128 ? -128 : (i > 127 ? 127 : i); }

int main()
    {
    CMdec m; unsigned char bytes[768];
    SetQuant(m, 2, 2);                                                                  // semua faktor kuantisasi = 2
    { // 1. hanya DC: Y datar = DC*2/8 ; Cb=Cr=0 -> abu-abu
      std::vector<unsigned short> s; Blk z; z.qs = 8; z.dc = 0; Blk y; y.qs = 8; y.dc = 100;
      Emit(z, s); Emit(z, s); for (int i = 0; i < 4; i++) Emit(y, s);
      SendStream(m, s, 2);
      CHECK(m.OutWords() == 192, "makroblok 24-bit = 192 kata");
      for (int i = 0; i < 192; i++) { unsigned w = m.ReadWord(); for (int k = 0; k < 4; k++) bytes[i * 4 + k] = (unsigned char)(w >> (8 * k)); }
      bool ok = true; for (int i = 0; i < 256; i++) for (int c = 0; c < 3; c++) if (bytes[i * 3 + c] != 153) ok = false;
      CHECK(ok, "DC=100, qtab=2 -> Y=25 -> piksel abu-abu 153 (R=G=B)"); }

    { // 2. 15 bit + bit15 ; dan keluaran bertanda
      std::vector<unsigned short> s; Blk z; z.qs = 8; z.dc = 0; Blk y; y.qs = 8; y.dc = 100;
      Emit(z, s); Emit(z, s); for (int i = 0; i < 4; i++) Emit(y, s);
      SendStream(m, s, 3, false, true);
      CHECK(m.OutWords() == 128, "makroblok 15-bit = 128 kata");
      unsigned w = m.ReadWord(); CHECK((w & 0xFFFF) == 0xCE73 && (w >> 16) == 0xCE73, "15-bit abu-abu 153 dengan bit15 = 0xCE73");
      while (m.OutWords()) m.ReadWord();
      SendStream(m, s, 2, true); for (int i = 0; i < 192; i++) { unsigned ww = m.ReadWord(); for (int k = 0; k < 4; k++) bytes[i * 4 + k] = (unsigned char)(ww >> (8 * k)); }
      CHECK(bytes[0] == 25 && bytes[1] == 25 && bytes[2] == 25, "keluaran bertanda: tanpa +128 (nilai 25)"); }

    { // 3. warna: Cr / Cb DC saja
      std::vector<unsigned short> s; Blk cr; cr.qs = 8; cr.dc = 200; Blk cb; cb.qs = 8; cb.dc = -200; Blk y; y.qs = 8; y.dc = 0;
      Emit(cr, s); Emit(cb, s); for (int i = 0; i < 4; i++) Emit(y, s);
      SendStream(m, s, 2); for (int i = 0; i < 192; i++) { unsigned ww = m.ReadWord(); for (int k = 0; k < 4; k++) bytes[i * 4 + k] = (unsigned char)(ww >> (8 * k)); }
      double CR = 200 * 2 / 8.0, CB = -200 * 2 / 8.0;                                  // 50 dan -50
      int eR = C8(1.402 * CR) + 128, eG = C8(-0.3437 * CB - 0.7143 * CR) + 128, eB = C8(1.772 * CB) + 128;
      CHECK(abs(bytes[0] - eR) <= 1 && abs(bytes[1] - eG) <= 1 && abs(bytes[2] - eB) <= 1, "Cr=+50, Cb=-50: R,G,B sesuai rumus konversi (+-1)"); }

    { // 4. blok acak (DC + AC dengan run/level) vs IDCT floating point
      int worst = 0, cases = 0;
      for (int it = 0; it < 60; it++)
          {
          Blk bl[6]; std::vector<unsigned short> s;
          for (int b = 0; b < 6; b++) { bl[b].qs = 1 + R() % 20; bl[b].dc = (int)(R() % 400) - 200; int n = R() % 8, pos = 0; for (int i = 0; i < n; i++) { int run = R() % 6; if (pos + run + 1 > 63) break; pos += run + 1; bl[b].ac.push_back(std::make_pair(run, (int)(R() % 60) - 30 == 0 ? 3 : (int)(R() % 60) - 30)); } Emit(bl[b], s); }
          SendStream(m, s, 2);
          for (int i = 0; i < 192; i++) { unsigned ww = m.ReadWord(); for (int k = 0; k < 4; k++) bytes[i * 4 + k] = (unsigned char)(ww >> (8 * k)); }
          double cr[64], cb[64], y[4][64]; RefBlock(bl[0], 2, cr); RefBlock(bl[1], 2, cb); for (int i = 0; i < 4; i++) RefBlock(bl[2 + i], 2, y[i]);
          for (int py = 0; py < 16; py++) for (int px = 0; px < 16; px++)
              {
              double Y = y[(py >> 3) * 2 + (px >> 3)][(py & 7) * 8 + (px & 7)], CR = cr[(py >> 1) * 8 + (px >> 1)], CB = cb[(py >> 1) * 8 + (px >> 1)];
              int e[3] = { C8(Y + 1.402 * CR) + 128, C8(Y - 0.3437 * CB - 0.7143 * CR) + 128, C8(Y + 1.772 * CB) + 128 };
              for (int c = 0; c < 3; c++) { int d = abs(bytes[(py * 16 + px) * 3 + c] - e[c]); if (d > worst) worst = d; cases++; }
              }
          }
      CHECK(worst <= 3, "60 makroblok acak: selisih terbesar terhadap IDCT floating point <= 3 (dari 255)");
      printf("      (selisih terbesar = %d pada %d nilai)\n", worst, cases); }

    { // 5. status & kontrol
      m.WriteControl(0x80000000u); CHECK((m.Status() >> 31) & 1, "reset: FIFO keluaran kosong (bit31)");
      m.WriteControl(0x60000000u); CHECK(((m.Status() >> 28) & 1) && !((m.Status() >> 27) & 1), "DMA masuk diaktifkan: request data masuk (bit28), belum ada data keluar");
      std::vector<unsigned short> s; Blk z; z.qs = 8; z.dc = 0; for (int i = 0; i < 6; i++) Emit(z, s); SendStream(m, s, 2);
      CHECK(((m.Status() >> 27) & 1) && !((m.Status() >> 31) & 1), "setelah decode: ada data keluar (bit27), FIFO tidak kosong"); while (m.OutWords()) m.ReadWord(); }

    { // 6. DMA lewat bus: kanal 1 dimulai LEBIH DULU (menunggu), lalu kanal 0 mengirim data
      static unsigned char ram[0x200000], bios[0x80000]; CPsxBus bus; bus.SetMemory(ram, bios); bus.Reset();
      bus.Write32(0xBF8010F0, 0x07654321 | (1u << 3) | (1u << 7));                      // aktifkan DMA kanal 0 dan 1
      bus.Write32(0xBF801824, 0x80000000u); bus.Write32(0xBF801824, 0x60000000u);
      bus.Write32(0xBF801820, 0x40000001u); for (int i = 0; i < 32; i++) bus.Write32(0xBF801820, 0x02020202u);   // tabel kuantisasi semua 2 (lewat register)
      std::vector<unsigned short> s; Blk z; z.qs = 8; z.dc = 0; Blk y; y.qs = 8; y.dc = 100; Emit(z, s); Emit(z, s); for (int i = 0; i < 4; i++) Emit(y, s);
      if (s.size() & 1) s.push_back(0xFE00);
      const unsigned inAddr = 0x80004000u, outAddr = 0x80008000u;
      for (size_t i = 0; i < s.size(); i += 2) bus.Write32(inAddr + 4 + (unsigned)i * 2, s[i] | ((unsigned)s[i + 1] << 16));
      // perintah decode (cmd=1, depth=3 15-bit): bit29..31 = 001
      bus.Write32(inAddr, 0x20000000u | (3u << 27) | (unsigned)(s.size() / 2));
      bus.Write32(0xBF801090, outAddr & 0x1FFFFF); bus.Write32(0xBF801094, 0x00010080); bus.Write32(0xBF801098, 0x01000200);   // kanal 1: 0x80 kata, sync 1, dari MDEC -> RAM
      CHECK(bus.Read32(0xBF801098) & (1u << 24), "kanal 1 menunggu data: bit busy tetap menyala");
      bus.Write32(0xBF801080, inAddr & 0x1FFFFF); bus.Write32(0xBF801084, (unsigned)(1u << 16 | (s.size() / 2 + 1))); bus.Write32(0xBF801088, 0x01000201);   // kanal 0: RAM -> MDEC
      CHECK(!(bus.Read32(0xBF801098) & (1u << 24)), "setelah kanal 0 selesai: kanal 1 ikut selesai (bit busy mati)");
      unsigned w0 = bus.Read32(outAddr), w127 = bus.Read32(outAddr + 127 * 4);
      CHECK(w0 == 0x4E734E73u && w127 == 0x4E734E73u, "RAM menerima 128 kata piksel 15-bit abu-abu (0x4E73)"); }

    printf("\n%s (%d gagal)\n", fails ? "ADA YANG GAGAL" : "SEMUA UJI LULUS", fails);
    return fails ? 1 : 0;
    }
