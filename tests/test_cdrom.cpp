// g++ -O2 -I../inc test_cdrom.cpp ../src/Cdrom.cpp ../src/Gpu.cpp ../src/PsxBus.cpp ../src/R3000.cpp -o test_cdrom && ./test_cdrom
#include <stdio.h>
#include <string.h>
#include "PsxBus.h"

static int fails = 0;
#define CHECK(cond, msg) do { if (!(cond)) { printf("GAGAL: %s (baris %d)\n", msg, __LINE__); fails++; } else printf("ok    : %s\n", msg); } while (0)

// disc ISO sintetis 2048 byte/sektor, 40 sektor: byte ke-i sektor s = (s*7 + i) & 0xFF
struct MemReader : IFileReader
    {
    unsigned char* d; r_u32 n;
    bool Read(r_u32 off, r_u8* b, r_u32 len) { if (off + len > n) return false; memcpy(b, d + off, len); return true; }
    r_u32 Size() { return n; }
    };
struct Irq : ICdIrq { int count; Irq() : count(0) {} void CdIrq() { count++; } };

static r_u8 Rd(CCdrom& c, int idx, int reg) { c.WriteReg(0, idx); return (r_u8)c.ReadReg(reg, 1); }
static void Wr(CCdrom& c, int idx, int reg, int v) { c.WriteReg(0, idx); c.WriteReg(reg, v); }
static void Cmd(CCdrom& c, int cmd, const int* params = 0, int np = 0)
    { for (int i = 0; i < np; i++) Wr(c, 0, 2, params[i]); Wr(c, 0, 1, cmd); }
static void Ack(CCdrom& c) { Wr(c, 1, 3, 0x1F); }
static int Flag(CCdrom& c) { return Rd(c, 1, 3) & 7; }
static void Drain(CCdrom& c) { for (int i = 0; i < 8; i++) { c.Advance(400000); Ack(c); } }   // kosongkan antrean respons

