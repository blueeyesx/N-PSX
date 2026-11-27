// Uji boot BIOS di PC (BIOS TIDAK disertakan; beri path sendiri):
//   g++ -O2 -I../inc boot_test.cpp ../src/*.cpp(kecuali yang Symbian) ... -o boot_test && ./boot_test /path/SCPH1001.BIN [frame] [out.ppm] [disc.iso] [audio.wav]
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "PsxBus.h"

struct FileReader : IFileReader
    {
    FILE* f; r_u32 n;
    bool Read(r_u32 off, r_u8* b, r_u32 len) { if (fseek(f, (long)off, SEEK_SET)) return false; return fread(b, 1, len, f) == len; }
    r_u32 Size() { return n; }
    };

int main(int argc, char** argv)
    {
    if (argc < 2) { printf("pemakaian: boot_test BIOS.bin [jumlah_frame] [keluaran.ppm] [disc.iso|.bin] [audio.wav]\n"); return 1; }
    int frames = argc > 2 ? atoi(argv[2]) : 300;
    static unsigned char ram[0x200000], bios[0x80000]; static r_u16 vram[1024 * 512], out[1024 * 512];
    FILE* f = fopen(argv[1], "rb"); if (!f || fread(bios, 1, sizeof(bios), f) != sizeof(bios)) { printf("BIOS tidak terbaca (harus 512 KB)\n"); return 1; } fclose(f);
    CGpu gpu(vram); CPsxBus bus; bus.SetMemory(ram, bios); bus.SetGpu(&gpu); bus.Reset();
    FileReader fr; fr.f = 0; fr.n = 0; CDisc* disc = 0;
    if (argc > 4)
        {
        fr.f = fopen(argv[4], "rb"); if (fr.f) { fseek(fr.f, 0, SEEK_END); fr.n = (r_u32)ftell(fr.f);
            const char* e = strrchr(argv[4], '.'); int ss = (e && !strcmp(e, ".iso")) ? 2048 : 2352; disc = new CDisc(&fr, ss, 1); bus.Cd().InsertDisc(disc); printf("disc dipasang: %u byte, sektor %d\n", fr.n, ss); }
        }
    FILE* wav = 0; long pcmFrames = 0; short* pcm = 0; if (argc > 5) { wav = fopen(argv[5], "wb"); pcm = new short[2 * 8192]; unsigned char hdr[44] = {0}; fwrite(hdr, 1, 44, wav); }
    int peak = 0; long loud = 0;
    r_u32 lastPc = 0; int same = 0;
    for (int fr_i = 0; fr_i < frames; fr_i++)
        {
        bus.RunTimed(560000); bus.RaiseIrq(0);
        { int n; while ((n = bus.Spu().ReadSamples(pcm ? pcm : (short*)out, 8192)) > 0) { for (int k = 0; k < n * 2; k++) { int a = (pcm ? pcm : (short*)out)[k]; if (a < 0) a = -a; if (a > peak) peak = a; if (a > 500) loud++; } if (wav) { fwrite(pcm, 4, n, wav); pcmFrames += n; } if (n < 8192) break; } }
        if (fr_i % 30 == 0 || fr_i == frames - 1)
            {
            int w, h; gpu.DisplaySize(w, h);
            printf("frame %4d  pc=%08X  SR=%08X  istat=%X imask=%X  tampil %dx%d\n", fr_i, bus.s.pc, bus.s.cop0[12], bus.s.istat, bus.s.imask, w, h);
            }
        if (bus.s.pc == lastPc) same++; else same = 0; lastPc = bus.s.pc;
        }
    printf("audio: puncak amplitudo %d, sampel keras %ld, frame ditulis %ld\n", peak, loud, pcmFrames);
    if (wav) { unsigned dl = (unsigned)pcmFrames * 4, rl = 36 + dl, fl = 16, sr = 44100, br = 44100 * 4; unsigned short fmt = 1, ch = 2, ba = 4, bps = 16; fseek(wav, 0, SEEK_SET);
        fwrite("RIFF", 1, 4, wav); fwrite(&rl, 4, 1, wav); fwrite("WAVEfmt ", 1, 8, wav); fwrite(&fl, 4, 1, wav); fwrite(&fmt, 2, 1, wav); fwrite(&ch, 2, 1, wav); fwrite(&sr, 4, 1, wav); fwrite(&br, 4, 1, wav); fwrite(&ba, 2, 1, wav); fwrite(&bps, 2, 1, wav); fwrite("data", 1, 4, wav); fwrite(&dl, 4, 1, wav); fclose(wav); }
    int w, h; gpu.DisplaySize(w, h); gpu.Convert(out, 1024);
    // statistik: piksel non-hitam
    int lit = 0; for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) if (out[y * 1024 + x]) lit++;
    printf("piksel tidak hitam di area tampil: %d dari %d\n", lit, w * h);
    if (argc > 3)
        {
        FILE* o = fopen(argv[3], "wb"); fprintf(o, "P6\n%d %d\n255\n", w, h);
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++)
            { r_u16 v = out[y * 1024 + x]; unsigned char c[3] = { (unsigned char)((v >> 11) << 3), (unsigned char)(((v >> 5) & 63) << 2), (unsigned char)((v & 31) << 3) }; fwrite(c, 1, 3, o); }
        fclose(o);
        }
    return 0;
    }
