// Rekam video + audio dari emulator di PC (untuk demonstrasi). Frame mentah RGB24 320x240 ke stdout, audio ke berkas WAV.
//   ./record_test BIOS.bin disc.bin total_frame "awal-akhir,awal-akhir" "skrip tombol" audio.wav  |  ffmpeg ...
// Satu frame emulasi = 560000 siklus (60,48 Hz). Video diambil tiap 2 frame -> 30,24 fps; audio hanya dari jendela yang direkam.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>
#include "PsxBus.h"
struct FileReader : IFileReader
    {
    FILE* f; r_u32 n;
    bool Read(r_u32 off, r_u8* b, r_u32 len) { if (fseek(f, (long)off, SEEK_SET)) return false; return fread(b, 1, len, f) == len; }
    r_u32 Size() { return n; }
    };
struct Press { int at; unsigned mask; int len; };
int main(int argc, char** argv)
    {
    if (argc < 7) { fprintf(stderr, "pemakaian: record_test BIOS disc total jendela skrip audio.wav\n"); return 1; }
    const int total = atoi(argv[3]);
    int wa[16], wb[16], nw = 0; { const char* t = argv[4]; while (*t && nw < 16) { int a, b; if (sscanf(t, "%d-%d", &a, &b) != 2) break; wa[nw] = a; wb[nw] = b; nw++; const char* c = strchr(t, ','); if (!c) break; t = c + 1; } }
    Press sc[256]; int ns = 0; { const char* t = argv[5]; while (*t && ns < 256) { int a, l; unsigned m; if (sscanf(t, "%d:%x:%d", &a, &m, &l) != 3) break; sc[ns].at = a; sc[ns].mask = m; sc[ns].len = l; ns++; const char* c = strchr(t, ','); if (!c) break; t = c + 1; } }
    static unsigned char ram[0x200000], bios[0x80000]; static r_u16 vram[1024 * 512], out[1024 * 512];
    FILE* f = fopen(argv[1], "rb"); if (!f || fread(bios, 1, sizeof(bios), f) != sizeof(bios)) { fprintf(stderr, "BIOS?\n"); return 1; } fclose(f);
    FileReader fr; fr.f = fopen(argv[2], "rb"); if (!fr.f) return 1; fseek(fr.f, 0, SEEK_END); fr.n = (r_u32)ftell(fr.f);
    CDisc disc(&fr, 2352, 1);
    CGpu gpu(vram); CPsxBus bus; bus.SetMemory(ram, bios); bus.SetGpu(&gpu); bus.Reset(); bus.Cd().InsertDisc(&disc); bus.SetBlockMode(true, false);
    std::vector<short> audio; static short pcm[2 * 8192]; static unsigned char rgb[320 * 240 * 3]; long vframes = 0;
    for (int i = 1; i <= total; i++)
        {
        unsigned m = 0; for (int k = 0; k < ns; k++) if (i >= sc[k].at && i < sc[k].at + sc[k].len) m |= sc[k].mask;
        bus.SetPad(0, (r_u16)m);
        bus.RunTimed(560000); bus.RaiseIrq(0);
        bool rec = false; for (int k = 0; k < nw; k++) if (i >= wa[k] && i < wb[k]) rec = true;
        int n; while ((n = bus.Spu().ReadSamples(pcm, 8192)) > 0) { if (rec) audio.insert(audio.end(), pcm, pcm + n * 2); if (n < 8192) break; }
        if (rec && (i % 2) == 0)
            {
            int w, h; gpu.DisplaySize(w, h); gpu.Convert(out, 1024);
            for (int y = 0; y < 240; y++) for (int x = 0; x < 320; x++)
                {
                r_u16 v = out[(y * h / 240) * 1024 + (x * w / 320)];
                unsigned char* p = rgb + (y * 320 + x) * 3; p[0] = (unsigned char)((v >> 11) << 3); p[1] = (unsigned char)(((v >> 5) & 63) << 2); p[2] = (unsigned char)((v & 31) << 3);
                }
            fwrite(rgb, 1, sizeof(rgb), stdout); vframes++;
            }
        }
    FILE* o = fopen(argv[6], "wb"); unsigned dl = (unsigned)audio.size() * 2, rl = 36 + dl, fl = 16, sr = 44100, br = 44100 * 4; unsigned short fmt = 1, ch = 2, ba = 4, bps = 16;
    fwrite("RIFF", 1, 4, o); fwrite(&rl, 4, 1, o); fwrite("WAVEfmt ", 1, 8, o); fwrite(&fl, 4, 1, o); fwrite(&fmt, 2, 1, o); fwrite(&ch, 2, 1, o); fwrite(&sr, 4, 1, o); fwrite(&br, 4, 1, o); fwrite(&ba, 2, 1, o); fwrite(&bps, 2, 1, o);
    fwrite("data", 1, 4, o); fwrite(&dl, 4, 1, o); fwrite(audio.data(), 2, audio.size(), o); fclose(o);
    fprintf(stderr, "video: %ld frame (%.1f s @30,24 fps); audio: %.1f s\n", vframes, vframes / 30.24, audio.size() / 2 / 44100.0);
    return 0;
    }
