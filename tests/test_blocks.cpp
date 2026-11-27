// Uji ekivalensi: interpreter (A) vs cache blok (B, mode exact) pada program acak. Seluruh keadaan dibandingkan setelah tiap potongan.
//   g++ -O2 -I../inc test_blocks.cpp ../src/R3000.cpp ../src/R3000Blocks.cpp ../src/Gte.cpp -o test_blocks && ./test_blocks
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "R3000.h"

static unsigned rng = 1;
static unsigned R() { rng = rng * 1664525u + 1013904223u; return rng >> 8; }
static unsigned RR(unsigned n) { return R() % n; }

static unsigned char ramA[0x200000], ramB[0x200000], bios[0x80000];
static const unsigned CODE = 0x80010000u, KCODE_WORDS = 600, DATA = 0x80040000u;

static unsigned Enc(unsigned op, unsigned rs, unsigned rt, unsigned imm) { return (op << 26) | (rs << 21) | (rt << 16) | (imm & 0xFFFF); }
static unsigned Reg() { unsigned k = RR(10), r; do { r = k < 6 ? 8 + RR(10) : (k < 8 ? 5 + RR(3) : 1 + RR(30)); } while (r == 3 || r == 4); return r; }   // dominan t0..t9; v1(r3)=basis kode, a0(r4)=basis data tidak disentuh
static int gProfile = 0;

// profil 0 = kacau (banyak cabang, penghalang, eksepsi); 1 = lurus (blok panjang, cabang jarang); 2 = berulang (cabang lokal, SMC sering)
static unsigned RandInstr(int idx, int total)
    {
    (void)idx;
    static const int cum[3][12] = {   // batas kumulatif (dari 100) untuk: alu, shift, shiftV, imm, mul, mem, cabang, jr, jalr, syscall/break, mfc0/rfe, cop2
        { 30, 38, 42, 50, 54, 70, 84, 88, 90, 93, 96, 98 },
        { 42, 52, 55, 70, 74, 92, 95, 96, 96, 96, 97, 99 },
        { 30, 36, 38, 48, 52, 72, 88, 89, 90, 91, 92, 94 } };
    const int* c = cum[gProfile];
    const unsigned k = RR(100), rs = Reg(), rt = Reg(), rd = Reg();
    if ((int)k < c[0]) { static const unsigned fn[] = { 0x21, 0x23, 0x24, 0x25, 0x26, 0x27, 0x2A, 0x2B, 0x20, 0x22 }; return (rs << 21) | (rt << 16) | (rd << 11) | fn[RR(10)]; }
    if ((int)k < c[1]) { static const unsigned fn[] = { 0x00, 0x02, 0x03 }; return (rt << 16) | (rd << 11) | (RR(32) << 6) | fn[RR(3)]; }
    if ((int)k < c[2]) { static const unsigned fn[] = { 0x04, 0x06, 0x07 }; return (rs << 21) | (rt << 16) | (rd << 11) | fn[RR(3)]; }
    if ((int)k < c[3]) { static const unsigned op[] = { 0x09, 0x08, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F }; { static const unsigned im[] = { 0, 1, 0xFFFF, 0x7FFF, 0x8000, 0x0100 }; return Enc(op[RR(8)], rs, rt, RR(3) == 0 ? im[RR(6)] : R()); } }
    if ((int)k < c[4]) { static const unsigned fn[] = { 0x18, 0x19, 0x1A, 0x1B, 0x10, 0x11, 0x12, 0x13 }; return (rs << 21) | (rt << 16) | (rd << 11) | fn[RR(8)]; }
    if ((int)k < c[5])                                                       // load/store: data (a0) atau, sesekali, ke area kode lewat v1 (kode berubah sendiri)
        { static const unsigned op[] = { 0x20, 0x21, 0x23, 0x24, 0x25, 0x28, 0x29, 0x2B, 0x22, 0x26, 0x2A, 0x2E };
          unsigned o = op[RR(12)];
          if (RR(gProfile == 2 ? 6 : 25) == 0 && (o == 0x28 || o == 0x29 || o == 0x2B || o == 0x2A || o == 0x2E)) return Enc(o, 3, rt, (R() % (KCODE_WORDS * 4)) & ~(RR(4) == 0 ? 0u : 3u));
          return Enc(o, 4, rt, RR(2) ? RR(64) : RR(256)); }
    if ((int)k < c[6])                                                       // cabang (maju/mundur pendek) + J/JAL
        { unsigned t = RR(7); int off = (int)RR(gProfile == 1 ? 5 : 9) - (gProfile == 1 ? 1 : 3);
          if (t == 0) return Enc(0x04, rs, rt, off); if (t == 1) return Enc(0x05, rs, rt, off); if (t == 2) return Enc(0x06, rs, 0, off); if (t == 3) return Enc(0x07, rs, 0, off);
          if (t == 4) return Enc(0x01, rs, RR(4) == 0 ? 0x10 : RR(2), off);
          unsigned tg = (CODE >> 2) + RR(total); return ((t == 5 ? 0x02u : 0x03u) << 26) | (tg & 0x03FFFFFF); }
    if ((int)k < c[7]) return ((RR(3) == 0 ? 31u : rs) << 21) | 0x08;        // JR rs / JR $ra (tujuan bisa tak valid)
    if ((int)k < c[8]) { unsigned s2 = RR(3) == 0 ? 31u : rs; return (s2 << 21) | ((RR(3) == 0 ? s2 : 31u) << 11) | 0x09; }   // JALR (kadang rd == rs)
    if ((int)k < c[9]) return RR(3) ? 0x0000000Cu : 0x0000000Du;             // SYSCALL / BREAK
    if ((int)k < c[10]) return RR(2) ? ((0x10u << 26) | (rt << 16) | (12u << 11)) : 0x42000010u;     // MFC0 rt,SR / RFE
    if ((int)k < c[11]) return (0x12u << 26) | (RR(2) ? 0 : (2u << 21)) | (rt << 16) | (RR(32) << 11);   // MFC2 / CFC2
    return RR(2) ? 0u : R();                                                 // nop / sampah (instruksi tak dikenal)
    }

