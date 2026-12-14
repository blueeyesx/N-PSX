// Uji unit interpreter R3000A di PC:  g++ -O2 -I../inc test_r3000.cpp ../src/R3000.cpp -o test_r3000 && ./test_r3000
#include <stdio.h>
#include <string.h>
#include "R3000.h"

static int fails = 0;
#define CHECK(cond, msg) do { if (!(cond)) { printf("GAGAL: %s (baris %d)\n", msg, __LINE__); fails++; } else printf("ok    : %s\n", msg); } while (0)

static unsigned char* ram; static unsigned char* bios;
static const unsigned BASE = 0x80010000u;

static unsigned I(unsigned op, unsigned rs, unsigned rt, unsigned imm) { return (op << 26) | (rs << 21) | (rt << 16) | (imm & 0xFFFF); }
static unsigned R(unsigned rs, unsigned rt, unsigned rd, unsigned sh, unsigned fn) { return (rs << 21) | (rt << 16) | (rd << 11) | (sh << 6) | fn; }
enum { zero = 0, t0 = 8, t1 = 9, t2 = 10, t3 = 11, a0 = 4, a1 = 5, v0 = 2, v1 = 3 };

static void Load(CR3000& c, const unsigned* code, int n)
    {
    memset(ram, 0, 0x200000);
    for (int i = 0; i < n; i++) c.Write32(BASE + i * 4, code[i]);
    c.Reset(); c.s.cop0[12] = 0; c.SetPc(BASE);      // SR=0: tanpa BEV, tanpa interrupt
    }

