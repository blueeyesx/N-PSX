// Uji memainkan disc di PC: BIOS + citra disc, simpan tangkapan layar berkala.
//   g++ -O2 -I../inc play_test.cpp <src inti> -o play_test && ./play_test BIOS.bin disc.bin [frame] [interval] [awalan_keluaran]
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "PsxBus.h"
#include "Screenshot.h"
struct FileReader : IFileReader
    {
    FILE* f; r_u32 n;
    bool Read(r_u32 off, r_u8* b, r_u32 len) { if (fseek(f, (long)off, SEEK_SET)) return false; return fread(b, 1, len, f) == len; }
    r_u32 Size() { return n; }
    };
struct FileSink : IByteSink { FILE* f; bool Write(const r_u8* d, r_u32 n) { return fwrite(d, 1, n, f) == n; } };
// Screenshot PNG lewat jalur yang sama dengan CPsxCore::TakeScreenshot: Convert(stride 1024) lalu WritePngRgb565
static bool SavePng(CGpu& gpu, const char* path)
    {
    static r_u16 fr[1024 * 512]; int w, h; gpu.DisplaySize(w, h); gpu.Convert(fr, 1024);
    FileSink s; s.f = fopen(path, "wb"); if (!s.f) return false; bool ok = WritePngRgb565(s, fr, w, h, 1024); fclose(s.f); return ok;
    }
static void Dump(CGpu& gpu, const char* path)
    {
    static r_u16 out[1024 * 512]; int w, h; gpu.DisplaySize(w, h); gpu.Convert(out, 1024);
    FILE* o = fopen(path, "wb"); fprintf(o, "P6\n%d %d\n255\n", w, h);
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { r_u16 v = out[y * 1024 + x]; unsigned char c[3] = { (unsigned char)((v >> 11) << 3), (unsigned char)(((v >> 5) & 63) << 2), (unsigned char)((v & 31) << 3) }; fwrite(c, 1, 3, o); }
    fclose(o);
    }
struct Press { int at; unsigned mask; int len; };
static int ParseScript(const char* t, Press* out, int max)
    {
    int n = 0; while (*t && n < max) { int a, l; unsigned m; if (sscanf(t, "%d:%x:%d", &a, &m, &l) != 3) break; out[n].at = a; out[n].mask = m; out[n].len = l; n++; const char* c = strchr(t, ','); if (!c) break; t = c + 1; }
    return n;
    }