static void Setup(CR3000& c, unsigned char* ram, unsigned seed, bool blocks)
    {
    c.SetMemory(ram, bios); c.Reset(); c.SetBlockMode(blocks, true);
    rng = seed; memset(ram, 0, 0x200000);
    for (unsigned i = 0; i < KCODE_WORDS; i++) { unsigned w = RandInstr((int)i, (int)KCODE_WORDS); c.Write32(CODE + i * 4, w); }
    // handler eksepsi: k0 = EPC; ack I_STAT (tulis 0 ke 0x1F801070 = jalur I/O dalam blok); k0 += 4; jr k0; rfe di delay slot
    const unsigned h[] = { 0x401A7000u, 0x3C1B1F80u, 0xAF601070u, 0x275A0004u, 0x03400008u, 0x42000010u };
    for (unsigned i = 0; i < 6; i++) c.Write32(0x80000080u + i * 4, h[i]);
    for (unsigned i = 0; i < 0x2000; i += 4) c.Write32(DATA + i, R() * 2654435761u);
    static const unsigned edge[] = { 0u, 1u, 0xFFFFFFFFu, 0x7FFFFFFFu, 0x80000000u, 0x7FFF8000u, 0x80007FFFu, 0x0000FFFFu, 0xFFFF0000u };
    for (int i = 1; i < 32; i++) c.s.r[i] = (R() % 4 == 0) ? edge[R() % 9] : (R() * 40503u ^ (R() << 8));
    c.s.r[4] = DATA + 0x400;                                                 // a0 = basis data
    c.s.r[3] = CODE;                                                         // v1 = basis kode (untuk menulis ke kode sendiri)
    if (R() % 2) c.s.r[31] = CODE + 4 * RR(KCODE_WORDS);                     // $ra valid: JR $ra / JALR berguna
    c.s.cop0[12] = 0x00000401u;                                              // IEc=1, IM2 -> interrupt eksternal boleh masuk
    c.SetPc(CODE);
    }