int main()
    {
    ram = new unsigned char[0x200000]; bios = new unsigned char[0x80000]; memset(bios, 0, 0x80000);
    CR3000 cpu; cpu.SetMemory(ram, bios);

    { // 1. loop jumlah 1..10 + delay slot branch
      unsigned code[] = {
        I(9, 0, t0, 0),            // addiu t0,zero,0
        I(9, 0, t1, 10),           // addiu t1,zero,10
        R(t0, t1, t0, 0, 0x21),    // loop: addu t0,t0,t1
        I(9, t1, t1, 0xFFFF),      // addiu t1,t1,-1
        I(5, t1, 0, 0xFFFD),       // bne t1,zero,loop  (-3)
        0,                         // nop (delay slot)
        };
      Load(cpu, code, 6); cpu.Run(2 + 10 * 4 + 1);
      CHECK(cpu.s.r[t0] == 55, "loop jumlah 1..10 = 55"); }

    { // 2. instruksi di delay slot tetap dieksekusi
      unsigned code[] = {
        I(4, 0, 0, 2),             // beq zero,zero,+2 (ke instruksi ke-4)
        I(9, t2, t2, 1),           // delay: t2++
        I(9, t2, t2, 100),         // dilewati
        I(9, t3, t3, 7),           // target: t3 += 7
        };
      Load(cpu, code, 4); cpu.Run(3);
      CHECK(cpu.s.r[t2] == 1 && cpu.s.r[t3] == 7, "delay slot dieksekusi, instruksi yang dilewati tidak"); }

    { // 3. load delay slot: instruksi berikutnya melihat nilai LAMA
      unsigned code[] = {
        I(0x23, a0, t0, 0),        // lw t0,0(a0)
        R(t0, 0, t1, 0, 0x21),     // addu t1,t0,zero  (melihat t0 lama)
        R(t0, 0, t2, 0, 0x21),     // addu t2,t0,zero  (melihat t0 baru)
        };
      Load(cpu, code, 3);
      cpu.Write32(0x80020000u, 42); cpu.s.r[a0] = 0x80020000u; cpu.s.r[t0] = 7;
      cpu.Run(3);
      CHECK(cpu.s.r[t1] == 7 && cpu.s.r[t2] == 42 && cpu.s.r[t0] == 42, "load delay slot (7 lalu 42)"); }

    { // 4. mult / div / div-by-zero
      unsigned code[] = {
        R(a0, a1, 0, 0, 0x18),     // mult a0,a1
        R(0, 0, v0, 0, 0x12),      // mflo v0
        R(0, 0, v1, 0, 0x10),      // mfhi v1
        R(a0, a1, 0, 0, 0x1A),     // div a0,a1
        R(0, 0, t0, 0, 0x12),      // mflo t0
        R(0, 0, t1, 0, 0x10),      // mfhi t1
        };
      Load(cpu, code, 6); cpu.s.r[a0] = (unsigned)-7; cpu.s.r[a1] = 3; cpu.Run(6);
      CHECK(cpu.s.r[v0] == (unsigned)-21 && cpu.s.r[v1] == 0xFFFFFFFFu, "mult -7*3 = -21 (hi=-1)");
      CHECK(cpu.s.r[t0] == (unsigned)-2 && cpu.s.r[t1] == (unsigned)-1, "div -7/3: lo=-2, hi=-1");
      Load(cpu, code, 6); cpu.s.r[a0] = 5; cpu.s.r[a1] = 0; cpu.Run(6);
      CHECK(cpu.s.r[t0] == 0xFFFFFFFFu && cpu.s.r[t1] == 5, "div 5/0: lo=-1, hi=5"); }

    { // 5. syscall -> handler di 0x80000080, EPC/CAUSE benar, RFE
      unsigned code[] = { I(9, 0, t0, 1), R(0, 0, 0, 0, 0x0C), I(9, 0, t0, 99) };  // addiu; syscall; (tidak tercapai)
      Load(cpu, code, 3);
      cpu.Write32(0x80000080u, I(9, 0, t2, 5));              // handler: t2 = 5
      cpu.s.cop0[12] = 0x1;                                  // IEc=1
      cpu.Run(3);
      CHECK(cpu.s.cop0[14] == BASE + 4, "EPC menunjuk instruksi syscall");
      CHECK(((cpu.s.cop0[13] >> 2) & 31) == 8, "CAUSE.ExcCode = 8 (syscall)");
      CHECK(cpu.s.r[t2] == 5 && cpu.s.r[t0] == 1, "handler berjalan, instruksi setelah syscall tidak");
      CHECK((cpu.s.cop0[12] & 0x3F) == 0x4, "SR: tumpukan mode ter-shift (IEc=0, IEp=1)"); }

    { // 6. syscall di delay slot -> BD=1, EPC = alamat branch
      unsigned code[] = { I(4, 0, 0, 5), R(0, 0, 0, 0, 0x0C) };  // beq zero,zero ; syscall(delay)
      Load(cpu, code, 2); cpu.Run(2);
      CHECK((cpu.s.cop0[13] & 0x80000000u) && cpu.s.cop0[14] == BASE, "eksepsi di delay slot: BD=1, EPC=branch"); }

    { // 7. LWL/LWR: baca word tak sejajar di offset 1
      unsigned code[] = { I(0x22, a0, t0, 4), I(0x26, a0, t0, 1) };  // lwl t0,4(a0) ; lwr t0,1(a0)
      Load(cpu, code, 2);
      unsigned char data[8] = { 0x11,0x22,0x33,0x44,0x55,0x66,0x77,0x88 };
      memcpy(ram + 0x20000, data, 8); cpu.s.r[a0] = 0x80020000u; cpu.Run(3);
      CHECK(cpu.s.r[t0] == 0x55443322u, "LWL+LWR membaca word tak sejajar = 0x55443322"); }

    { // 8. ADD overflow -> eksepsi 12, ADDU tidak
      unsigned code[] = { R(a0, a1, t0, 0, 0x20) };          // add t0,a0,a1
      Load(cpu, code, 1); cpu.s.r[a0] = 0x7FFFFFFFu; cpu.s.r[a1] = 1; cpu.Run(1);
      CHECK(((cpu.s.cop0[13] >> 2) & 31) == 12 && cpu.s.r[t0] == 0, "ADD overflow -> eksepsi Ov, register tidak berubah"); }

    { // 9. SRA, SLT/SLTU, LUI+ORI
      unsigned code[] = {
        I(0x0F, 0, t0, 0xDEAD), I(0x0D, t0, t0, 0xBEEF),     // lui; ori -> 0xDEADBEEF
        R(0, t0, t1, 4, 0x03),                                // sra t1,t0,4
        R(t0, 0, t2, 0, 0x2A),                                // slt t2,t0,zero (negatif)
        R(t0, 0, t3, 0, 0x2B),                                // sltu t3,t0,zero
        };
      Load(cpu, code, 5); cpu.Run(5);
      CHECK(cpu.s.r[t0] == 0xDEADBEEFu && cpu.s.r[t1] == 0xFDEADBEEu && cpu.s.r[t2] == 1 && cpu.s.r[t3] == 0, "LUI/ORI, SRA, SLT/SLTU"); }

    { // 10. cache terisolasi: penulisan diabaikan
      unsigned code[] = { I(0x2B, a0, a1, 0) };               // sw a1,0(a0)
      Load(cpu, code, 1); cpu.Write32(0x80020000u, 0x1234);
      cpu.s.cop0[12] = 0x10000; cpu.s.r[a0] = 0x80020000u; cpu.s.r[a1] = 0xFFFF; cpu.Run(1);
      CHECK(cpu.Read32(0x80020000u) == 0x1234, "SR.IsC=1: SW diabaikan"); }

    { // 11. interrupt: I_STAT & I_MASK -> eksepsi 0, EPC = instruksi berikutnya
      unsigned code[] = { I(9, 0, t0, 1), I(9, t0, t0, 1), I(9, t0, t0, 1) };
      Load(cpu, code, 3); cpu.Write32(0x80000080u, 0);
      cpu.s.cop0[12] = 0x0401;                                // IM2 + IEc
      cpu.s.imask = 1; cpu.RaiseIrq(0);                       // VBLANK
      cpu.Run(1);
      CHECK(((cpu.s.cop0[13] >> 2) & 31) == 0 && cpu.s.cop0[14] == BASE && cpu.s.pc == 0x80000080u, "interrupt VBLANK masuk ke vektor 0x80000080"); }

    { // 12. JAL menulis r31 = alamat setelah delay slot; JR kembali
      unsigned code[] = { (3u << 26) | ((BASE + 16) >> 2 & 0x03FFFFFFu), 0, I(9, 0, t1, 9), 0, I(9, 0, t0, 3), R(31, 0, 0, 0, 0x08), 0 };
      Load(cpu, code, 7); cpu.Run(5);
      CHECK(cpu.s.r[31] == BASE + 8 && cpu.s.r[t0] == 3, "JAL: r31 = PC+8, target berjalan"); }

    // kecepatan
    { unsigned code[] = { I(9, t1, t1, 1), I(5, 0, 0, 0xFFFE), 0 };   // loop tak hingga: addiu; bne zero? -> pakai beq
      code[1] = I(4, 0, 0, 0xFFFE);
      Load(cpu, code, 3); cpu.Run(100000);
      CHECK(cpu.s.r[t1] > 0, "loop panas berjalan (cek stabilitas)"); }

    printf("\n%s (%d gagal)\n", fails ? "ADA YANG GAGAL" : "SEMUA UJI LULUS", fails);
    return fails ? 1 : 0;
    }
