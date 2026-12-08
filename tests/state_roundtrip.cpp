// Uji save/load state dengan BIOS + disc nyata (BIOS/disc TIDAK disertakan).
//   ./state_roundtrip BIOS.bin disc.bin frame_simpan frame_lanjut ["frame:maskHex:lama,..."]
// Mesin A: jalan sampai frame_simpan, simpan state, lanjut frame_lanjut frame (hasil A). Mesin B (baru): muat state itu, lanjut frame_lanjut frame (hasil B). A harus == B.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>
#include "PsxBus.h"
#include "StateIO.h"
struct FileReader : IFileReader { FILE* f; r_u32 n; bool Read(r_u32 o, r_u8* b, r_u32 l) { if (fseek(f, (long)o, SEEK_SET)) return false; return fread(b, 1, l, f) == l; } r_u32 Size() { return n; } };
struct Press { int at; unsigned mask; int len; };
static unsigned long long Fnv(const void* p, size_t n, unsigned long long h = 1469598103934665603ULL) { const unsigned char* b = (const unsigned char*)p; for (size_t i = 0; i < n; i++) { h ^= b[i]; h *= 1099511628211ULL; } return h; }
struct M
    {
    unsigned char* ram; unsigned char* bios; r_u16* vram; CGpu* gpu; CPsxBus* bus; CDisc* disc;
    M(const unsigned char* biosData, IFileReader* rd) : ram(new unsigned char[0x200000]), bios(new unsigned char[0x80000]), vram(new r_u16[1024 * 512])
        { memset(ram, 0, 0x200000); memset(vram, 0, 1024 * 512 * 2); memcpy(bios, biosData, 0x80000); gpu = new CGpu(vram); bus = new CPsxBus; bus->SetMemory(ram, bios); bus->SetGpu(gpu); bus->Reset(); bus->SetBlockMode(true, true); disc = new CDisc(rd, 2352, 1); bus->Cd().InsertDisc(disc); }
    ~M() { delete bus; delete disc; delete gpu; delete[] ram; delete[] bios; delete[] vram; }
    void Save(std::vector<unsigned char>& out) { CStateWriter p(0); bus->SaveState(p); gpu->SaveState(p); p.Section("VRAM", vram, 1024 * 512 * 2); out.resize(p.Size()); CStateWriter w(&out[0]); bus->SaveState(w); gpu->SaveState(w); w.Section("VRAM", vram, 1024 * 512 * 2); }
    bool Load(const std::vector<unsigned char>& in) { CStateReader r(&in[0], (r_u32)in.size()); if (!bus->ValidateState(r) || !r.Has("GPU0", sizeof(CGpu)) || !r.Has("VRAM", 1024 * 512 * 2)) return false; bus->LoadState(r); gpu->LoadState(r); r.Copy("VRAM", vram, 1024 * 512 * 2); return true; }
    };
static unsigned long long Run(M& m, int from, int frames, const Press* sc, int ns, unsigned long long h)
    {
    static short pcm[2 * 8192];
    for (int i = from + 1; i <= from + frames; i++)
        {
        unsigned mask = 0; for (int k = 0; k < ns; k++) if (i >= sc[k].at && i < sc[k].at + sc[k].len) mask |= sc[k].mask;
        m.bus->SetPad(0, (r_u16)mask); m.bus->RunTimed(560000); m.bus->RaiseIrq(0);
        int n; while ((n = m.bus->Spu().ReadSamples(pcm, 8192)) > 0) { h = Fnv(pcm, (size_t)n * 4, h); if (n < 8192) break; }
        }
    h = Fnv(m.ram, 0x200000, h); h = Fnv(m.vram, 1024 * 512 * 2, h); h = Fnv(&m.bus->s, sizeof(m.bus->s), h);
    return h;
    }
int main(int argc, char** argv)
    {
    if (argc < 5) { printf("pemakaian: state_roundtrip BIOS disc frame_simpan frame_lanjut [skrip]\n"); return 1; }
    static unsigned char bios[0x80000]; FILE* f = fopen(argv[1], "rb"); if (!f || fread(bios, 1, sizeof(bios), f) != sizeof(bios)) { printf("BIOS?\n"); return 1; } fclose(f);
    FileReader fr; fr.f = fopen(argv[2], "rb"); if (!fr.f) return 1; fseek(fr.f, 0, SEEK_END); fr.n = (r_u32)ftell(fr.f);
    const int saveAt = atoi(argv[3]), cont = atoi(argv[4]);
    Press sc[256]; int ns = 0; if (argc > 5) { const char* t = argv[5]; while (*t && ns < 256) { int a, l; unsigned m; if (sscanf(t, "%d:%x:%d", &a, &m, &l) != 3) break; sc[ns].at = a; sc[ns].mask = m; sc[ns].len = l; ns++; const char* c = strchr(t, ','); if (!c) break; t = c + 1; } }
    M a(bios, &fr); Run(a, 0, saveAt, sc, ns, 1469598103934665603ULL);
    std::vector<unsigned char> st; a.Save(st);
    unsigned long long hA = Run(a, saveAt, cont, sc, ns, 1469598103934665603ULL);
    M b(bios, &fr); bool ok = b.Load(st);
    unsigned long long hB = ok ? Run(b, saveAt, cont, sc, ns, 1469598103934665603ULL) : 0;
    printf("state: %.2f MB | muat=%s | A=%016llx B=%016llx -> %s\n", st.size() / 1048576.0, ok ? "ok" : "GAGAL", hA, hB, (ok && hA == hB) ? "IDENTIK (round-trip benar)" : "BERBEDA");
    return (ok && hA == hB) ? 0 : 1;
    }