#ifdef NPSX_CD_TRACE
int gCdTrace = 0;
#endif
int main(int argc, char** argv)
    {
    if (argc < 3) { printf("pemakaian: play_test BIOS.bin disc.bin [frame] [interval] [awalan]\n"); return 1; }
    int frames = argc > 3 ? atoi(argv[3]) : 1800, every = argc > 4 ? atoi(argv[4]) : 300; const char* pre = argc > 5 ? argv[5] : "/tmp/play";
    static unsigned char ram[0x200000], bios[0x80000]; static r_u16 vram[1024 * 512];
    FILE* f = fopen(argv[1], "rb"); if (!f || fread(bios, 1, sizeof(bios), f) != sizeof(bios)) { printf("BIOS tidak terbaca\n"); return 1; } fclose(f);
    FileReader fr; fr.f = 0; fr.n = 0;
    if (strcmp(argv[2], "-") != 0) { fr.f = fopen(argv[2], "rb"); if (!fr.f) return 1; fseek(fr.f, 0, SEEK_END); fr.n = (r_u32)ftell(fr.f); }
    CDisc disc(&fr, 2352, 1);
    CGpu gpu(vram); CPsxBus bus; bus.SetMemory(ram, bios); bus.SetGpu(&gpu); bus.Reset(); if (fr.f) bus.Cd().InsertDisc(&disc);
    if (const char* ci = getenv("CARD_IN")) { FILE* cf = fopen(ci, "rb"); if (cf) { static r_u8 cb[CMemCard::KSize]; size_t n = fread(cb, 1, sizeof(cb), cf); fclose(cf); printf("kartu dimuat dari %s: %s\n", ci, bus.Card(0).Load(cb, (r_u32)n) ? "ok" : "ukuran salah"); } }
    Press script[64]; int ns = argc > 6 ? ParseScript(argv[6], script, 64) : 0;
    { const char* mode = getenv("NPSX_MODE"); if (!mode) mode = "fast"; if (!strcmp(mode, "interp")) bus.SetBlockMode(false); else if (!strcmp(mode, "exact")) bus.SetBlockMode(true, true); else bus.SetBlockMode(true, false); }
#ifdef NPSX_CD_TRACE
    const char* tr = getenv("NPSX_CD_TRACE_AT"); int traceAt = tr ? atoi(tr) : 0;
#endif
    r_u32 lastPc = 0; int peak = 0; long audioFrames = 0; static r_s16 pcm[2 * 8192];
    for (int i = 1; i <= frames; i++)
        {
        { unsigned m = 0; for (int k = 0; k < ns; k++) if (i >= script[k].at && i < script[k].at + script[k].len) m |= script[k].mask; bus.SetPad(0, (r_u16)m); }
#ifdef NPSX_CD_TRACE
        if (traceAt && i == traceAt) gCdTrace = 70;
#endif
        bus.RunTimed(560000); bus.RaiseIrq(0);
        int n; while ((n = bus.Spu().ReadSamples(pcm, 8192)) > 0) { audioFrames += n; for (int k = 0; k < n * 2; k++) { int a = pcm[k] < 0 ? -pcm[k] : pcm[k]; if (a > peak) peak = a; } if (n < 8192) break; }
        { const char* sa = getenv("NPSX_SHOT_AT"); if (sa && i == atoi(sa)) { char sp[256]; sprintf(sp, "%s_shot_%05d.png", pre, i); printf("screenshot PNG: %s -> %s\n", sp, SavePng(gpu, sp) ? "ok" : "GAGAL"); } }
        if (i % every == 0 || i == frames)
            {
            int w, h; gpu.DisplaySize(w, h); char p[256]; sprintf(p, "%s_%05d.ppm", pre, i); Dump(gpu, p);
            CCdrom& cd = bus.Cd();
            printf("   SIO: pad=%d kartu1=%d kartu2=%d tanpa-perangkat=%d\n", bus.iDbgPad, bus.iDbgCard[0], bus.iDbgCard[1], bus.iDbgNoDev);
            printf("   perintah CD:"); for (int c = 0; c < 64; c++) if (cd.iDbgCmd[c]) printf(" %02X=%d", c, cd.iDbgCmd[c]); printf("   (terakhir %02X)\n", cd.iDbgLastCmd);
            printf("frame %5d pc=%08X SR=%08X tampil %dx%d | CD: sektor=%d lastLoc=%d cmd(Setloc=%d ReadN=%d Pause=%d GetID=%d Seek=%d) | audio puncak=%d\n", i, bus.s.pc, bus.s.cop0[12], w, h, cd.iDbgSectors, cd.iDbgLastLoc, cd.iDbgCmd[2], cd.iDbgCmd[6], cd.iDbgCmd[9], cd.iDbgCmd[0x1A], cd.iDbgCmd[0x15] + cd.iDbgCmd[0x16], peak);
            }
        lastPc = bus.s.pc;
        }
    if (const char* co = getenv("CARD_OUT")) { FILE* cf = fopen(co, "wb"); if (cf) { fwrite(bus.Card(0).Data(), 1, CMemCard::KSize, cf); fclose(cf); printf("kartu ditulis ke %s (berubah=%d)\n", co, (int)bus.Card(0).Dirty()); } }
    { unsigned long long h = 1469598103934665603ULL, hv = h; for (int i = 0; i < 0x200000; i++) { h ^= ram[i]; h *= 1099511628211ULL; } for (int i = 0; i < 1024 * 512; i++) { hv ^= vram[i]; hv *= 1099511628211ULL; }
      for (int i = 0; i < 32; i++) { h ^= bus.s.r[i]; h *= 1099511628211ULL; } h ^= bus.s.pc; h *= 1099511628211ULL;
      printf("HASH cpu=%016llx vram=%016llx pc=%08X blok: %u dieksekusi, %u lewat blok\n", h, hv, bus.s.pc, bus.iDbgBlocks, bus.iDbgBlockInstr); printf("MDEC: %d perintah, %d makroblok didekode\n", bus.Mdec().iDbgCmds, bus.Mdec().iDbgMacroblocks); }
    (void)lastPc; (void)audioFrames;
    return 0;
    }
