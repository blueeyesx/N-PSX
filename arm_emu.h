// Emulator ARM (subset ARMv5T) KECIL, hanya untuk menguji keluaran dynarec di PC (tidak dipakai di perangkat).
// Mendekode dari bit instruksi (bukan dari pemancar), jadi salah-enkode di pemancar akan ketahuan.
#ifndef ARM_EMU_H
#define ARM_EMU_H
#include <stdio.h>
#include <stdlib.h>
#include "R3000.h"

struct IArmMem
    {
    virtual r_u32 Rd(r_u32 a, int size) = 0;                       // size 1/2/4
    virtual void  Wr(r_u32 a, r_u32 v, int size) = 0;
    virtual r_u32 Helper(r_u32 addr, r_u32 a0, r_u32 a1, r_u32 a2, r_u32 a3) = 0;   // alamat >= 0xF0000000
    };

struct ArmEmu
    {
    r_u32 r[16]; bool N, Z, C, V; IArmMem* mem; bool bad; long steps;
    ArmEmu(IArmMem* m) : mem(m), bad(false), steps(0) { for (int i = 0; i < 16; i++) r[i] = 0; N = Z = C = V = false; }

    bool Cond(r_u32 c) const
        {
        switch (c)
            {
            case 0: return Z; case 1: return !Z; case 2: return C; case 3: return !C; case 4: return N; case 5: return !N; case 6: return V; case 7: return !V;
            case 8: return C && !Z; case 9: return !C || Z; case 10: return N == V; case 11: return N != V; case 12: return !Z && (N == V); case 13: return Z || (N != V);
            default: return true;
            }
        }
    r_u32 Reg(int n, r_u32 pc) const { return n == 15 ? pc + 8 : r[n]; }
    static r_u32 Shift(r_u32 v, int type, r_u32 amt, bool immForm, bool& carry, bool carryIn)
        {
        carry = carryIn;
        if (immForm)
            {
            if (type == 0) { if (amt == 0) return v; carry = (v >> (32 - amt)) & 1; return v << amt; }
            if (type == 1) { if (amt == 0) amt = 32; carry = (v >> (amt - 1)) & 1; return amt == 32 ? 0 : v >> amt; }
            if (type == 2) { if (amt == 0) amt = 32; carry = (v >> (amt - 1)) & 1; return amt >= 32 ? (r_u32)((r_s32)v >> 31) : (r_u32)((r_s32)v >> amt); }
            return (v >> amt) | (v << (32 - amt));
            }
        amt &= 0xFF;
        if (amt == 0) return v;
        if (type == 0) return amt >= 32 ? 0 : v << amt;
        if (type == 1) return amt >= 32 ? 0 : v >> amt;
        if (type == 2) return amt >= 32 ? (r_u32)((r_s32)v >> 31) : (r_u32)((r_s32)v >> amt);
        amt &= 31; return amt ? (v >> amt) | (v << (32 - amt)) : v;
        }

    // jalankan sampai kembali ke alamat pengaman 0xDEAD0000; mengembalikan r0
    r_u32 Run(r_u32 entry, long maxSteps = 200000)
        {
        r[14] = 0xDEAD0000u; r[15] = entry;
        while (r[15] != 0xDEAD0000u)
            {
            if (++steps > maxSteps) { printf("emulator: terlalu banyak langkah\n"); bad = true; return 0; }
            Step(); if (bad) return 0;
            }
        return r[0];
        }

    void Step()
        {
        const r_u32 pc = r[15]; const r_u32 w = mem->Rd(pc, 4);
        if ((pc & 3) != 0) { printf("emulator: pc tidak sejajar %08x\n", pc); bad = true; return; }
        r[15] = pc + 4;
        if (!Cond(w >> 28)) return;
        const r_u32 b27 = (w >> 25) & 7;
        if ((w & 0x0FFFFFF0u) == 0x012FFF10u) { r[15] = r[w & 15] & ~1u; return; }                                // BX
        if ((w & 0x0FFFFFF0u) == 0x012FFF30u)                                                                      // BLX reg
            {
            const r_u32 t = r[w & 15];
            if (t >= 0xF0000000u) { r[0] = mem->Helper(t, r[0], r[1], r[2], r[3]); return; }                      // fungsi pembantu host
            r[14] = pc + 4; r[15] = t & ~1u; return;
            }
        if (b27 == 0 && (w & 0x0F8000F0u) == 0x00800090u)                                                          // UMULL / SMULL
            {
            const r_u32 rm = r[w & 15], rs = r[(w >> 8) & 15]; unsigned long long p;
            if (w & (1u << 22)) p = (unsigned long long)((long long)(r_s32)rm * (long long)(r_s32)rs); else p = (unsigned long long)rm * rs;
            r[(w >> 12) & 15] = (r_u32)p; r[(w >> 16) & 15] = (r_u32)(p >> 32); return;
            }
        if (b27 == 0 && (w & 0x90) == 0x90 && (w & 0x60) != 0)                                                     // LDRH/STRH/LDRSB/LDRSH
            {
            const bool L = (w >> 20) & 1, U = (w >> 23) & 1, P = (w >> 24) & 1, I = (w >> 22) & 1, Wb = (w >> 21) & 1;
            const r_u32 off = I ? (((w >> 4) & 0xF0) | (w & 15)) : r[w & 15];
            const r_u32 base = Reg((w >> 16) & 15, pc); const r_u32 a = P ? (U ? base + off : base - off) : base;
            if (!P || Wb) { printf("emulator: mode indeks tak didukung\n"); bad = true; return; }
            const int sh = (w >> 5) & 3; const int rd = (w >> 12) & 15;
            if (L) { r_u32 v;
                if (sh == 1) v = mem->Rd(a, 2); else if (sh == 2) v = (r_u32)(r_s32)(signed char)mem->Rd(a, 1); else v = (r_u32)(r_s32)(short)mem->Rd(a, 2);
                r[rd] = v; }
            else mem->Wr(a, r[rd], 2);
            return;
            }
        if (b27 == 0 || b27 == 1)                                                                                  // data processing
            {
            const int op = (w >> 21) & 15; const bool S = (w >> 20) & 1; const int rn = (w >> 16) & 15, rd = (w >> 12) & 15;
            bool sc = C; r_u32 op2;
            if (b27 == 1) { const r_u32 rot = ((w >> 8) & 15) * 2, imm = w & 255; op2 = rot ? (imm >> rot) | (imm << (32 - rot)) : imm; if (rot) sc = op2 >> 31; }
            else if (w & 0x10) op2 = Shift(Reg(w & 15, pc), (w >> 5) & 3, r[(w >> 8) & 15], false, sc, C);
            else op2 = Shift(Reg(w & 15, pc), (w >> 5) & 3, (w >> 7) & 31, true, sc, C);
            const r_u32 a = Reg(rn, pc); r_u32 res = 0; bool wr = true, arith = false, sub = false;
            switch (op)
                {
                case 0: res = a & op2; break; case 1: res = a ^ op2; break;
                case 2: res = a - op2; arith = sub = true; break; case 3: res = op2 - a; arith = sub = true; break;
                case 4: res = a + op2; arith = true; break;
                case 8: res = a & op2; wr = false; break; case 9: res = a ^ op2; wr = false; break;
                case 10: res = a - op2; arith = sub = true; wr = false; break; case 11: res = a + op2; arith = true; wr = false; break;
                case 12: res = a | op2; break; case 13: res = op2; break; case 14: res = a & ~op2; break; case 15: res = ~op2; break;
                default: printf("emulator: opcode DP %d tak didukung\n", op); bad = true; return;
                }
            if (S)
                {
                N = res >> 31; Z = res == 0;
                if (arith)
                    {
                    r_u32 x = (op == 3) ? op2 : a, y = (op == 3) ? a : op2;
                    if (sub) { C = x >= y; V = (((x ^ y) & (x ^ res)) >> 31) != 0; }
                    else { C = res < x; V = ((~(x ^ y) & (x ^ res)) >> 31) != 0; }
                    }
                else C = sc;
                }
            if (wr) { if (rd == 15) r[15] = res; else r[rd] = res; }
            return;
            }
        if (b27 == 2 || b27 == 3)                                                                                  // LDR/STR/LDRB/STRB
            {
            const bool I = (w >> 25) & 1, P = (w >> 24) & 1, U = (w >> 23) & 1, B = (w >> 22) & 1, Wb = (w >> 21) & 1, L = (w >> 20) & 1;
            if (!P || Wb) { printf("emulator: mode indeks tak didukung\n"); bad = true; return; }
            r_u32 off; if (!I) off = w & 0xFFF; else { bool c; off = Shift(r[w & 15], (w >> 5) & 3, (w >> 7) & 31, true, c, C); }
            const r_u32 base = Reg((w >> 16) & 15, pc); const r_u32 a = U ? base + off : base - off; const int rd = (w >> 12) & 15;
            if (L) r[rd] = mem->Rd(a, B ? 1 : 4); else mem->Wr(a, r[rd], B ? 1 : 4);
            return;
            }
        if (b27 == 4)                                                                                              // LDM/STM
            {
            const bool P = (w >> 24) & 1, U = (w >> 23) & 1, Wb = (w >> 21) & 1, L = (w >> 20) & 1; const int rn = (w >> 16) & 15;
            int cnt = 0; for (int i = 0; i < 16; i++) if (w & (1u << i)) cnt++;
            r_u32 a = r[rn]; r_u32 start = U ? (P ? a + 4 : a) : (P ? a - 4 * cnt : a - 4 * cnt + 4); r_u32 p = start;
            for (int i = 0; i < 16; i++) if (w & (1u << i)) { if (L) r[i] = mem->Rd(p, 4); else mem->Wr(p, r[i], 4); p += 4; }
            if (Wb) r[rn] = U ? a + 4 * cnt : a - 4 * cnt;
            return;
            }
        if (b27 == 5)                                                                                              // B / BL
            {
            r_s32 off = (r_s32)(w << 8) >> 6; if ((w >> 24) & 1) r[14] = pc + 4;
            r[15] = pc + 8 + (r_u32)off; return;
            }
        printf("emulator: instruksi tak dikenal %08x @%08x\n", w, pc); bad = true;
        }
    };
#endif
