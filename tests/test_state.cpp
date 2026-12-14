// g++ -O2 -I../inc test_state.cpp ../src/R3000.cpp ../src/R3000Blocks.cpp ../src/Gte.cpp ../src/Gpu.cpp ../src/Cdrom.cpp ../src/Spu.cpp ../src/Mdec.cpp ../src/MemCard.cpp ../src/PsxBus.cpp -o test_state
// Uji save/load state: simpan di tengah jalan, lanjutkan N langkah (hasil A); mesin BARU (dengan riwayat lain) memuat state itu dan melanjutkan N langkah (hasil B); A harus == B.
// Keadaan internal perangkat dibuat TERLIHAT: CPU menjalankan kode nyata di RAM, dan "probe" menyalin status banyak perangkat ke RAM.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>
#include "PsxBus.h"
#include "StateIO.h"
static int fails = 0;
#define CHECK(cond, msg) do { if (!(cond)) { printf("GAGAL: %s (baris %d)\n", msg, __LINE__); fails++; } else printf("ok    : %s\n", msg); } while (0)
static unsigned rng = 3; static unsigned R() { rng = rng * 1664525u + 1013904223u; return rng >> 8; }
static unsigned long long Fnv(const void* p, size_t n, unsigned long long h = 1469598103934665603ULL) { const unsigned char* b = (const unsigned char*)p; for (size_t i = 0; i < n; i++) { h ^= b[i]; h *= 1099511628211ULL; } return h; }

// disc sintetis 2048 byte/sektor di memori (dipakai kedua mesin; objek disc dipasang terpisah, TIDAK ikut state)
struct MemReader : IFileReader { std::vector<unsigned char> d; bool Read(r_u32 o, r_u8* b, r_u32 l) { if (o + l > d.size()) return false; memcpy(b, &d[o], l); return true; } r_u32 Size() { return (r_u32)d.size(); } };
static MemReader gDiscData; static bool gDiscInit = false;

struct Machine
    {
    unsigned char* ram; unsigned char* bios; r_u16* vram; CGpu* gpu; CPsxBus* bus; CDisc* disc;
    Machine() : ram(new unsigned char[0x200000]), bios(new unsigned char[0x80000]), vram(new r_u16[1024 * 512])
        {
        if (!gDiscInit) { gDiscInit = true; gDiscData.d.resize(2048 * 200); unsigned s = 99; for (size_t i = 0; i < gDiscData.d.size(); i++) { s = s * 1664525u + 1013904223u; gDiscData.d[i] = (unsigned char)(s >> 16); } }
        memset(ram, 0, 0x200000); memset(bios, 0, 0x80000); memset(vram, 0, 1024 * 512 * 2);
        gpu = new CGpu(vram); bus = new CPsxBus; bus->SetMemory(ram, bios); bus->SetGpu(gpu); bus->Reset(); bus->SetBlockMode(true, true);
        disc = new CDisc(&gDiscData, 2048, 1); bus->Cd().InsertDisc(disc);
        bus->Write32(0xBF8010F0, 0x0FEDCBA9u);                                  // aktifkan semua kanal DMA (DPCR)
        { unsigned s = 12345; r_u8* sr = bus->Spu().Ram(); for (int i = 0; i < 0x80000; i++) { s = s * 1664525u + 1013904223u; sr[i] = (r_u8)(s >> 20); } }   // RAM suara berisi pola
        { unsigned s = 777; const unsigned alu[] = { 0x21, 0x23, 0x24, 0x25, 0x26, 0x27, 0x2A, 0x2B };                     // loop kode ALU nyata di RAM (cache blok terpakai)
          for (int i = 0; i < 3000; i++) { s = s * 1664525u + 1013904223u; unsigned rs = 8 + (s >> 8) % 8, rt = 8 + (s >> 12) % 8, rd = 8 + (s >> 16) % 8; bus->Write32(0x80010000u + i * 4, (rs << 21) | (rt << 16) | (rd << 11) | alu[(s >> 20) % 8]); }
          bus->Write32(0x80010000u + 3000 * 4, 0x08004000u); bus->Write32(0x80010000u + 3001 * 4, 0); for (int i = 8; i < 16; i++) bus->s.r[i] = 0x1111u * i; }
        bus->s.cop0[12] = 0x401; bus->SetPc(0x80010000u);                      // CPU menjalankan kode di RAM (interrupt diizinkan)
        }
    ~Machine() { delete bus; delete disc; delete gpu; delete[] ram; delete[] bios; delete[] vram; }
    void Save(std::vector<unsigned char>& out) { CStateWriter probe(0); bus->SaveState(probe); gpu->SaveState(probe); probe.Section("VRAM", vram, 1024 * 512 * 2);
        out.resize(probe.Size()); CStateWriter w(&out[0]); bus->SaveState(w); gpu->SaveState(w); w.Section("VRAM", vram, 1024 * 512 * 2); }
    bool Load(const std::vector<unsigned char>& in) { CStateReader r(&in[0], (r_u32)in.size()); if (!bus->ValidateState(r) || !r.Has("GPU0", sizeof(CGpu)) || !r.Has("VRAM", 1024 * 512 * 2)) return false;
        bus->LoadState(r); gpu->LoadState(r); r.Copy("VRAM", vram, 1024 * 512 * 2); return true; }
    unsigned long long Hash(const std::vector<short>* audio = 0) const { unsigned long long h = Fnv(ram, 0x200000); h = Fnv(vram, 1024 * 512 * 2, h); h = Fnv(&bus->s, sizeof(bus->s), h); if (audio && !audio->empty()) h = Fnv(&(*audio)[0], audio->size() * 2, h); return h; }
    };