int main()
    {
    static unsigned char ram[0x200000], bios[0x80000];
    static unsigned char img[2048 * 40];
    for (int s = 0; s < 40; s++) for (int i = 0; i < 2048; i++) img[s * 2048 + i] = (unsigned char)(s * 7 + i);
    MemReader mr; mr.d = img; mr.n = sizeof(img);
    CDisc disc(&mr, 2048, 2);
    Irq irq; CCdrom cd; cd.SetIrq(&irq); cd.SetSpeedDiv(1);
    cd.InsertDisc(&disc); Wr(cd, 1, 2, 0x1F);                                // enable semua INT

    CHECK((cd.ReadReg(0, 1) & 0x18) == 0x18, "status awal: FIFO parameter kosong & siap");
    CHECK(disc.SectorCount() == 40, "jumlah sektor disc ISO");

    Cmd(cd, 0x01); CHECK(cd.ReadReg(0, 1) & 0x80, "BUSY saat perintah berjalan"); cd.Advance(60000);
    CHECK(Flag(cd) == 3 && irq.count == 1, "GetStat: INT3 + IRQ"); CHECK(Rd(cd, 1, 1) == 0x02, "GetStat: respons stat motor on"); Ack(cd);
    CHECK(Flag(cd) == 0, "ack membersihkan flag");

    { int p[] = { 0x20 }; Cmd(cd, 0x19, p, 1); cd.Advance(60000);
      CHECK(Rd(cd, 1, 1) == 0x94 && Rd(cd, 1, 1) == 0x09 && Rd(cd, 1, 1) == 0x19 && Rd(cd, 1, 1) == 0xC0, "Test 0x20: versi BIOS CD 94 09 19 C0"); Ack(cd); }

    Cmd(cd, 0x1A); cd.Advance(60000); CHECK(Flag(cd) == 3, "GetID: INT3 dulu");
    cd.Advance(30000); CHECK(Flag(cd) == 3, "INT2 tertahan sampai INT3 di-ack");
    Ack(cd); cd.Advance(10); CHECK(Flag(cd) == 2, "setelah ack: INT2 masuk");
    { r_u8 b[8]; for (int i = 0; i < 8; i++) b[i] = Rd(cd, 1, 1);
      CHECK(b[0] == 0x02 && b[2] == 0x20 && memcmp(b + 4, "SCEA", 4) == 0, "GetID: disc berlisensi SCEA"); } Ack(cd);

    { int p[] = { 0x00, 0x02, 0x10 };                                      // Setloc 00:02:10 -> sektor berkas 10
      Cmd(cd, 0x02, p, 3); cd.Advance(60000); Ack(cd);
      Cmd(cd, 0x06); cd.Advance(60000); CHECK(Flag(cd) == 3, "ReadN: INT3"); Ack(cd);
      cd.Advance(700000); CHECK(Flag(cd) == 1, "ReadN: INT1 (sektor siap)"); CHECK(Rd(cd, 1, 1) == 0x22, "stat saat membaca = 0x22");
      Ack(cd);
      Wr(cd, 0, 3, 0x80);                                                  // BFRD
      CHECK(cd.ReadReg(0, 1) & 0x40, "DRQSTS: data tersedia");
      int ok = 1; for (int i = 0; i < 2048; i++) if (Rd(cd, 0, 2) != (r_u8)(10 * 7 + i)) { ok = 0; break; }
      CHECK(ok, "2048 byte data sektor 10 terbaca benar"); CHECK(!(cd.ReadReg(0, 1) & 0x40), "FIFO data habis"); }

    { Ack(cd); cd.Advance(700000); CHECK(Flag(cd) == 1, "setelah ack: sektor 11 datang");
      int c0 = irq.count; cd.Advance(2000000); CHECK(irq.count == c0, "tanpa ack, sektor berikut tertahan"); }

    { Ack(cd); Cmd(cd, 0x09); Drain(cd);
      int c0 = irq.count; cd.Advance(2000000); CHECK(irq.count == c0 && Flag(cd) == 0, "Pause menghentikan pembacaan"); }

    { Drain(cd); int p[] = { 0x20 }; Cmd(cd, 0x0E, p, 1); cd.Advance(60000); Ack(cd);   // mode 2340 byte
      int l[] = { 0x00, 0x02, 0x05 }; Cmd(cd, 0x02, l, 3); cd.Advance(60000); Ack(cd);
      Cmd(cd, 0x06); cd.Advance(60000); Ack(cd); cd.Advance(700000); Ack(cd);
      Wr(cd, 0, 3, 0x80);
      r_u8 h0 = Rd(cd, 0, 2), h1 = Rd(cd, 0, 2), h2 = Rd(cd, 0, 2), h3 = Rd(cd, 0, 2);
      CHECK(h0 == 0x00 && h1 == 0x02 && h2 == 0x05 && h3 == 0x02, "mode 2340: header MSF 00:02:05, mode 2"); }

    { Ack(cd); Cmd(cd, 0x09); Drain(cd);
      Cmd(cd, 0x13); cd.Advance(60000); CHECK(Rd(cd, 1, 1) == 0x02 && Rd(cd, 1, 1) == 0x01 && Rd(cd, 1, 1) == 0x02, "GetTN: track 1..2"); Ack(cd);
      int t[] = { 0x00 }; Cmd(cd, 0x14, t, 1); cd.Advance(60000);
      Rd(cd, 1, 1); r_u8 mm = Rd(cd, 1, 1), ss = Rd(cd, 1, 1);
      CHECK(mm == 0x00 && ss == 0x02, "GetTD(0): akhir disc = 190 sektor -> 00:02"); Ack(cd); }

    { CCdrom c2; Irq i2; c2.SetIrq(&i2); c2.InsertDisc(&disc); Wr(c2, 1, 2, 0x1F);                         // audio CD: Play
      int pm[] = { 0x04 }; Cmd(c2, 0x0E, pm, 1); c2.Advance(60000); Ack(c2);                             // mode: laporan posisi
      int l[] = { 0x00, 0x02, 0x05 }; Cmd(c2, 0x02, l, 3); c2.Advance(60000); Ack(c2);
      Cmd(c2, 0x03); c2.Advance(60000); CHECK(Flag(c2) == 3 && Rd(c2, 1, 1) == 0x82, "Play: INT3 dengan stat memutar (0x82)"); Ack(c2);
      c2.Advance(700000); CHECK(Flag(c2) == 1, "Play + mode laporan: INT1 berisi posisi");
      { r_u8 b[8]; for (int i = 0; i < 8; i++) b[i] = Rd(c2, 1, 1); CHECK(b[0] == 0x82 && b[3] == 0x00 && b[4] == 0x02, "laporan posisi: MSF 00:02:xx"); }
      Ack(c2); Cmd(c2, 0x09); Drain(c2);
      int far[] = { 0x00, 0x10, 0x00 }; Cmd(c2, 0x02, far, 3); c2.Advance(60000); Ack(c2);             // posisi di luar akhir disc
      Cmd(c2, 0x03); c2.Advance(60000); Ack(c2); c2.Advance(2000000);
      CHECK(Flag(c2) == 4, "Play melewati akhir disc: INT4 (data end)"); }

    { CCdrom c3; Irq i3; c3.SetIrq(&i3); c3.InsertDisc(&disc); Wr(c3, 1, 2, 0x1F);                         // baca sektor dua tahap (seperti game nyata)
      int pm[] = { 0x20 }; Cmd(c3, 0x0E, pm, 1); c3.Advance(60000); Ack(c3);                             // mode 2340 byte (seluruh sektor)
      int l[] = { 0x00, 0x02, 0x05 }; Cmd(c3, 0x02, l, 3); c3.Advance(60000); Ack(c3);
      Cmd(c3, 0x06); c3.Advance(60000); Ack(c3); c3.Advance(700000); Ack(c3);
      Wr(c3, 0, 3, 0x00); Wr(c3, 0, 3, 0x80);                                                            // reset FIFO lalu muat
      r_u8 hdr[12]; for (int i = 0; i < 12; i++) hdr[i] = Rd(c3, 0, 2);                                  // tahap 1: header + subheader
      Wr(c3, 0, 3, 0x80);                                                                                 // BFRD lagi saat FIFO belum habis: TIDAK memutar ulang
      r_u8 d0 = Rd(c3, 0, 2), d1 = Rd(c3, 0, 2);
      CHECK(hdr[0] == 0x00 && hdr[1] == 0x02 && hdr[2] == 0x05 && hdr[3] == 0x02, "tahap 1: 12 byte pertama = header MSF 00:02:05 + mode");
      CHECK(d0 == (r_u8)(5 * 7 + 0) && d1 == (r_u8)(5 * 7 + 1), "tahap 2: BFRD kedua melanjutkan ke data pengguna (bukan memutar ulang ke header)"); }

    { CCdrom nd; Irq i2; nd.SetIrq(&i2); Wr(nd, 1, 2, 0x1F); nd.InsertDisc(0);
      Cmd(nd, 0x1A); nd.Advance(60000); Ack(nd); nd.Advance(30000); CHECK(Flag(nd) == 5, "tanpa disc: GetID -> INT5"); }

    { TCueInfo ci; const char* cue = "FILE \"Game (USA).bin\" BINARY\n  TRACK 01 MODE2/2352\n    INDEX 01 00:00:00\n  TRACK 02 AUDIO\n    INDEX 01 20:00:00\n";
      bool ok = ParseCue(cue, (int)strlen(cue), ci);
      CHECK(ok && strcmp(ci.file, "Game (USA).bin") == 0 && ci.sectorSize == 2352 && ci.tracks == 2, "parse CUE: berkas, 2352, 2 track"); }

    { CPsxBus bus; memset(ram, 0, sizeof(ram)); memset(bios, 0, sizeof(bios)); bus.SetMemory(ram, bios); bus.Reset();
      bus.Cd().InsertDisc(&disc); bus.s.imask = 4;
      bus.Write32(0xBF801800, 1); bus.Write32(0xBF801802, 0x1F); bus.Write32(0xBF801800, 0);    // index1: enable INT; kembali index0
      bus.Write32(0xBF801802, 0x00); bus.Write32(0xBF801802, 0x02); bus.Write32(0xBF801802, 0x03);
      bus.Write32(0xBF801801, 0x02); bus.RunTimed(60000);                                         // Setloc 00:02:03
      CHECK(bus.s.istat & 4, "bus: IRQ2 CD-ROM naik di I_STAT");
      bus.Write32(0xBF801800, 1); bus.Write32(0xBF801803, 0x1F); bus.Write32(0xBF801800, 0);
      bus.Write32(0xBF801801, 0x06); bus.RunTimed(60000); bus.Write32(0xBF801800, 1); bus.Write32(0xBF801803, 0x1F); bus.Write32(0xBF801800, 0);
      bus.RunTimed(700000); bus.Write32(0xBF801800, 1); bus.Write32(0xBF801803, 0x1F); bus.Write32(0xBF801800, 0);
      bus.Write32(0xBF801803, 0x80);                                                              // BFRD
      bus.Write32(0xBF8010F0, 0x07654321 | (1u << 15));                                           // aktifkan DMA kanal 3
      bus.Write32(0xBF8010B0, 0x4000); bus.Write32(0xBF8010B4, 0x200); bus.Write32(0xBF8010B8, 0x11000000);   // 512 kata
      int ok = 1; for (int i = 0; i < 2048; i++) if (ram[0x4000 + i] != (unsigned char)(3 * 7 + i)) { ok = 0; break; }
      CHECK(ok, "DMA kanal 3: sektor 3 disalin ke RAM"); }

    printf("\n%s (%d gagal)\n", fails ? "ADA YANG GAGAL" : "SEMUA UJI LULUS", fails);
    return fails ? 1 : 0;
    }