static bool SameState(CR3000& a, CR3000& b, const char** why)
    {
    for (int i = 0; i < 32; i++) if (a.s.r[i] != b.s.r[i]) { *why = "register"; return false; }
    if (a.s.hi != b.s.hi || a.s.lo != b.s.lo) { *why = "hi/lo"; return false; }
    if (a.s.pc != b.s.pc || a.s.npc != b.s.npc) { *why = "pc/npc"; return false; }
    if (a.s.inDelay != b.s.inDelay) { *why = "inDelay"; return false; }
    if (a.s.ldReg != b.s.ldReg || a.s.ldVal != b.s.ldVal) { *why = "load tertunda"; return false; }
    for (int i = 0; i < 32; i++) if (a.s.cop0[i] != b.s.cop0[i]) { *why = "cop0"; return false; }
    for (int i = 0; i < 32; i++) if (a.s.gteD[i] != b.s.gteD[i] || a.s.gteC[i] != b.s.gteC[i]) { *why = "gte"; return false; }
    if (memcmp(ramA, ramB, 0x60000) != 0) { *why = "RAM"; return false; }
    return true;
    }

// Loop yang menimpa instruksinya sendiri SETELAH blok untuk instruksi itu terkompilasi dan dipakai beberapa kali.
// Tanpa invalidasi, blok basi akan tetap menambah 1 (bukan 100).
static bool SmcTest()
    {
    CR3000 A, B; static unsigned char rA[0x200000], rB[0x200000];
    for (int k = 0; k < 2; k++)
        {
        CR3000& c = k ? B : A; unsigned char* ram = k ? rB : rA;
        c.SetMemory(ram, bios); c.Reset(); c.SetBlockMode(k == 1, true); memset(ram, 0, 0x200000); c.s.cop0[12] = 0;
        const unsigned prog[] = {
            0x25080001u,                       // 0:  X: addiu t0,t0,1      (akan ditimpa)
            0x258C0001u,                       // 4:  addiu t4,t4,1         (penghitung putaran)
            0x298D0003u,                       // 8:  slti  t5,t4,3
            0x15A00002u,                       // 12: bne   t5,zero,+2      (lewati sw selama t4<3 -> ke 24)
            0x00000000u,                       // 16: nop (delay)
            0xAC6A0000u,                       // 20: sw    t2,0(v1)        (v1 = CODE: timpa X)
            0x08004000u,                       // 24: j CODE
            0x00000000u };                     // 28: nop
        for (int i = 0; i < 8; i++) c.Write32(CODE + i * 4, prog[i]);
        c.s.r[3] = CODE; c.s.r[10] = 0x25080064u;                              // t2 = "addiu t0,t0,100"
        c.SetPc(CODE); c.Run(80);
        }
    const bool same = memcmp(A.s.r, B.s.r, sizeof(A.s.r)) == 0 && A.s.pc == B.s.pc;
    const bool smc = A.s.r[8] >= 200;                                         // instruksi baru benar-benar dijalankan referensi
    printf("%s: kode menimpa dirinya setelah blok terkompilasi (interpreter t0=%u, blok t0=%u)\n", (same && smc) ? "ok" : "GAGAL", A.s.r[8], B.s.r[8]);
    return same && smc;
    }

