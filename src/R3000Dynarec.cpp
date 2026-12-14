// Dynarec MIPS -> ARM. Lihat R3000Dynarec.h. Tiap instruksi MIPS -> urutan ARM "template" (register MIPS tetap di memori TR3000State, tanpa alokasi register).
// Register ARM:  r0-r3,r12 = sementara;  r4 = &state;  r5 = basis RAM;  r6 = CR3000*;  r7 = iPageHead;  r8 = nilai load tertunda;  r9 = alamat berikut (cabang)
#include "R3000Dynarec.h"
#include "R3000Ops.h"
#include <stddef.h>

enum { AL = 14, NE = 1, EQ = 0, VS = 6, CC = 3, LT = 11, GE = 10, GT = 12, LE = 13 };
enum { A_AND = 0, A_EOR = 1, A_SUB = 2, A_RSB = 3, A_ADD = 4, A_TST = 8, A_CMP = 10, A_CMN = 11, A_ORR = 12, A_MOV = 13, A_BIC = 14, A_MVN = 15 };
enum { LSL = 0, LSR = 1, ASR = 2 };
static const int rS = 4, rM = 5, rC = 6, rP = 7, rL = 8, rB = 9;

static const int kOffHi = (int)offsetof(TR3000State, hi), kOffLo = (int)offsetof(TR3000State, lo);
static const int kOffPc = (int)offsetof(TR3000State, pc), kOffNpc = (int)offsetof(TR3000State, npc);
static const int kOffCop8 = (int)offsetof(TR3000State, cop0) + 8 * 4, kOffCop12 = (int)offsetof(TR3000State, cop0) + 12 * 4;
static const int kOffLdReg = (int)offsetof(TR3000State, ldReg), kOffLdVal = (int)offsetof(TR3000State, ldVal), kOffInDelay = (int)offsetof(TR3000State, inDelay);

static bool EncImm(r_u32 v, r_u32& enc)
    {
    for (int rot = 0; rot < 16; rot++)
        {
        const r_u32 r = rot ? ((v << (2 * rot)) | (v >> (32 - 2 * rot))) : v;
        if (r < 256) { enc = ((r_u32)rot << 8) | r; return true; }
        }
    return false;
    }

CDynarec::CDynarec(r_u32* aBuf, r_u32 aWords, const THelpers& aH, void (*aFlush)(const r_u32*, const r_u32*))
    : iFull(false), iCompiled(0), iWordsEmitted(0), iBuf(aBuf), iWords(aWords), iUsed(0), iH(aH), iFlush(aFlush), iP(0), iEnd(0), iOver(false), iNStub(0), iCache0(-1), iCache1(-1), iCache2(-1), iBase(0) {}

bool CDynarec::Supported(const CR3000::TOp* ops, int n)
    {
    for (int i = 0; i < n; i++) if (ops[i].id == OP_FB) return false;
    return n > 0;
    }

// Cache dua register MIPS yang paling sering dipakai hanya untuk blok tanpa
// helper/exception/memori. Dengan demikian r10-r11 dapat dipakai sepanjang
// blok dan seluruh state tetap konsisten saat blok kembali ke dispatcher.
static bool CacheSafe(const CR3000::TOp* ops, int n)
    {
    for (int i = 0; i < n; i++)
        {
        switch (ops[i].id)
            {
            case OP_SLL: case OP_SRL: case OP_SRA:
            case OP_SLLV: case OP_SRLV: case OP_SRAV:
            case OP_MFHI: case OP_MTHI: case OP_MFLO: case OP_MTLO:
            case OP_MULT: case OP_MULTU:
            case OP_ADDU: case OP_SUBU: case OP_AND: case OP_OR:
            case OP_XOR: case OP_NOR: case OP_SLT: case OP_SLTU:
            case OP_ADDIU: case OP_SLTI: case OP_SLTIU:
            case OP_ANDI: case OP_ORI: case OP_XORI: case OP_LUI:
            case OP_BEQ: case OP_BNE: case OP_BLEZ: case OP_BGTZ:
            case OP_REGIMM: case OP_J: case OP_JAL: case OP_JR: case OP_JALR:
                break;
            default:
                return false;
            }
        }
    return n >= 3;
    }