// Probe: baca status banyak perangkat dan salin ke RAM supaya keadaan internalnya ikut terlihat pada hash.
static void Probe(Machine& m, int step)
    {
    unsigned base = 0x80020000u + (unsigned)(step % 64) * 64;
    unsigned v[20]; int k = 0;
    for (int t = 0; t < 3; t++) v[k++] = m.bus->Read16(0xBF801100 + t * 16) | (m.bus->Read16(0xBF801104 + t * 16) << 16);      // counter + mode timer
    for (int voice = 0; voice < 4; voice++) v[k++] = m.bus->Read16(0xBF801C0C + voice * 16);                                       // volume ADSR saat ini
    v[k++] = m.bus->Read16(0xBF801D9C); v[k++] = m.bus->Read16(0xBF801DAE);                                                       // ENDX, SPUSTAT
    v[k++] = m.bus->Read32(0xBF801814); v[k++] = m.bus->Read32(0xBF801824); v[k++] = m.bus->Read16(0xBF801044);                    // GPUSTAT, status MDEC, JOY_STAT
    v[k++] = m.bus->Cd().ReadReg(0, 1) | (m.bus->Cd().ReadReg(3, 1) << 8) | (m.bus->Cd().ReadReg(1, 1) << 16);                    // status/INT/respons CD-ROM
    v[k++] = m.bus->Read16(0xBF80104A) | (m.bus->Read16(0xBF801048) << 16);                                                       // JOY_CTRL, JOY_MODE
    for (int i = 0; i < k; i++) m.bus->Write32(base + i * 4, v[i]);
    // DMA kanal 4 membaca 8 kata dari posisi transfer SPU saat ini -> RAM (membuat alamat transfer & isi RAM SPU teramati)
    m.bus->Write32(0xBF8010C0, 0x30000u + (unsigned)(step % 64) * 64); m.bus->Write32(0xBF8010C4, 0x00010008); m.bus->Write32(0xBF8010C8, 0x01000200);
    }

