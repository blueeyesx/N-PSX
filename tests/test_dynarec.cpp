// Uji dynarec: program MIPS acak dijalankan (a) lewat cache blok biasa dan (b) lewat kode ARM hasil dynarec yang dieksekusi di emulator ARM.
// Seluruh keadaan CPU + RAM dibandingkan setelah setiap irisan.
//   g++ -O2 -I../inc test_dynarec.cpp ../src/R3000.cpp ../src/R3000Blocks.cpp ../src/R3000Dynarec.cpp ../src/Gte.cpp -o test_dynarec && ./test_dynarec [jumlah_program]
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "arm_emu.h"
#include "R3000Dynarec.h"

static unsigned char ramA[0x200000], ramB[0x200000], bios[0x80000];
static r_u32 gBuf[1 << 18];

struct TestMem : IArmMem
    {
    CR3000* cpu; unsigned char* ram; unsigned char stack[0x1000];
    r_u32 Rd(r_u32 a, int sz)
        {
        const unsigned char* p = 0;
        if (a >= 0x10000000u && a < 0x10200000u) p = ram + (a - 0x10000000u);
        else if (a >= 0x20000000u && a < 0x20000000u + sizeof(TR3000State)) p = (const unsigned char*)&cpu->s + (a - 0x20000000u);
        else if (a >= 0x30000000u && a < 0x30000000u + 512 * 4) return cpu->PageHasCode((a - 0x30000000u) / 4) ? 1u : 0u;      // iPageHead: hanya cek NULL / bukan
        else if (a >= 0x40000000u && a < 0x40000000u + sizeof(gBuf)) p = (const unsigned char*)gBuf + (a - 0x40000000u);
        else if (a >= 0x70000000u && a < 0x70001000u) p = stack + (a - 0x70000000u);
        else { printf("emulator: baca alamat liar %08x\n", a); exit(2); }
        r_u32 v = 0; memcpy(&v, p, sz); return v;
        }
    void Wr(r_u32 a, r_u32 v, int sz)
        {
        unsigned char* p = 0;
        if (a >= 0x10000000u && a < 0x10200000u) p = ram + (a - 0x10000000u);
        else if (a >= 0x20000000u && a < 0x20000000u + sizeof(TR3000State)) p = (unsigned char*)&cpu->s + (a - 0x20000000u);
        else if (a >= 0x70000000u && a < 0x70001000u) p = stack + (a - 0x70000000u);
        else { printf("emulator: tulis alamat liar %08x\n", a); exit(2); }
        memcpy(p, &v, sz);
        }
    r_u32 Helper(r_u32 addr, r_u32, r_u32 a1, r_u32 a2, r_u32 a3)
        {
        switch (addr)
            {
            case 0xF0000010u: return CR3000::HRead(cpu, a1, a2);
            case 0xF0000020u: return CR3000::HWrite(cpu, a1, a2, a3);
            case 0xF0000030u: CR3000::HFault(cpu, a1, a2, a3); return 0;
            case 0xF0000040u: CR3000::HDiv(cpu, a1, a2, a3); return 0;
            }
        printf("emulator: pembantu tak dikenal %08x\n", addr); exit(2);
        }
    };

static TestMem gMem;
static long gNativeRuns = 0;
static r_u32 NativeHook(const r_u32* code, CR3000* cpu)
    {
    ArmEmu emu(&gMem);
    emu.r[0] = 0x50000000u; emu.r[1] = 0x20000000u; emu.r[2] = 0x10000000u; emu.r[3] = 0x30000000u; emu.r[13] = 0x70001000u;
    const r_u32 ret = emu.Run(0x40000000u + (r_u32)((const unsigned char*)code - (const unsigned char*)gBuf));
    if (emu.bad) { printf("emulator ARM gagal\n"); exit(2); }
    (void)cpu; gNativeRuns++;
    return ret;
    }