// ---- pemancar dasar ----
void CDynarec::MovC(int rd, r_u32 v, int cond)
    {
    r_u32 enc;
    if (EncImm(v, enc)) E((r_u32)cond << 28 | 0x03A00000u | (r_u32)rd << 12 | enc);
    else if (EncImm(~v, enc)) E((r_u32)cond << 28 | 0x03E00000u | (r_u32)rd << 12 | enc);
    else { E((r_u32)cond << 28 | 0x059F0000u | (r_u32)rd << 12); E(0xEA000000u); E(v); }      // ldr rd,[pc] ; b +0 ; .word v
    }

void CDynarec::DPR(int op, int rd, int rn, int rm, int type, int sh, int cond, int s)
    { E((r_u32)cond << 28 | (r_u32)op << 21 | (r_u32)s << 20 | (r_u32)rn << 16 | (r_u32)rd << 12 | (r_u32)(sh & 31) << 7 | (r_u32)type << 5 | (r_u32)rm); }

void CDynarec::DPRS(int op, int rd, int rn, int rm, int type, int rs)
    { E(14u << 28 | (r_u32)op << 21 | (r_u32)rn << 16 | (r_u32)rd << 12 | (r_u32)rs << 8 | (r_u32)type << 5 | 1u << 4 | (r_u32)rm); }

void CDynarec::DPI(int op, int rd, int rn, r_u32 v, int cond, int s)
    {
    r_u32 enc;
    if (EncImm(v, enc)) { E((r_u32)cond << 28 | 1u << 25 | (r_u32)op << 21 | (r_u32)s << 20 | (r_u32)rn << 16 | (r_u32)rd << 12 | enc); return; }
    if (!s)
        {
        if (op == A_ADD && EncImm(0u - v, enc)) { E((r_u32)cond << 28 | 1u << 25 | (r_u32)A_SUB << 21 | (r_u32)rn << 16 | (r_u32)rd << 12 | enc); return; }
        if (op == A_SUB && EncImm(0u - v, enc)) { E((r_u32)cond << 28 | 1u << 25 | (r_u32)A_ADD << 21 | (r_u32)rn << 16 | (r_u32)rd << 12 | enc); return; }
        if (op == A_AND && EncImm(~v, enc)) { E((r_u32)cond << 28 | 1u << 25 | (r_u32)A_BIC << 21 | (r_u32)rn << 16 | (r_u32)rd << 12 | enc); return; }
        }
    const int tmp = iCache2 > 0 ? 3 : 12;                       // r12 menjadi cache ketiga pada blok ALU murni
    MovC(tmp, v);
    DPR(op, rd, rn, tmp, LSL, 0, cond, s);
    }

int CDynarec::Br(int cond) { const int at = Pos(); E((r_u32)cond << 28 | 0x0A000000u); return at; }
void CDynarec::Patch(int at, int to)
    {
    if (at < 0 || iBase + at >= iEnd) return;
    const r_u32 off = (r_u32)(to - (at + 2)) & 0x00FFFFFFu;
    iBase[at] = (iBase[at] & 0xFF000000u) | off;
    }
void CDynarec::Call(r_u32 addr) { MovC(12, addr); E(0xE12FFF3Cu); }                  // blx r12

void CDynarec::LdR(int rd, int n)
    {
    if (n == 0) MovC(rd, 0);
    else if (n == iCache0) DPR(A_MOV, rd, 0, 10, LSL, 0);
    else if (n == iCache1) DPR(A_MOV, rd, 0, 11, LSL, 0);
    else if (n == iCache2) DPR(A_MOV, rd, 0, 12, LSL, 0);
    else E(0xE5900000u | (r_u32)rS << 16 | (r_u32)rd << 12 | (r_u32)(4 * n));
    }
void CDynarec::StR(int rs, int n)
    {
    if (n == 0) return;
    if (n == iCache0) DPR(A_MOV, 10, 0, rs, LSL, 0);
    else if (n == iCache1) DPR(A_MOV, 11, 0, rs, LSL, 0);
    else if (n == iCache2) DPR(A_MOV, 12, 0, rs, LSL, 0);
    else E(0xE5800000u | (r_u32)rS << 16 | (r_u32)rs << 12 | (r_u32)(4 * n));
    }
static inline r_u32 LdS(int rd, int off) { return 0xE5900000u | (r_u32)rS << 16 | (r_u32)rd << 12 | (r_u32)off; }
static inline r_u32 StS(int rs, int off) { return 0xE5800000u | (r_u32)rS << 16 | (r_u32)rs << 12 | (r_u32)off; }