// Kode lurus yang melintasi batas halaman 4 KB; instruksi di halaman ke-2 ditimpa setelah terkompilasi.
static bool PageCrossSmcTest()
    {
    CR3000 A, B; static unsigned char rA[0x200000], rB[0x200000];
    const unsigned P = 0x80020000u;                                           // batas halaman
    for (int k = 0; k < 2; k++)
        {
        CR3000& c = k ? B : A; unsigned char* ram = k ? rB : rA;
        c.SetMemory(ram, bios); c.Reset(); c.SetBlockMode(k == 1, true); memset(ram, 0, 0x200000); c.s.cop0[12] = 0;
        const unsigned prog[] = {
            0x258C0001u,                       // P-16: addiu t4,t4,1
            0x298D0003u,                       // P-12: slti  t5,t4,3
            0x00000000u, 0x00000000u,          // P-8, P-4: nop
            0x25080001u,                       // P+0 : X: addiu t0,t0,1   (halaman ke-2, akan ditimpa)
            0x15A00002u,                       // P+4 : bne t5,zero,+2 (-> P+16)
            0x00000000u,                       // P+8 : nop (delay)
            0xACAA0000u,                       // P+12: sw t2,0(a1)   (a1 = P)
            0x0800800Cu | ((P - 16) >> 2 & 0x3FFFFFFu) & 0x03FFFFFFu,   // P+16: j P-16 (diisi di bawah)
            0x00000000u };
        for (int i = 0; i < 10; i++) c.Write32(P - 16 + i * 4, prog[i]);
        c.Write32(P + 16, (0x02u << 26) | (((P - 16) >> 2) & 0x03FFFFFFu));
        c.s.r[5] = P; c.s.r[10] = 0x25080064u; c.SetPc(P - 16); c.Run(120);
        }
    const bool same = memcmp(A.s.r, B.s.r, sizeof(A.s.r)) == 0 && A.s.pc == B.s.pc;
    const bool smc = A.s.r[8] >= 200;
    printf("%s: kode melintasi batas halaman lalu ditimpa (interpreter t0=%u, blok t0=%u)\n", (same && smc) ? "ok" : "GAGAL", A.s.r[8], B.s.r[8]);
    return same && smc;
    }

// Nilai batas aritmetika: semua pasangan dari himpunan nilai tepi, dibandingkan interpreter vs blok (+ nilai harapan kasus khusus DIV).
static bool EdgeArithTest()
    {
    static const unsigned edge[] = { 0u, 1u, 0xFFFFFFFFu, 0x7FFFFFFFu, 0x80000000u, 0x7FFF8000u, 0x80007FFFu, 0x0000FFFFu, 0xFFFF0000u, 2u, 0xFFFFFFFEu };
    const int ne = (int)(sizeof(edge) / sizeof(edge[0]));
    static unsigned char rA[0x200000], rB[0x200000]; bool ok = true; int cases = 0;
    const unsigned prog[] = {
        0x00000000u,                                 // nop: instruksi pertama tiap Run selalu lewat interpreter
        0x0109001Au, 0x00005012u, 0x00005810u,       // div t0,t1 ; mflo t2 ; mfhi t3
        0x0109001Bu, 0x00006012u, 0x00006810u,       // divu t0,t1 ; mflo t4 ; mfhi t5
        0x01090018u, 0x00007012u, 0x00007810u,       // mult t0,t1 ; mflo t6 ; mfhi t7
        0x01090019u, 0x0000C012u, 0x0000C810u,       // multu t0,t1 ; mflo t8 ; mfhi t9
        0x0109F020u, 0x0109E822u, 0x0109182Au, 0x0109202Bu,   // add s8... (add fp,t0,t1) ; sub sp?? (dipakai: hasil dibandingkan saja)
        0x21080001u, 0x2108FFFFu, 0x29097FFFu };     // addi t0,t0,1 ; addi t0,t0,-1 ; slti t1,t0,0x7FFF
    for (int x = 0; x < ne; x++) for (int y = 0; y < ne; y++)
        {
        CR3000 A, B;
        for (int k = 0; k < 2; k++)
            {
            CR3000& c = k ? B : A; unsigned char* ram = k ? rB : rA;
            c.SetMemory(ram, bios); c.Reset(); c.SetBlockMode(k == 1, true); memset(ram, 0, 0x200000); c.s.cop0[12] = 0;
            c.Write32(0x80000080u, 0x401A7000u); c.Write32(0x80000084u, 0x275A0004u); c.Write32(0x80000088u, 0x03400008u); c.Write32(0x8000008Cu, 0x42000010u);
            for (unsigned i = 0; i < sizeof(prog) / 4; i++) c.Write32(CODE + i * 4, prog[i]);
            c.s.r[8] = edge[x]; c.s.r[9] = edge[y]; c.SetPc(CODE); c.Run(200);          // anggaran cukup besar agar blok 64 instruksi dipakai
            }
        cases++;
        if (memcmp(A.s.r, B.s.r, sizeof(A.s.r)) || A.s.hi != B.s.hi || A.s.lo != B.s.lo || A.s.pc != B.s.pc || memcmp(A.s.cop0, B.s.cop0, sizeof(A.s.cop0)))
            { printf("GAGAL: aritmetika tepi x=%08X y=%08X berbeda\n", edge[x], edge[y]); ok = false; }
        if (edge[x] == 0x80000000u && edge[y] == 0xFFFFFFFFu && (A.s.r[10] != 0x80000000u || A.s.r[11] != 0u)) { printf("GAGAL: DIV INT_MIN/-1 harus lo=80000000 hi=0\n"); ok = false; }
        if (edge[y] == 0 && (edge[x] & 0x80000000u) == 0 && (A.s.r[10] != 0xFFFFFFFFu || A.s.r[11] != edge[x])) { printf("GAGAL: DIV x/0 (x>=0) harus lo=-1 hi=x\n"); ok = false; }
        if (edge[y] == 0 && (edge[x] & 0x80000000u) != 0 && (A.s.r[10] != 1u || A.s.r[11] != edge[x])) { printf("GAGAL: DIV x/0 (x<0) harus lo=1 hi=x\n"); ok = false; }
        }
    printf("%s: aritmetika nilai batas (%d pasangan x 18 operasi, interpreter vs blok)\n", ok ? "ok" : "GAGAL", cases);
    return ok;
    }