// ---- pembangkit program MIPS acak ----
static unsigned R(unsigned op, unsigned rs, unsigned rt, unsigned rd, unsigned sh, unsigned fn) { return (op << 26) | (rs << 21) | (rt << 16) | (rd << 11) | (sh << 6) | fn; }
static unsigned I(unsigned op, unsigned rs, unsigned rt, unsigned imm) { return (op << 26) | (rs << 21) | (rt << 16) | (imm & 0xFFFF); }
static unsigned rnd(unsigned n) { return (unsigned)rand() % n; }
static unsigned DReg() { unsigned r = rnd(14); if (r >= 4 && r <= 7 && rnd(10)) r = 8 + rnd(6); return r ? r : 1 + rnd(3); }   // tujuan tulis: hindari r4..r7 (basis alamat)
static unsigned SReg() { return rnd(16) == 0 ? 0 : rnd(14); }
static unsigned BReg() { return 4 + rnd(4); }

static unsigned Gen(int i, int total)
    {
    const unsigned k = rnd(100);
    if (k < 8)  { static const unsigned f[] = { 0, 2, 3 }; return R(0, 0, SReg(), DReg(), rnd(32), f[rnd(3)]); }
    if (k < 14) { static const unsigned f[] = { 4, 6, 7 }; return R(0, SReg(), SReg(), DReg(), 0, f[rnd(3)]); }
    if (k < 32) { static const unsigned f[] = { 32, 33, 34, 35, 36, 37, 38, 39, 42, 43, 33, 35, 37 }; return R(0, SReg(), SReg(), DReg(), 0, f[rnd(13)]); }
    if (k < 44) { static const unsigned o[] = { 8, 9, 10, 11, 12, 13, 14, 9, 9, 13 }; unsigned imm = rnd(4) == 0 ? rnd(65536) : (rnd(2) ? rnd(256) : (unsigned)(0x10000 - rnd(64))); return I(o[rnd(10)], SReg(), DReg(), imm); }
    if (k < 48) return I(15, 0, DReg(), rnd(65536));
    if (k < 52) { static const unsigned f[] = { 16, 17, 18, 19, 24, 25, 26, 27 }; unsigned fn = f[rnd(8)]; if (fn == 16 || fn == 18) return R(0, 0, 0, DReg(), 0, fn); if (fn == 17 || fn == 19) return R(0, SReg(), 0, 0, 0, fn); return R(0, SReg(), SReg(), 0, 0, fn); }
    if (k < 70)                                                              // load / store
        {
        static const unsigned o[] = { 32, 33, 35, 36, 37, 40, 41, 43, 35, 43, 35 };
        const unsigned op = o[rnd(11)]; unsigned off = rnd(8) == 0 ? rnd(65536) : rnd(64) * 4 + (rnd(6) == 0 ? rnd(4) : 0);
        const bool store = op >= 40;
        return I(op, BReg(), store ? SReg() : DReg(), off);
        }
    if (k < 84 && i < total - 2)                                             // cabang + delay slot (diisi instruksi lain oleh pemanggil)
        {
        int off = (int)rnd(17) - 8; unsigned imm = (unsigned)off & 0xFFFF;
        switch (rnd(8))
            {
            case 0: return I(4, SReg(), SReg(), imm); case 1: return I(5, SReg(), SReg(), imm); case 2: return I(6, SReg(), 0, imm); case 3: return I(7, SReg(), 0, imm);
            case 4: return I(1, SReg(), rnd(2), imm); case 5: return I(1, SReg(), 16 + rnd(2), imm);
            case 6: return (2u << 26) | (((0x80010000u >> 2) + rnd(total)) & 0x3FFFFFF);
            default: return (3u << 26) | (((0x80010000u >> 2) + rnd(total)) & 0x3FFFFFF);
            }
        }
    if (k < 90 && i < total - 2) return rnd(2) ? R(0, SReg(), 0, 0, 0, 8) : R(0, SReg(), 0, DReg(), 0, 9);      // jr / jalr (sering lompat ke alamat liar -> ditangani interpreter)
    if (k < 93) return I(34 + 4 * rnd(2), BReg(), DReg(), rnd(32));          // lwl / lwr  (OP_FB -> blok tidak diterjemahkan)
    if (k < 95) return (0x10u << 26) | (12u << 11) | (DReg() << 16);        // mfc0 rt, SR
    return 0;                                                                // nop
    }

static void Put32(unsigned char* ram, unsigned addr, unsigned w) { memcpy(ram + (addr & 0x1FFFFF), &w, 4); }