void CDynarec::Stub(int cond, int kind, int idx, int code, bool addr, int pend, bool delay, r_u32 pc)
    {
    if (iNStub >= 256) { iOver = true; return; }
    TStub& t = iStubs[iNStub++];
    t.cond = cond; t.kind = kind; t.idx = idx; t.code = code; t.addr = addr; t.pend = pend; t.delay = delay; t.pc = pc; t.at = Br(cond);
    }

// ---- kompilasi satu blok ----
const r_u32* CDynarec::Compile(const CR3000::TBlock* b, const CR3000::TOp* ops, int n)
    {
    iCache0 = -1; iCache1 = -1; iCache2 = -1;
    if (!Supported(ops, n)) return 0;
    if (iUsed + (r_u32)n * 64u + 512u > iWords) { iFull = true; return 0; }

    // Pilih tiga register yang paling sering dipakai. Cache hanya diaktifkan
    // pada blok ALU/branch murni tanpa helper, agar r10-r12 aman sepanjang blok.
    if (CacheSafe(ops, n))
        {
        int uses[32]; for (int k = 0; k < 32; k++) uses[k] = 0;
        for (int k = 0; k < n; k++)
            {
            const CR3000::TOp& o = ops[k];
            switch (o.id)
                {
                case OP_SLL: case OP_SRL: case OP_SRA:
                    if (o.rt) uses[o.rt]++; if (o.rd) uses[o.rd]++; break;
                case OP_SLLV: case OP_SRLV: case OP_SRAV:
                case OP_ADDU: case OP_SUBU: case OP_AND: case OP_OR:
                case OP_XOR: case OP_NOR: case OP_SLT: case OP_SLTU:
                    if (o.rs) uses[o.rs]++; if (o.rt) uses[o.rt]++; if (o.rd) uses[o.rd]++; break;
                case OP_MFHI: case OP_MFLO:
                    if (o.rd) uses[o.rd]++; break;
                case OP_MTHI: case OP_MTLO:
                    if (o.rs) uses[o.rs]++; break;
                case OP_MULT: case OP_MULTU:
                    if (o.rs) uses[o.rs]++; if (o.rt) uses[o.rt]++; break;
                case OP_ADDIU: case OP_SLTI: case OP_SLTIU:
                case OP_ANDI: case OP_ORI: case OP_XORI:
                    if (o.rs) uses[o.rs]++; if (o.rt) uses[o.rt]++; break;
                case OP_LUI:
                    if (o.rt) uses[o.rt]++; break;
                case OP_LB: case OP_LBU: case OP_LH: case OP_LHU: case OP_LW:
                    if (o.rs) uses[o.rs]++; if (o.rt) uses[o.rt]++; break;
                case OP_SB: case OP_SH: case OP_SW:
                    if (o.rs) uses[o.rs]++; if (o.rt) uses[o.rt]++; break;
                case OP_BEQ: case OP_BNE:
                    if (o.rs) uses[o.rs]++; if (o.rt) uses[o.rt]++; break;
                case OP_BLEZ: case OP_BGTZ: case OP_JR:
                    if (o.rs) uses[o.rs]++; break;
                case OP_REGIMM:
                    if (o.rs) uses[o.rs]++; if (o.rt & 0x10) uses[31]++; break;
                case OP_JAL:
                    uses[31]++; break;
                case OP_JALR:
                    if (o.rs) uses[o.rs]++; if (o.rd) uses[o.rd]++; break;
                default:
                    break;
                }
            }
        int best[3] = { -1, -1, -1 };
        for (int k = 1; k < 32; k++)
            {
            if (best[0] < 0 || uses[k] > uses[best[0]]) { best[2] = best[1]; best[1] = best[0]; best[0] = k; }
            else if (best[1] < 0 || uses[k] > uses[best[1]]) { best[2] = best[1]; best[1] = k; }
            else if (best[2] < 0 || uses[k] > uses[best[2]]) best[2] = k;
            }
        if (best[0] >= 0 && uses[best[0]] >= 3) iCache0 = best[0];
        if (best[1] >= 0 && uses[best[1]] >= 3) iCache1 = best[1];
        if (best[2] >= 0 && uses[best[2]] >= 3) iCache2 = best[2];
        }

    iBase = iBuf + iUsed; iP = iBase; iEnd = iBuf + iWords; iOver = false; iNStub = 0;
    const bool hasBr = b->hasBranch != 0;
    const r_u32 pc0 = b->pc;
    // prolog: simpan r4-r12, lr (10 register = 40 byte: tumpukan tetap sejajar 8); argumen: r0 = cpu, r1 = state, r2 = RAM, r3 = iPageHead
    E(0xE92D5FF0u);
    DPR(A_MOV, rC, 0, 0, LSL, 0); DPR(A_MOV, rS, 0, 1, LSL, 0); DPR(A_MOV, rM, 0, 2, LSL, 0); DPR(A_MOV, rP, 0, 3, LSL, 0);
    if (iCache0 > 0) E(LdS(10, (int)offsetof(TR3000State, r) + 4 * iCache0));
    if (iCache1 > 0) E(LdS(11, (int)offsetof(TR3000State, r) + 4 * iCache1));
    if (iCache2 > 0) E(LdS(12, (int)offsetof(TR3000State, r) + 4 * iCache2));
    int pend = 0;                                                           // reg MIPS yang tujuan load tertunda dari instruksi sebelumnya (nilainya di r8)
    for (int i = 0; i < n && !iOver; i++)
        {
        const CR3000::TOp& o = ops[i];
        const r_u32 pc = pc0 + 4u * (r_u32)i;
        const bool delay = hasBr && i == n - 1;
        const int rs = o.rs, rt = o.rt, rd = o.rd;
        int dst = 0, ld = 0;                                                // dst: reg ditulis lewat WRG (membatalkan load tertunda); ld: tujuan load baru (nilai di r2)
        #define WR(n) { const int _n = (n); if (_n) { StR(0, _n); dst = _n; } }
        switch (o.id)
            {
            case OP_SLL: LdR(0, rt); if (o.imm) DPR(A_MOV, 0, 0, 0, LSL, (int)o.imm); WR(rd); break;
            case OP_SRL: LdR(0, rt); if (o.imm) DPR(A_MOV, 0, 0, 0, LSR, (int)o.imm); WR(rd); break;
            case OP_SRA: LdR(0, rt); if (o.imm) DPR(A_MOV, 0, 0, 0, ASR, (int)o.imm); WR(rd); break;
            case OP_SLLV: LdR(0, rt); LdR(1, rs); DPI(A_AND, 1, 1, 31); DPRS(A_MOV, 0, 0, 0, LSL, 1); WR(rd); break;
            case OP_SRLV: LdR(0, rt); LdR(1, rs); DPI(A_AND, 1, 1, 31); DPRS(A_MOV, 0, 0, 0, LSR, 1); WR(rd); break;
            case OP_SRAV: LdR(0, rt); LdR(1, rs); DPI(A_AND, 1, 1, 31); DPRS(A_MOV, 0, 0, 0, ASR, 1); WR(rd); break;
            case OP_MFHI: E(LdS(0, kOffHi)); WR(rd); break;
            case OP_MFLO: E(LdS(0, kOffLo)); WR(rd); break;
            case OP_MTHI: LdR(0, rs); E(StS(0, kOffHi)); break;
            case OP_MTLO: LdR(0, rs); E(StS(0, kOffLo)); break;
            case OP_MULT: case OP_MULTU:
                LdR(0, rs); LdR(1, rt);
                E((o.id == OP_MULT ? 0xE0C00090u : 0xE0800090u) | 3u << 16 | 2u << 12 | 1u << 8 | 0u);          // smull/umull r2(lo), r3(hi), r0, r1
                E(StS(2, kOffLo)); E(StS(3, kOffHi)); break;
            case OP_DIV: case OP_DIVU:
                LdR(1, rs); LdR(2, rt); DPR(A_MOV, 0, 0, rC, LSL, 0); MovC(3, o.id == OP_DIV ? 1u : 0u); Call(iH.div); break;
            case OP_ADD: LdR(0, rs); LdR(1, rt); DPR(A_ADD, 0, 0, 1, LSL, 0, AL, 1); Stub(VS, 0, i, 12, false, pend, delay, pc); WR(rd); break;
            case OP_SUB: LdR(0, rs); LdR(1, rt); DPR(A_SUB, 0, 0, 1, LSL, 0, AL, 1); Stub(VS, 0, i, 12, false, pend, delay, pc); WR(rd); break;
            case OP_ADDU: LdR(0, rs); LdR(1, rt); DPR(A_ADD, 0, 0, 1, LSL, 0); WR(rd); break;
            case OP_SUBU: LdR(0, rs); LdR(1, rt); DPR(A_SUB, 0, 0, 1, LSL, 0); WR(rd); break;
            case OP_AND:  LdR(0, rs); LdR(1, rt); DPR(A_AND, 0, 0, 1, LSL, 0); WR(rd); break;
            case OP_OR:   LdR(0, rs); LdR(1, rt); DPR(A_ORR, 0, 0, 1, LSL, 0); WR(rd); break;
            case OP_XOR:  LdR(0, rs); LdR(1, rt); DPR(A_EOR, 0, 0, 1, LSL, 0); WR(rd); break;
            case OP_NOR:  LdR(0, rs); LdR(1, rt); DPR(A_ORR, 0, 0, 1, LSL, 0); DPR(A_MVN, 0, 0, 0, LSL, 0); WR(rd); break;
            case OP_SLT:  LdR(0, rs); LdR(1, rt); DPR(A_CMP, 0, 0, 1, LSL, 0, AL, 1); MovC(0, 0); MovC(0, 1, LT); WR(rd); break;
            case OP_SLTU: LdR(0, rs); LdR(1, rt); DPR(A_CMP, 0, 0, 1, LSL, 0, AL, 1); MovC(0, 0); MovC(0, 1, CC); WR(rd); break;
            case OP_ADDI: LdR(0, rs); DPI(A_ADD, 0, 0, o.imm, AL, 1); Stub(VS, 0, i, 12, false, pend, delay, pc); WR(rt); break;
            case OP_ADDIU: LdR(0, rs); DPI(A_ADD, 0, 0, o.imm); WR(rt); break;
            case OP_SLTI:  LdR(0, rs); DPI(A_CMP, 0, 0, o.imm, AL, 1); MovC(0, 0); MovC(0, 1, LT); WR(rt); break;
            case OP_SLTIU: LdR(0, rs); DPI(A_CMP, 0, 0, o.imm, AL, 1); MovC(0, 0); MovC(0, 1, CC); WR(rt); break;
            case OP_ANDI: LdR(0, rs); DPI(A_AND, 0, 0, o.imm); WR(rt); break;
            case OP_ORI:  LdR(0, rs); DPI(A_ORR, 0, 0, o.imm); WR(rt); break;
            case OP_XORI: LdR(0, rs); DPI(A_EOR, 0, 0, o.imm); WR(rt); break;
            case OP_LUI:  MovC(0, o.imm); WR(rt); break;

            case OP_LB: case OP_LBU: case OP_LH: case OP_LHU: case OP_LW:
                {
                const int size = (o.id == OP_LW) ? 4 : ((o.id == OP_LH || o.id == OP_LHU) ? 2 : 1);
                LdR(0, rs); if (o.imm) DPI(A_ADD, 0, 0, o.imm);
                if (size > 1) { DPI(A_TST, 0, 0, (r_u32)(size - 1), AL, 1); Stub(NE, 0, i, 4, true, pend, delay, pc); }
                DPI(A_AND, 1, 0, 0x1F800000u, AL, 1);                       // ands: bit 23..28 = 0  <=>  RAM (dengan mirror)
                const int slowBr = Br(NE);
                DPR(A_MOV, 1, 0, 0, LSL, 11); DPR(A_MOV, 1, 0, 1, LSR, 11);   // r1 = alamat & 0x1FFFFF
                if (o.id == OP_LW) E(0xE7900000u | (r_u32)rM << 16 | 2u << 12 | 1u);          // ldr   r2,[r5,r1]
                else if (o.id == OP_LBU) E(0xE7D00000u | (r_u32)rM << 16 | 2u << 12 | 1u);    // ldrb
                else if (o.id == OP_LHU) E(0xE19000B0u | (r_u32)rM << 16 | 2u << 12 | 1u);    // ldrh
                else if (o.id == OP_LH) E(0xE19000F0u | (r_u32)rM << 16 | 2u << 12 | 1u);     // ldrsh
                else E(0xE19000D0u | (r_u32)rM << 16 | 2u << 12 | 1u);                        // ldrsb
                const int doneBr = Br(AL);
                Patch(slowBr, Pos());
                DPR(A_MOV, 1, 0, 0, LSL, 0); DPR(A_MOV, 0, 0, rC, LSL, 0); MovC(2, (r_u32)size); Call(iH.read);
                DPR(A_MOV, 2, 0, 0, LSL, 0);
                if (o.id == OP_LB) { DPR(A_MOV, 2, 0, 2, LSL, 24); DPR(A_MOV, 2, 0, 2, ASR, 24); }
                else if (o.id == OP_LH) { DPR(A_MOV, 2, 0, 2, LSL, 16); DPR(A_MOV, 2, 0, 2, ASR, 16); }
                Patch(doneBr, Pos());
                if (rt) ld = rt;
                }
                break;

            case OP_SB: case OP_SH: case OP_SW:
                {
                const int size = (o.id == OP_SW) ? 4 : (o.id == OP_SH ? 2 : 1);
                LdR(0, rs); if (o.imm) DPI(A_ADD, 0, 0, o.imm);
                if (size > 1) { DPI(A_TST, 0, 0, (r_u32)(size - 1), AL, 1); Stub(NE, 0, i, 5, true, pend, delay, pc); }
                DPI(A_AND, 1, 0, 0x1F800000u, AL, 1);
                const int s1 = Br(NE);                                       // bukan RAM -> jalur lambat
                E(LdS(1, kOffCop12)); DPI(A_TST, 0, 1, 0x10000u, AL, 1);     // cache terisolasi -> jalur lambat (tulis diabaikan)
                const int s2 = Br(NE);
                DPR(A_MOV, 1, 0, 0, LSL, 11); DPR(A_MOV, 1, 0, 1, LSR, 11);
                DPR(A_MOV, 2, 0, 1, LSR, 12);
                E(0xE7900000u | (r_u32)rP << 16 | 3u << 12 | 2u | (2u << 7));  // ldr r3,[r7,r2,lsl #2]  : adakah kode terkompilasi di halaman ini?
                DPI(A_CMP, 0, 3, 0, AL, 1);
                const int s3 = Br(NE);
                LdR(2, rt);
                if (o.id == OP_SW) E(0xE7800000u | (r_u32)rM << 16 | 2u << 12 | 1u);          // str
                else if (o.id == OP_SB) E(0xE7C00000u | (r_u32)rM << 16 | 2u << 12 | 1u);     // strb
                else E(0xE18000B0u | (r_u32)rM << 16 | 2u << 12 | 1u);                        // strh
                const int doneBr = Br(AL);
                const int slow = Pos(); Patch(s1, slow); Patch(s2, slow); Patch(s3, slow);
                DPR(A_MOV, 1, 0, 0, LSL, 0); LdR(2, rt); DPR(A_MOV, 0, 0, rC, LSL, 0); MovC(3, (r_u32)size); Call(iH.write);
                if (i < n - 1) { DPI(A_CMP, 0, 0, 0, AL, 1); Stub(NE, 1, i, 0, false, pend, delay, pc); }
                Patch(doneBr, Pos());
                }
                break;

            // ---- cabang / lompat: r9 = alamat berikutnya setelah delay slot ----
            case OP_BEQ: case OP_BNE:
                LdR(0, rs); LdR(1, rt); DPR(A_CMP, 0, 0, 1, LSL, 0, AL, 1);
                MovC(rB, pc0 + 4u * (r_u32)n); MovC(2, pc + 4u + o.imm);
                DPR(A_MOV, rB, 0, 2, LSL, 0, o.id == OP_BEQ ? EQ : NE); break;
            case OP_BLEZ: case OP_BGTZ:
                LdR(0, rs); DPI(A_CMP, 0, 0, 0, AL, 1);
                MovC(rB, pc0 + 4u * (r_u32)n); MovC(2, pc + 4u + o.imm);
                DPR(A_MOV, rB, 0, 2, LSL, 0, o.id == OP_BLEZ ? LE : GT); break;
            case OP_REGIMM:
                LdR(0, rs); DPI(A_CMP, 0, 0, 0, AL, 1);
                if (rt & 0x10) { MovC(1, pc + 8u); StR(1, 31); dst = 31; }
                MovC(rB, pc0 + 4u * (r_u32)n); MovC(2, pc + 4u + o.imm);
                DPR(A_MOV, rB, 0, 2, LSL, 0, (rt & 1) ? GE : LT); break;
            case OP_J:   MovC(rB, ((pc + 4u) & 0xF0000000u) | o.imm); break;
            case OP_JAL: MovC(rB, ((pc + 4u) & 0xF0000000u) | o.imm); MovC(0, pc + 8u); StR(0, 31); dst = 31; break;
            case OP_JR:  LdR(rB, rs); break;
            case OP_JALR: LdR(rB, rs); if (rd) { MovC(0, pc + 8u); StR(0, rd); dst = rd; } break;
            default: return 0;                                              // tidak boleh terjadi (Supported)
            }
        #undef WR
        // akhir instruksi: load tertunda dari instruksi SEBELUMNYA berlaku (kecuali dibatalkan penulisan reg yang sama), lalu load baru jadi tertunda
        if (pend && dst != pend) StR(rL, pend);
        pend = 0;
        if (ld) { DPR(A_MOV, rL, 0, 2, LSL, 0); pend = ld; }
        }
    if (iOver) return 0;
    // ---- keluar normal ----
    // Semua jalur blok cache-safe kembali ke dispatcher melalui titik ini.
    // Spill sekali per blok, bukan LOAD/STORE pada setiap instruksi MIPS.
    if (iCache0 > 0) E(StS(10, (int)offsetof(TR3000State, r) + 4 * iCache0));
    if (iCache1 > 0) E(StS(11, (int)offsetof(TR3000State, r) + 4 * iCache1));
    if (iCache2 > 0) E(StS(12, (int)offsetof(TR3000State, r) + 4 * iCache2));
    if (hasBr) { E(StS(rB, kOffPc)); DPI(A_ADD, 0, rB, 4); E(StS(0, kOffNpc)); }
    else { MovC(0, pc0 + 4u * (r_u32)n); E(StS(0, kOffPc)); DPI(A_ADD, 0, 0, 4); E(StS(0, kOffNpc)); }
    MovC(0, 0); E(StS(0, kOffInDelay));
    if (pend) { MovC(0, (r_u32)pend); E(StS(0, kOffLdReg)); E(StS(rL, kOffLdVal)); }
    MovC(0, (r_u32)n); E(0xE8BD5FF0u); E(0xE12FFF1Eu);                      // r0 = jumlah instruksi; pop; bx lr
    // ---- stub (jalur jarang) ----
    for (int k = 0; k < iNStub; k++)
        {
        const TStub& t = iStubs[k];
        Patch(t.at, Pos());
        if (t.kind == 0)
            {
            if (t.addr) E(StS(0, kOffCop8));                                // cop0[8] (BadVAddr) = alamat
            if (t.pend) StR(rL, t.pend);
            if (iCache0 > 0) E(StS(10, (int)offsetof(TR3000State, r) + 4 * iCache0));
            if (iCache1 > 0) E(StS(11, (int)offsetof(TR3000State, r) + 4 * iCache1));
            if (iCache2 > 0) E(StS(12, (int)offsetof(TR3000State, r) + 4 * iCache2));
            DPR(A_MOV, 0, 0, rC, LSL, 0); MovC(1, t.pc); MovC(2, t.delay ? 1u : 0u); MovC(3, (r_u32)t.code); Call(iH.fault);
            }
        else
            {
            if (t.pend) StR(rL, t.pend);
            if (iCache0 > 0) E(StS(10, (int)offsetof(TR3000State, r) + 4 * iCache0));
            if (iCache1 > 0) E(StS(11, (int)offsetof(TR3000State, r) + 4 * iCache1));
            if (iCache2 > 0) E(StS(12, (int)offsetof(TR3000State, r) + 4 * iCache2));
            MovC(0, t.pc + 4u); E(StS(0, kOffPc)); DPI(A_ADD, 0, 0, 4); E(StS(0, kOffNpc)); MovC(0, 0); E(StS(0, kOffInDelay));
            }
        MovC(0, (r_u32)(t.idx + 1)); E(0xE8BD5FF0u); E(0xE12FFF1Eu);
        }
    if (iOver) { iCache0 = -1; iCache1 = -1; iCache2 = -1; iFull = true; return 0; }
    iCache0 = -1; iCache1 = -1; iCache2 = -1;
    const int words = Pos();
    iUsed += (r_u32)words; iWordsEmitted += (r_u32)words; iCompiled++;
    if (iFlush) iFlush(iBase, iBase + words);
    return iBase;
    }
