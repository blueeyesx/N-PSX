// g++ -O2 -I../inc test_gpu.cpp ../src/Gpu.cpp ../src/PsxBus.cpp ../src/Cdrom.cpp ../src/Gte.cpp ../src/R3000.cpp -o test_gpu && ./test_gpu
#include <stdio.h>
#include <string.h>
#include "PsxBus.h"

static int fails = 0;
#define CHECK(cond, msg) do { if (!(cond)) { printf("GAGAL: %s (baris %d)\n", msg, __LINE__); fails++; } else printf("ok    : %s\n", msg); } while (0)

static r_u16 vram[1024 * 512];
static unsigned char ram[0x200000], bios[0x80000];
static r_u16 PX(int x, int y) { return vram[y * 1024 + x]; }
static void Fresh(CGpu& g) { memset(vram, 0, sizeof(vram)); g.Gp1(0); g.Gp0(0xE3000000); g.Gp0(0xE4000000 | (255 << 0) | (255 << 10)); g.Gp0(0xE5000000); }
static r_u32 XY(int x, int y) { return (r_u32)(x & 0xFFFF) | ((r_u32)y << 16); }

int main()
    {
    CGpu gpu(vram);

    { Fresh(gpu); r_u32 st = gpu.Status();
      CHECK((st & (1u << 26)) && (st & (1u << 28)), "GPUSTAT: siap menerima perintah & DMA");
      gpu.Gp1(0x08000001); int w, h; gpu.DisplaySize(w, h); CHECK(w == 320 && h == 240, "GP1(08): 320x240");
      gpu.Gp1(0x08000005); gpu.DisplaySize(w, h); CHECK(w == 320 && h == 480, "GP1(08): vres 480"); }

    { Fresh(gpu); gpu.Gp0(0x020000FF); gpu.Gp0(XY(0, 0)); gpu.Gp0(XY(16, 16));        // fill merah 16x16
      CHECK(PX(5, 5) == 0x001F && PX(15, 15) == 0x001F && PX(16, 0) == 0, "fill rect merah 16x16"); }

    { Fresh(gpu); gpu.Gp0(0x2000FF00); gpu.Gp0(XY(0, 0)); gpu.Gp0(XY(20, 0)); gpu.Gp0(XY(0, 20));   // segitiga flat hijau
      CHECK(PX(2, 2) == 0x03E0 && PX(19, 19) == 0 && PX(25, 2) == 0, "segitiga flat hijau (di dalam/luar)"); }

    { Fresh(gpu); gpu.Gp0(0x300000FF); gpu.Gp0(XY(0, 0)); gpu.Gp0(0x0000FF00); gpu.Gp0(XY(60, 0)); gpu.Gp0(0x00FF0000); gpu.Gp0(XY(0, 60));  // gouraud
      r_u16 p = PX(1, 1), q = PX(20, 20);
      CHECK((p & 31) > 20 && ((p >> 5) & 31) < 5, "gouraud: dekat sudut merah dominan merah");
      CHECK((q & 31) > 0 && ((q >> 5) & 31) > 0 && ((q >> 10) & 31) > 0, "gouraud: tengah bercampur 3 warna"); }

    { Fresh(gpu); gpu.Gp0(0xA0000000); gpu.Gp0(XY(100, 100)); gpu.Gp0(XY(4, 2));            // CPU->VRAM 4x2
      gpu.Gp0(0x22221111); gpu.Gp0(0x44443333); gpu.Gp0(0x66665555); gpu.Gp0(0x88887777);
      CHECK(PX(100, 100) == 0x1111 && PX(103, 100) == 0x4444 && PX(100, 101) == 0x5555 && PX(103, 101) == 0x8888, "transfer CPU->VRAM 4x2");
      gpu.Gp0(0xC0000000); gpu.Gp0(XY(100, 100)); gpu.Gp0(XY(4, 2));                        // VRAM->CPU
      r_u32 a = gpu.ReadData(), b = gpu.ReadData(); gpu.ReadData(); gpu.ReadData();
      CHECK(a == 0x22221111 && b == 0x44443333, "transfer VRAM->CPU kembali identik"); }

    { Fresh(gpu); for (int j = 0; j < 8; j++) for (int i = 0; i < 8; i++) vram[j * 1024 + 320 + i] = (r_u16)(0x8000 | (i + 1) | ((j + 1) << 5));   // tekstur 15-bit di (320,0)
      gpu.Gp0(0xE1000000 | 5 | (2 << 7));                                                    // texpage X=320, 15-bit
      gpu.Gp0(0x65808080); gpu.Gp0(XY(50, 50)); gpu.Gp0(0x00000000); gpu.Gp0(XY(8, 8));    // rect bertekstur raw
      CHECK(PX(50, 50) == (0x8000 | 1 | (1 << 5)) - 0x8000 && PX(57, 57) == (8 | (8 << 5)), "rect bertekstur 15-bit (raw) menyalin texel"); }

    { Fresh(gpu); vram[0 * 1024 + 320] = 0x0000; vram[0 * 1024 + 321] = 0x7FFF;               // texel 0 = transparan
      gpu.Gp0(0xE1000000 | 5 | (2 << 7)); gpu.Gp0(0x02000000); gpu.Gp0(XY(50, 50)); gpu.Gp0(XY(16, 16));
      gpu.Gp0(0x65808080); gpu.Gp0(XY(50, 50)); gpu.Gp0(0x00000000); gpu.Gp0(XY(2, 1));
      CHECK(PX(50, 50) == 0 && PX(51, 50) == 0x7FFF, "texel 0 transparan, texel lain tergambar"); }

    { Fresh(gpu); gpu.Gp0(0x02100000 | 0x10); gpu.Gp0(XY(0, 0)); gpu.Gp0(XY(16, 16));          // latar: r=0x10 (nilai 16 -> 2)
      r_u16 bg = PX(5, 5);
      gpu.Gp0(0xE1000000);                                                                   // mode semi 0 (B/2+F/2)
      gpu.Gp0(0x22000000 | 0x0000F8); gpu.Gp0(XY(0, 0)); gpu.Gp0(XY(40, 0)); gpu.Gp0(XY(0, 40));
      int expect = ((bg & 31) + 31) / 2;
      CHECK((int)(PX(2, 2) & 31) == expect, "semi-transparan mode 0 (rata-rata)"); }

    { Fresh(gpu); gpu.Gp0(0xE5000000 | 10 | (10 << 11));                                      // offset (10,10)
      gpu.Gp0(0x200000FF); gpu.Gp0(XY(0, 0)); gpu.Gp0(XY(10, 0)); gpu.Gp0(XY(0, 10));
      CHECK(PX(11, 11) == 0x001F && PX(2, 2) == 0, "draw offset diterapkan"); }

    { Fresh(gpu); gpu.Gp0(0xE3000000 | 5 | (5 << 10)); gpu.Gp0(0xE4000000 | 10 | (10 << 10));  // area gambar (5,5)-(10,10)
      gpu.Gp0(0x20FFFFFF); gpu.Gp0(XY(0, 0)); gpu.Gp0(XY(30, 0)); gpu.Gp0(XY(0, 30));
      CHECK(PX(3, 3) == 0 && PX(7, 7) == 0x7FFF && PX(12, 6) == 0, "clipping ke draw area"); }

    { Fresh(gpu); gpu.Gp1(0x08000000 | 0x01); gpu.Gp1(0x03000000); gpu.Gp1(0x05000000);         // layar hidup, 320x240, tampil dari (0,0)
      vram[0] = 0x001F;                                                                       // piksel merah
      static r_u16 out[1024 * 512]; gpu.Convert(out, 512);
      CHECK(out[0] == 0xF800, "Convert: merah 555 -> RGB565 0xF800"); }

    // --- dirty rectangle: hanya area gambar yang berubah dikonversi ---
    { Fresh(gpu);
      gpu.Gp1(0x08000001); gpu.Gp1(0x03000000); gpu.Gp1(0x05000000); // 320x240, layar aktif, start (0,0)
      int dx, dy, dw, dh;
      CHECK(CGpu::TakeDirtyRect(dx, dy, dw, dh) && dx == 0 && dy == 0 && dw == 1024 && dh == 512, "dirty awal direset penuh dengan aman");
      gpu.Gp0(0x020000FF); gpu.Gp0(XY(32, 40)); gpu.Gp0(XY(16, 16));
      CHECK(CGpu::TakeDirtyRect(dx, dy, dw, dh) && dx == 32 && dy == 40 && dw == 16 && dh == 16, "dirty rectangle mengikuti area fill");
      r_u16 small[18 * 16]; memset(small, 0, sizeof(small));
      gpu.ConvertRect(small, 18, dx, dy, dw, dh);
      CHECK(small[0] == 0xF800 && small[15 * 18 + 15] == 0xF800, "konversi rectangle RGB565 dengan stride rapat");
      CHECK(small[16] == 0 && small[17] == 0 && small[16 + 18] == 0, "konversi rectangle menjaga padding stride"); }
    
    // --- DMA lewat bus ---
    { CPsxBus bus; memset(ram, 0, sizeof(ram)); memset(bios, 0, sizeof(bios)); bus.SetMemory(ram, bios); bus.SetGpu(&gpu); bus.Reset();
      Fresh(gpu);
      bus.Write32(0xBF8010F0, 0x07654321 | (1u << 11) | (1u << 27));                        // aktifkan DMA kanal 2 & 6
      // linked list: 1 node, 3 kata = fill biru 16x16
      bus.Write32(0x80001000, (3u << 24) | 0x00FFFFFF);
      bus.Write32(0x80001004, 0x02FF0000); bus.Write32(0x80001008, XY(32, 32)); bus.Write32(0x8000100C, XY(16, 16));
      bus.Write32(0xBF8010A0, 0x1000); bus.Write32(0xBF8010A8, 0x01000401);
      CHECK(PX(40, 40) == 0x7C00, "DMA kanal 2 linked list: fill biru tergambar");
      CHECK(!(bus.Read32(0xBF8010A8) & (1u << 24)), "DMA selesai: bit busy dibersihkan");
      // blok RAM -> GPU (CPU->VRAM 2 piksel)
      bus.Write32(0x80002000, 0xA0000000); bus.Write32(0x80002004, XY(200, 200)); bus.Write32(0x80002008, XY(2, 1)); bus.Write32(0x8000200C, 0x7FFF0001);
      bus.Write32(0xBF8010A0, 0x2000); bus.Write32(0xBF8010A4, 0x00010004); bus.Write32(0xBF8010A8, 0x01000201);
      CHECK(PX(200, 200) == 0x0001 && PX(201, 200) == 0x7FFF, "DMA kanal 2 blok (sync 1): transfer VRAM");
      // OTC
      bus.Write32(0xBF8010E0, 0x2010); bus.Write32(0xBF8010E4, 4); bus.Write32(0xBF8010E8, 0x11000002);
      CHECK(bus.Read32(0x80002010) == 0x200C && bus.Read32(0x80002004) == 0x00FFFFFF, "DMA kanal 6 (OTC): tabel urutan terbalik");
      // IRQ DMA
      bus.s.imask = 1u << 3; bus.Write32(0xBF8010F4, (1u << 23) | (1u << 18));              // master + enable kanal 2
      bus.s.istat = 0; bus.Write32(0xBF8010A8, 0x01000401);
      CHECK(bus.s.istat & (1u << 3), "DMA selesai memicu IRQ3"); }

    printf("\n%s (%d gagal)\n", fails ? "ADA YANG GAGAL" : "SEMUA UJI LULUS", fails);
    return fails ? 1 : 0;
    }