static void Setup(CR3000& c, unsigned char* ram, unsigned seed, int total)
    {
    memset(ram, 0, 0x200000); srand(seed);
    for (int i = 0; i < 0x200000 / 4; i += 7) { unsigned v = (unsigned)rand() * 2654435761u; memcpy(ram + 0x100000 + (i & 0x3FFFF) * 4, &v, 4); }       // data acak
    // handler eksepsi di 0x80000080: k0 = EPC + 4 ; jr k0 ; rfe
    Put32(ram, 0x80, (0x10u << 26) | (0u << 21) | (26u << 16) | (14u << 11));          // mfc0 k0, EPC
    Put32(ram, 0x84, 0);
    Put32(ram, 0x88, I(9, 26, 26, 4));                                                  // addiu k0,k0,4
    Put32(ram, 0x8C, R(0, 26, 0, 0, 0, 8));                                             // jr k0
    Put32(ram, 0x90, (0x10u << 26) | (0x10u << 21) | 0x10);                             // rfe
    srand(seed ^ 0x5bd1e995u);
    for (int i = 0; i < total; i++)
        {
        unsigned w = Gen(i, total); Put32(ram, 0x80010000u + 4u * i, w);
        const unsigned op = w >> 26;
        const bool br = (op >= 1 && op <= 7 && op != 0) || (op == 0 && ((w & 0x3F) == 8 || (w & 0x3F) == 9));
        if (br && i + 1 < total) { i++; unsigned d; do d = Gen(i, total); while (((d >> 26) >= 1 && (d >> 26) <= 7) || ((d >> 26) == 0 && ((d & 0x3F) == 8 || (d & 0x3F) == 9))); Put32(ram, 0x80010000u + 4u * i, d); }
        }
    c.SetMemory(ram, bios); c.Reset(); c.s.cop0[12] = 0; c.SetBlockMode(true, false); c.iIdleSkip = false;
    c.s.r[4] = 0x80100000u + 4 * rnd(1000); c.s.r[5] = 0x80180000u; c.s.r[6] = 0x1F800010u + 4 * rnd(100); { const unsigned k7 = rnd(3); c.s.r[7] = k7 == 0 ? 0x80010100u : (k7 == 1 ? 0xA0150000u : 0xBF801070u); }
    for (int i = 8; i < 16; i++) c.s.r[i] = (unsigned)rand() * 2246822519u;
    c.s.r[1] = 0x7FFFFFF0u; c.s.r[2] = 0x80000000u; c.s.r[3] = 0xFFFFFFFFu;
    c.SetPc(0x80010000u);
    }

static bool SameState(CR3000& a, CR3000& b, const char* what)
    {
    bool ok = true;
    for (int i = 0; i < 32; i++) if (a.s.r[i] != b.s.r[i]) { printf("  %s: r%d %08x != %08x\n", what, i, a.s.r[i], b.s.r[i]); ok = false; }
    if (a.s.hi != b.s.hi || a.s.lo != b.s.lo) { printf("  %s: hi/lo\n", what); ok = false; }
    if (a.s.pc != b.s.pc || a.s.npc != b.s.npc) { printf("  %s: pc %08x/%08x != %08x/%08x\n", what, a.s.pc, a.s.npc, b.s.pc, b.s.npc); ok = false; }
    if (a.s.inDelay != b.s.inDelay || a.s.ldReg != b.s.ldReg || (a.s.ldReg && a.s.ldVal != b.s.ldVal)) { printf("  %s: delay/load state\n", what); ok = false; }
    for (int i = 0; i < 32; i++) if (a.s.cop0[i] != b.s.cop0[i]) { printf("  %s: cop0[%d] %08x != %08x\n", what, i, a.s.cop0[i], b.s.cop0[i]); ok = false; }
    if (memcmp(ramA, ramB, sizeof(ramA)) != 0) { printf("  %s: isi RAM berbeda\n", what); ok = false; }
    return ok;
    }