static void Workload(Machine& m, int steps, std::vector<short>* audio, unsigned seed)
    {
    rng = seed; static short pcm[2 * 8192];
    for (int i = 0; i < steps; i++)
        {
        m.bus->RunTimed(1500 + R() % 1500);
        switch (R() % 17)
            {
            case 0: m.bus->Write32(0xBF801810, 0x02000000u | (R() & 0xFFFFFF)); m.bus->Write32(0xBF801810, (R() & 0x1F0) | ((R() & 0xFF) << 16)); m.bus->Write32(0xBF801810, (16 + R() % 64) | ((16 + R() % 64) << 16)); break;   // fill
            case 1: { m.bus->Write32(0xBF801810, 0x28000000u | (R() & 0xFFFFFF)); for (int q = 0; q < 4; q++) m.bus->Write32(0xBF801810, (R() % 320) | ((R() % 230) << 16)); break; }                                  // segi empat
            case 2: { static const unsigned e[] = { 0xE1000000u, 0xE2000000u, 0xE3000000u, 0xE4000000u, 0xE5000000u, 0xE6000000u }; unsigned c = e[R() % 6] | (R() & 0x7FFFFF); if ((c >> 24) == 0xE4) c = 0xE4000000u | (200 + R() % 100) | ((150 + R() % 90) << 10); m.bus->Write32(0xBF801810, c); break; }    // pengaturan GPU
            case 3: { unsigned v = R() % 24; unsigned a8 = R() % 0x1000; m.bus->Write16(0xBF801DA6, a8); for (int q = 0; q < 48; q++) m.bus->Write16(0xBF801DA8, R() & 0xFFFF);   // unggah data ADPCM acak ke RAM SPU
                      m.bus->Write16(0xBF801DAA, 0xC000); m.bus->Write16(0xBF801C00 + v * 16, 0x3FFF); m.bus->Write16(0xBF801C02 + v * 16, 0x2FFF); m.bus->Write16(0xBF801C04 + v * 16, 0x200 + R() % 0x1800);
                      m.bus->Write16(0xBF801C06 + v * 16, a8); m.bus->Write16(0xBF801C08 + v * 16, 0x000F | ((R() % 4) << 8)); m.bus->Write16(0xBF801C0A + v * 16, (R() % 32)); break; }
            case 4: m.bus->Write16(0xBF801D88, (R() & 0xFFFF)); m.bus->Write16(0xBF801D8A, R() & 0xFF); break;                                               // key on (banyak voice)
            case 5: m.bus->Write16(0xBF801D8C, R() & 0xFFFF); break;                                                                                         // key off
            case 6: m.bus->Write16(0xBF801104 + (R() % 3) * 16, R() & 0x3FF); m.bus->Write16(0xBF801108 + (R() % 3) * 16, R() & 0xFFFF); break;             // timer
            case 7: m.bus->SetPad(0, (r_u16)R()); m.bus->Write16(0xBF80104A, 0x1003); m.bus->Write16(0xBF801040, R() % 2 ? 0x01 : 0x81); break;              // joypad / kartu
            case 8: { m.bus->Write32(0xBF801820, 0x40000001u); for (int q = 0; q < 32; q++) m.bus->Write32(0xBF801820, 0x01010101u * (1 + R() % 20)); break; }  // MDEC: tabel kuantisasi
            case 9: { if (R() % 2) { m.bus->Write32(0xBF801820, 0x20000000u | (((R() % 2) ? 3u : 2u) << 27) | 6u);                                            // MDEC: satu makroblok lengkap (6 blok: DC + EOB)
                                     for (int q = 0; q < 6; q++) m.bus->Write32(0xBF801820, ((R() % 300) | (8u << 10)) | (0xFE00u << 16)); }
                      else { unsigned n = 6 + R() % 6; m.bus->Write32(0xBF801820, 0x20000000u | (3u << 27) | n); for (unsigned q = 0; q < n && q < 5; q++) m.bus->Write32(0xBF801820, R()); }   // parameter sebagian
                      break; }
            case 10: { unsigned r = R() % 6; CCdrom& cd = m.bus->Cd();
                       if (r == 0) { cd.WriteReg(0, 0); cd.WriteReg(2, 0x00); cd.WriteReg(2, 0x02); cd.WriteReg(2, R() % 40); cd.WriteReg(1, 0x02); }         // Setloc
                       else if (r == 1) { cd.WriteReg(0, 0); cd.WriteReg(1, 0x06); }                                                                          // ReadN
                       else if (r == 2) { cd.WriteReg(0, 0); cd.WriteReg(1, 0x09); }                                                                          // Pause
                       else if (r == 3) { cd.WriteReg(0, 1); cd.WriteReg(2, 0x1F); cd.WriteReg(3, 0x1F); }                                                    // enable INT + ack
                       else if (r == 4) { cd.WriteReg(0, 0); cd.WriteReg(3, 0x80); }                                                                          // BFRD
                       else { cd.WriteReg(0, 0); cd.WriteReg(1, 0x01); }                                                                                      // GetStat
                       break; }
            case 11: m.bus->Write32(0xBF801074, R() & 0x7FF); m.bus->RaiseIrq(R() % 8); break;                                                               // interrupt
            case 12: m.bus->Write32(0x80010000u + (R() % 3000) * 4, R()); break;                                                                             // ubah kode di RAM
            case 14: m.bus->Write32(0xBF801090, 0x40000u + (R() % 64) * 4096); m.bus->Write32(0xBF801094, 0x00010020); m.bus->Write32(0xBF801098, 0x01000200); break;   // DMA MDEC->RAM (menunggu data bila FIFO kosong)
            case 15: m.bus->Write16(0xBF80104A, 0x1003 | ((R() % 2) << 13)); m.bus->Write16(0xBF801048, R() & 0xFF); break;                                   // kontrol / mode joypad
            default: { unsigned w = R() % 20; for (unsigned q = 0; q < w; q++) (void)m.bus->Mdec().ReadWord(); break; }                                       // baca keluaran MDEC
            }
        Probe(m, i);
        int n; while ((n = m.bus->Spu().ReadSamples(pcm, 8192)) > 0) { if (audio) audio->insert(audio->end(), pcm, pcm + n * 2); if (n < 8192) break; }
        }
    }