int main(int argc, char** argv)
    {
    const int programs = argc > 1 ? atoi(argv[1]) : 400;
    memset(bios, 0, sizeof(bios));
    int bad = (SmcTest() ? 0 : 1) + (PageCrossSmcTest() ? 0 : 1) + (EdgeArithTest() ? 0 : 1); long long total = 0, blocks = 0, binstr = 0, faults = 0, inval = 0, steps = 0, flushes = 0;
    for (int p = 0; p < programs; p++)
        {
        CR3000 A, B;
        const unsigned seed = 1000u + p * 7919u; gProfile = p % 3;
        Setup(A, ramA, seed, false); Setup(B, ramB, seed, true);
        unsigned done = 0, goal = 30000; const char* why = "";
        while (done < goal)
            {
            unsigned chunk = 1 + RR(300);                                    // ukuran potongan acak: uji batas blok
            if (RR(7) == 0) { A.RaiseIrq(0); B.RaiseIrq(0); A.s.imask = B.s.imask = 1; }       // interrupt eksternal sesekali (handler meng-ack)
            if (RR(4) == 0) B.SetBlockMode(RR(2) != 0, true);                   // ganti mode (interpreter <-> blok) di tengah jalan
            unsigned ra = A.Run(chunk), rb = B.Run(chunk);
            if (ra != chunk || rb != chunk) { printf("GAGAL: jumlah instruksi tidak tepat (A=%u B=%u minta=%u)\n", ra, rb, chunk); bad++; break; }
            done += chunk; total += chunk;
            if (!SameState(A, B, &why)) { printf("GAGAL: program %d (seed %u) beda di '%s' setelah %u instruksi\n", p, seed, why, done); bad++; break; }
            }
        blocks += B.iDbgBlocks; binstr += B.iDbgBlockInstr; faults += B.iDbgFault; inval += B.iDbgInval; steps += B.iDbgStepFallback; flushes += B.iDbgFlush;
        }
    printf("cakupan jalur cache blok: %lld blok dieksekusi (%lld instruksi lewat blok), %lld eksepsi di dalam blok, %lld invalidasi halaman (kode berubah), %lld langkah interpreter cadangan, %lld flush penuh\n", blocks, binstr, faults, inval, steps, flushes);
    printf("%s: %d program acak, %lld instruksi dibandingkan, %d tidak sama\n", bad ? "ADA YANG GAGAL" : "SEMUA UJI LULUS", programs, total, bad);
    return bad ? 1 : 0;
    }