static void SelfModifyingCodeTest()
    {
    const unsigned code = 0x80010000u;
    CR3000 a, b;
    memset(ramA, 0, sizeof(ramA)); memset(ramB, 0, sizeof(ramB));
    // Blok aman untuk native: dua ALU, jump ke dirinya sendiri, delay slot NOP.
    Put32(ramA, code, I(9, 0, 8, 1)); Put32(ramB, code, I(9, 0, 8, 1));
    Put32(ramA, code + 4, I(9, 0, 9, 2)); Put32(ramB, code + 4, I(9, 0, 9, 2));
    Put32(ramA, code + 8, (2u << 26) | ((code >> 2) & 0x03FFFFFFu));
    Put32(ramB, code + 8, (2u << 26) | ((code >> 2) & 0x03FFFFFFu));
    Put32(ramA, code + 12, 0); Put32(ramB, code + 12, 0);
    a.SetMemory(ramA, bios); b.SetMemory(ramB, bios);
    a.Reset(); b.Reset(); a.s.cop0[12] = 0; b.s.cop0[12] = 0;
    a.SetBlockMode(true, false); b.SetBlockMode(true, false);
    memset(gBuf, 0, sizeof(gBuf));
    CDynarec dyn(gBuf, sizeof(gBuf) / 4, { 0xF0000010u, 0xF0000020u, 0xF0000030u, 0xF0000040u }, 0);
    gMem.cpu = &b; gMem.ram = ramB; b.iNativeHook = NativeHook; b.SetDynarec(&dyn);
    a.SetPc(code); b.SetPc(code);
    a.Run(32); b.Run(32);
    if (b.iDbgNativeBlocks == 0) { printf("GAGAL: SMC: blok native belum dieksekusi\\n"); exit(1); }
    // Ubah instruksi pertama setelah blok lama sudah masuk cache.
    a.Write32(code, I(9, 0, 8, 7)); b.Write32(code, I(9, 0, 8, 7));
    a.SetPc(code); b.SetPc(code);
    a.Run(8); b.Run(8);
    if (a.iDbgInval == 0 || b.iDbgInval == 0) { printf("GAGAL: SMC: halaman kode tidak dibatalkan\\n"); exit(1); }
    if (!SameState(a, b, "self-modifying code") || a.s.r[8] != 7 || b.s.r[8] != 7)
        { printf("GAGAL: SMC: instruksi baru tidak dijalankan\\n"); exit(1); }
    printf("LULUS: self-modifying code membatalkan blok lama dan menjalankan instruksi baru\\n");
    }


static void NativeIrqBoundaryTest()
    {
    const unsigned code = 0x80010000u;
    CR3000 a, b;
    memset(ramA, 0, sizeof(ramA)); memset(ramB, 0, sizeof(ramB));
    // Blok native ALU + jump lokal; handler meng-ack interrupt lalu kembali.
    const unsigned prog[] = {
        I(9, 8, 8, 1),                                      // addiu t0,t0,1
        (2u << 26) | ((code >> 2) & 0x03FFFFFFu),           // j code
        I(9, 9, 9, 1),                                      // delay: addiu t1,t1,1
        0
    };
    const unsigned handler[] = {
        0x401A7000u, 0x3C1B1F80u, 0xAF601070u,
        0x275A0004u, 0x03400008u, 0x42000010u
    };
    for (unsigned i = 0; i < sizeof(prog) / 4; i++)
        { Put32(ramA, code + i * 4, prog[i]); Put32(ramB, code + i * 4, prog[i]); }
    for (unsigned i = 0; i < sizeof(handler) / 4; i++)
        { Put32(ramA, 0x80000080u + i * 4, handler[i]); Put32(ramB, 0x80000080u + i * 4, handler[i]); }
    a.SetMemory(ramA, bios); b.SetMemory(ramB, bios);
    a.Reset(); b.Reset(); a.s.cop0[12] = b.s.cop0[12] = 0x401u;
    a.s.imask = b.s.imask = 1u;
    a.SetBlockMode(true, false); b.SetBlockMode(true, false);
    memset(gBuf, 0, sizeof(gBuf));
    CDynarec dyn(gBuf, sizeof(gBuf) / 4, { 0xF0000010u, 0xF0000020u, 0xF0000030u, 0xF0000040u }, 0);
    gMem.cpu = &b; gMem.ram = ramB; b.iNativeHook = NativeHook; b.SetDynarec(&dyn);
    a.SetPc(code); b.SetPc(code);
    a.Run(24); b.Run(24);
    if (b.iDbgNativeBlocks == 0) { printf("GAGAL: IRQ boundary: blok native belum dijalankan\\n"); exit(1); }
    a.RaiseIrq(0); b.RaiseIrq(0);
    a.Run(40); b.Run(40);
    if (!SameState(a, b, "native IRQ boundary"))
        { printf("GAGAL: IRQ boundary: state interpreter dan native berbeda\\n"); exit(1); }
    printf("LULUS: IRQ eksternal pada batas irisan menghentikan jalur native dengan state tetap setara\\n");
    }