int main()
    {
    std::vector<unsigned char> st;
    { // 1. Round-trip beban kerja campuran
      int ok = 0, total = 0;
      for (unsigned seed = 1; seed <= 12; seed++)
          {
          Machine a; Workload(a, 60, 0, seed * 77);                       // pemanasan
          a.Save(st);
          std::vector<short> audA; Workload(a, 80, &audA, seed * 991);    // lanjut -> hasil A
          Machine b; Workload(b, 25, 0, seed * 13);                       // mesin B sengaja punya keadaan LAIN dulu
          bool loaded = b.Load(st);
          std::vector<short> audB; Workload(b, 80, &audB, seed * 991);
          total++; if (loaded && a.Hash(&audA) == b.Hash(&audB)) ok++; else printf("  seed %u: tidak sama (dimuat=%d)\n", seed, (int)loaded);
          }
      char msg[160]; snprintf(msg, sizeof(msg), "round-trip state pada beban kerja campuran: %d dari %d identik (RAM + VRAM + register + audio)", ok, total); CHECK(ok == total, msg); }

    { // 2. Ukuran state
      Machine a; Workload(a, 10, 0, 5); a.Save(st); char msg[120]; snprintf(msg, sizeof(msg), "ukuran state penuh = %u KB (RAM 2 MB + VRAM 1 MB + RAM suara 512 KB + register)", (unsigned)(st.size() / 1024)); CHECK(st.size() > 3500 * 1024 && st.size() < 3700 * 1024, msg); }

    { // 3. State rusak / terpotong ditolak TANPA mengubah mesin
      Machine a; Workload(a, 10, 0, 9); a.Save(st);
      Machine b; Workload(b, 10, 0, 21); unsigned long long before = b.Hash();
      std::vector<unsigned char> cut(st.begin(), st.begin() + st.size() / 2);
      CHECK(!b.Load(cut) && b.Hash() == before, "state terpotong ditolak dan mesin tidak berubah");
      std::vector<unsigned char> bad = st; bad[0] = 'X'; bad[1] = 'X'; bad[2] = 'X'; bad[3] = 'X';
      CHECK(!b.Load(bad) && b.Hash() == before, "bagian dengan tag rusak ditolak dan mesin tidak berubah"); }

    { // 4. Memuat state ke mesin yang sama memulihkan keadaan lama
      Machine a; Workload(a, 30, 0, 4); a.Save(st); unsigned long long h0 = a.Hash(); Workload(a, 50, 0, 8); unsigned long long h1 = a.Hash();
      a.Load(st); CHECK(a.Hash() == h0 && h0 != h1, "memuat state ke mesin yang sama mengembalikan keadaan lama persis"); }

    { // 5. DMA MDEC->RAM yang MENUNGGU data harus tetap menunggu setelah state dimuat di mesin baru
      Machine a; a.bus->Write32(0xBF801824, 0x60000000u); while (a.bus->Mdec().OutWords()) a.bus->Mdec().ReadWord();
      a.bus->Write32(0xBF801090, 0x50000); a.bus->Write32(0xBF801094, 0x00010080); a.bus->Write32(0xBF801098, 0x01000200);      // pending: FIFO kosong
      a.Save(st); Machine b; b.Load(st);
      for (int pass = 0; pass < 2; pass++) { Machine& m = pass ? b : a;
          m.bus->Write32(0xBF801820, 0x40000001u); for (int q = 0; q < 32; q++) m.bus->Write32(0xBF801820, 0x02020202u);
          m.bus->Write32(0xBF801820, 0x20000000u | (3u << 27) | 6u); for (int q = 0; q < 6; q++) m.bus->Write32(0xBF801820, (100u | (8u << 10)) | (0xFE00u << 16)); }
      CHECK(a.bus->Read32(0x80050000) == b.bus->Read32(0x80050000) && a.bus->Read32(0x80050000) != 0 && !(b.bus->Read32(0xBF801098) & (1u << 24)), "DMA MDEC yang menunggu: tetap menunggu lalu selesai setelah dimuat (data tiba -> RAM terisi)"); }

    { // 6. Alamat transfer SPU: membaca lanjutan lewat DMA harus sama setelah dimuat
      Machine a; a.bus->Write16(0xBF801DA6, 0x400); for (int q = 0; q < 10; q++) a.bus->Write16(0xBF801DA8, 0xA000 + q);
      a.Save(st); Machine b; b.bus->Write16(0xBF801DA6, 0x900); b.Load(st);
      for (int pass = 0; pass < 2; pass++) { Machine& m = pass ? b : a; m.bus->Write32(0xBF8010C0, 0x60000); m.bus->Write32(0xBF8010C4, 0x00010008); m.bus->Write32(0xBF8010C8, 0x01000200); }
      bool same = true; for (int q = 0; q < 8; q++) if (a.bus->Read32(0x80060000 + q * 4) != b.bus->Read32(0x80060000 + q * 4)) same = false;
      CHECK(same, "alamat transfer SPU dipulihkan: DMA baca lanjutan menghasilkan data sama"); }

    { // 7. Cache blok harus dibuang saat memuat: kode lain di alamat yang sama tidak boleh dijalankan dari cache lama
      Machine a, b; const unsigned L = 0x80070000u;
      for (int pass = 0; pass < 2; pass++) { Machine& m = pass ? b : a; m.bus->Write32(L, pass ? 0x25080064u : 0x25080001u); m.bus->Write32(L + 4, 0x08000000u | ((L >> 2) & 0x3FFFFFF)); m.bus->Write32(L + 8, 0);
          m.bus->s.r[8] = 0; m.bus->SetPc(L); m.bus->s.cop0[12] = 0; m.bus->RunTimed(400); }
      a.Save(st); b.Load(st);
      a.bus->s.r[8] = 0; b.bus->s.r[8] = 0; a.bus->RunTimed(300); b.bus->RunTimed(300);
      CHECK(a.bus->s.r[8] == b.bus->s.r[8] && a.bus->s.r[8] >= 90 && a.bus->s.r[8] <= 110, "cache blok dibuang saat memuat: B menjalankan kode milik A (t0 ~100, bukan ~10000 dari kodenya sendiri)"); }

    printf("\n%s (%d gagal)\n", fails ? "ADA YANG GAGAL" : "SEMUA UJI LULUS", fails);
    return fails ? 1 : 0;
    }