static void CrossBlockBranchTest()
    {
    const unsigned code = 0x80010000u, target = code + 0x20;
    CR3000 a, b;
    memset(ramA, 0, sizeof(ramA)); memset(ramB, 0, sizeof(ramB));
    // Blok A: tulis r8, lompat ke blok B, lalu isi delay slot.
    Put32(ramA, code, I(9, 0, 8, 1)); Put32(ramB, code, I(9, 0, 8, 1));
    Put32(ramA, code + 4, (2u << 26) | ((target >> 2) & 0x03FFFFFFu));
    Put32(ramB, code + 4, (2u << 26) | ((target >> 2) & 0x03FFFFFFu));
    Put32(ramA, code + 8, I(9, 0, 9, 2)); Put32(ramB, code + 8, I(9, 0, 9, 2));
    // Blok B: tulis r10, naikkan r11, lalu kembali ke blok A.
    Put32(ramA, target, I(9, 0, 10, 3)); Put32(ramB, target, I(9, 0, 10, 3));
    Put32(ramA, target + 4, I(9, 11, 11, 1)); Put32(ramB, target + 4, I(9, 11, 11, 1));
    Put32(ramA, target + 8, (2u << 26) | ((code >> 2) & 0x03FFFFFFu));
    Put32(ramB, target + 8, (2u << 26) | ((code >> 2) & 0x03FFFFFFu));
    Put32(ramA, target + 12, 0); Put32(ramB, target + 12, 0);
    a.SetMemory(ramA, bios); b.SetMemory(ramB, bios);
    a.Reset(); b.Reset(); a.s.cop0[12] = 0; b.s.cop0[12] = 0;
    a.SetBlockMode(true, false); b.SetBlockMode(true, false);
    memset(gBuf, 0, sizeof(gBuf));
    CDynarec dyn(gBuf, sizeof(gBuf) / 4, { 0xF0000010u, 0xF0000020u, 0xF0000030u, 0xF0000040u }, 0);
    gMem.cpu = &b; gMem.ram = ramB; b.iNativeHook = NativeHook; b.SetDynarec(&dyn);
    a.SetPc(code); b.SetPc(code);
    for (int i = 0; i < 8; i++)
        {
        a.Run(64); b.Run(64);
        if (!SameState(a, b, "cross-block branch")) { printf("GAGAL: hasil antarblok berbeda\\n"); exit(1); }
        }
    if (dyn.iCompiled < 2 || b.iDbgNativeBlocks < 4 || b.iDbgLinkHits == 0 || b.s.r[8] == 0 || b.s.r[9] == 0 || b.s.r[10] != 3 || b.s.r[11] == 0)
        { printf("GAGAL: cabang tidak mengeksekusi kedua blok native\\n"); exit(1); }
    printf("LULUS: branch antarblok dan delay slot setara pada Dynarec dan Block Cache\\n");
    }


static void NativeRegisterJumpTest(bool link)
    {
    const unsigned code = 0x80010000u, target = code + 0x40;
    CR3000 a, b;
    memset(ramA, 0, sizeof(ramA)); memset(ramB, 0, sizeof(ramB));
    // Entry: JR/JALR ke target; delay slot menaikkan r9.
    const unsigned jump = R(0, 8, 0, link ? 12 : 0, 0, link ? 9 : 8);
    const unsigned entry[] = { jump, I(9, 9, 9, 1), 0, 0 };
    // Target: naikkan r10, lalu kembali ke entry melalui J + delay slot.
    const unsigned body[] = {
        I(9, 10, 10, 1),
        (2u << 26) | ((code >> 2) & 0x03FFFFFFu),
        I(9, 11, 11, 1),
        0
    };
    for (unsigned i = 0; i < 4; i++)
        { Put32(ramA, code + i * 4, entry[i]); Put32(ramB, code + i * 4, entry[i]); }
    for (unsigned i = 0; i < 4; i++)
        { Put32(ramA, target + i * 4, body[i]); Put32(ramB, target + i * 4, body[i]); }
    a.SetMemory(ramA, bios); b.SetMemory(ramB, bios);
    a.Reset(); b.Reset(); a.s.cop0[12] = 0; b.s.cop0[12] = 0;
    a.SetBlockMode(true, false); b.SetBlockMode(true, false);
    memset(gBuf, 0, sizeof(gBuf));
    CDynarec dyn(gBuf, sizeof(gBuf) / 4, { 0xF0000010u, 0xF0000020u, 0xF0000030u, 0xF0000040u }, 0);
    gMem.cpu = &b; gMem.ram = ramB; b.iNativeHook = NativeHook; b.SetDynarec(&dyn);
    a.s.r[8] = b.s.r[8] = target;
    a.SetPc(code); b.SetPc(code);
    for (int i = 0; i < 12; i++)
        {
        a.Run(48); b.Run(48);
        if (!SameState(a, b, link ? "native JALR" : "native JR"))
            { printf("GAGAL: state JR/JALR berbeda\\n"); exit(1); }
        }
    if (dyn.iCompiled < 2 || b.iDbgNativeBlocks < 4 || b.s.r[9] == 0 || b.s.r[10] == 0 || b.s.r[11] == 0)
        { printf("GAGAL: JR/JALR tidak mengeksekusi dua blok native\\n"); exit(1); }
    if (link && b.s.r[12] != code + 8)
        { printf("GAGAL: JALR link register salah: %08x\\n", b.s.r[12]); exit(1); }
    printf("LULUS: native %s, target dinamis dan delay slot setara dengan interpreter\\n", link ? "JALR" : "JR");
    }


int main(int argc, char** argv)
    {
    const int programs = argc > 1 ? atoi(argv[1]) : 300;
    SelfModifyingCodeTest();
    NativeIrqBoundaryTest();
    CrossBlockBranchTest();
    NativeRegisterJumpTest(false);
    NativeRegisterJumpTest(true);
    CDynarec::THelpers h = { 0xF0000010u, 0xF0000020u, 0xF0000030u, 0xF0000040u };
    int bad = 0; long totalInstr = 0, nativeInstr = 0, nativeBlocks = 0, compiled = 0;
    for (int p = 0; p < programs; p++)
        {
        CR3000 a, b; const int total = 40 + rnd(160);
        const unsigned seed = 1000u + (unsigned)p;
        Setup(a, ramA, seed, total); Setup(b, ramB, seed, total);
        memset(gBuf, 0, sizeof(gBuf));
        CDynarec dyn(gBuf, sizeof(gBuf) / 4, h, 0);
        gMem.cpu = &b; gMem.ram = ramB;
        b.iNativeHook = NativeHook; b.SetDynarec(&dyn);
        bool ok = true;
        srand(seed * 77u + 5);
        for (int slice = 0; slice < 60 && ok; slice++)
            {
            const unsigned n = 20 + rnd(300);
            a.Run(n); b.Run(n);
            char w[64]; sprintf(w, "program %d irisan %d", p, slice);
            if (!SameState(a, b, w)) ok = false;
            }
        if (!ok) { bad++; if (bad >= 5) break; }
        totalInstr += (long)a.iInstrTotal; nativeInstr += (long)b.iDbgNativeInstr; nativeBlocks += (long)b.iDbgNativeBlocks; compiled += (long)dyn.iCompiled;
        }
    printf("blok native dikompilasi: %ld, dieksekusi: %ld kali, instruksi lewat native: %ld dari %ld (%d%%)\n", compiled, nativeBlocks, nativeInstr, totalInstr, totalInstr ? (int)(nativeInstr * 100 / totalInstr) : 0);
    if (bad) { printf("%d PROGRAM BERBEDA\n", bad); return 1; }
    printf("SEMUA UJI LULUS: %d program acak, native == cache blok\n", programs);
    return 0;
    }
