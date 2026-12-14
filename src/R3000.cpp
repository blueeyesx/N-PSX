#include "R3000.h"
#include "Gte.h"
#include "StateIO.h"

static inline r_u32 SignExt16(r_u32 v) { return (r_u32)(r_s32)(r_s16)(v & 0xFFFF); }

CR3000::CR3000() : iInstrTotal(0), iDbgBlocks(0), iDbgBlockInstr(0), iDbgFault(0), iDbgInval(0), iDbgStepFallback(0), iDbgFlush(0), iDbgInvCpu(0), iDbgInvDma(0), iDbgInvCheat(0), iDbgInvExternal(0), iDbgLastInvPage(0xFFFFFFFFu), iDbgCodeWrites(0), iDbgLastWritePc(0), iDbgLastWriteAddr(0), iDbgLastWriteSize(0), iRam(0), iBios(0), iCurPc(0), iCurBd(0), iLr(0), iLv(0), iGte(0), iIrqCheck(true), iUseBlocks(false), iBlockExact(false), iSmc(false), iFaulted(false), iCurPage(0xFFFF), iArena(new r_u8[KArenaBytes]), iArenaUsed(0), iIdleBlk(0), iSpinCnt(0), iSpinState(0), iDbgIdleSkips(0), iDbgIdleInstr(0), iIdleSkip(true)
    {
    for (int i = 0; i < KTable; i++) iTable[i] = 0;
    for (int i = 0; i < KPages; i++) iPageHead[i] = 0;
    for (unsigned i = 0; i < sizeof(s); i++) ((r_u8*)&s)[i] = 0;
    iGte = new CGte(s.gteD, s.gteC);
    }
CR3000::~CR3000() { delete iGte; delete[] iArena; }

void CR3000::SetMemory(r_u8* aRam, r_u8* aBios) { iRam = aRam; iBios = aBios; }

void CR3000::Reset()
    {
    for (unsigned i = 0; i < sizeof(s); i++) ((r_u8*)&s)[i] = 0;
    s.pc = 0xBFC00000; s.npc = 0xBFC00004;
    s.cop0[12] = 0x10900000;      // SR: BEV, TS, CU0 aktif seperti saat reset
    s.cop0[15] = 0x00000002;      // PRID R3000A
    iLr = 0; iLv = 0;
    iIrqCheck = true;                                  // reset wajib memeriksa interrupt sebelum jalur blok cepat
    FlushBlocks();
    }

// ---------------- memori ----------------
r_u32 CR3000::MemRead(r_u32 a, int size)
    {
    if (a >= 0xFFFE0000) return 0;                       // register kontrol cache (0xFFFE0130)
    r_u32 p = a & 0x1FFFFFFF;
    const r_u8* q;
    if (p < 0x00800000) q = iRam + (p & KRamMask);       // RAM 2 MB, dicerminkan 4x
    else if (p >= 0x1FC00000 && p < 0x1FC80000) q = iBios + (p - 0x1FC00000);
    else if (p >= 0x1F800000 && p < 0x1F800400) q = s.scratch + (p - 0x1F800000);
    else if (p >= 0x1F801000 && p < 0x1F803000) return IoRead(p, size);
    else return size == 4 ? 0xFFFFFFFFu : (size == 2 ? 0xFFFFu : 0xFFu);   // expansion / bus kosong
    if (size == 4) return *(const r_u32*)q;
    if (size == 2) return *(const r_u16*)q;
    return *q;
    }

void CR3000::MemWrite(r_u32 a, r_u32 v, int size)
    {
    if (s.cop0[12] & 0x10000) return;                    // cache terisolasi: tulis diabaikan
    if (a >= 0xFFFE0000) return;
    r_u32 p = a & 0x1FFFFFFF;
    r_u8* q;
    if (p < 0x00800000) q = iRam + (p & KRamMask);
    else if (p >= 0x1F800000 && p < 0x1F800400) q = s.scratch + (p - 0x1F800000);
    else if (p >= 0x1F801000 && p < 0x1F803000) { IoWrite(p, v, size); return; }
    else return;                                         // BIOS ROM / area kosong
    if (size == 4) *(r_u32*)q = v;
    else if (size == 2) *(r_u16*)q = (r_u16)v;
    else *q = (r_u8)v;
    if (p < 0x00800000 && CodeHit(p & KRamMask, (r_u32)size)) { iDbgCodeWrites++; iDbgLastWritePc = iCurPc; iDbgLastWriteAddr = p & KRamMask; iDbgLastWriteSize = (r_u32)size; InvalidatePage((p & KRamMask) >> 12, KInvCpu); } // kode ter-cache tertimpa
    }

inline r_u32 CR3000::Fetch(r_u32 pc)
    {
    r_u32 p = pc & 0x1FFFFFFF;
    if (p < 0x00800000) return *(const r_u32*)(iRam + (p & KRamMask));
    if (p >= 0x1FC00000 && p < 0x1FC80000) return *(const r_u32*)(iBios + (p - 0x1FC00000));
    return 0;   // nop
    }

// ---------------- I/O bawaan (sederhana) ----------------
r_u32 CR3000::IoRead(r_u32 p, int size)
    {
    if (p == 0x1F801070) return s.istat;
    if (p == 0x1F801074) return s.imask;
    if (p == 0x1F801814)                                  // GPUSTAT: siap menerima perintah/DMA
        { s.gpuToggle ^= 0x80000000u; return 0x1C000000u | s.gpuToggle; }
    if (p == 0x1F801810) return 0;                        // GPUREAD
    const r_u8* q = s.io + (p - 0x1F801000);
    if (size == 4) return q[0] | (q[1] << 8) | (q[2] << 16) | ((r_u32)q[3] << 24);
    if (size == 2) return q[0] | (q[1] << 8);
    return q[0];
    }

void CR3000::IoWrite(r_u32 p, r_u32 v, int size)
    {
    if (p == 0x1F801070) { s.istat &= v; iIrqCheck = true; return; }        // menulis 0 = acknowledge
    if (p == 0x1F801074) { s.imask = v & 0x7FF; iIrqCheck = true; return; }
    r_u8* q = s.io + (p - 0x1F801000);
    q[0] = (r_u8)v;
    if (size >= 2) q[1] = (r_u8)(v >> 8);
    if (size == 4) { q[2] = (r_u8)(v >> 16); q[3] = (r_u8)(v >> 24); }
    }

// ---------------- eksepsi ----------------
void CR3000::Exception(r_u32 code)
    {
    r_u32 cause = s.cop0[13];
    cause = (cause & ~0x7Cu) | (code << 2);
    if (iCurBd) { cause |= 0x80000000u; s.cop0[14] = iCurPc - 4; }
    else        { cause &= ~0x80000000u; s.cop0[14] = iCurPc; }
    s.cop0[13] = cause;
    s.cop0[12] = (s.cop0[12] & ~0x3Fu) | ((s.cop0[12] << 2) & 0x3Fu);   // dorong tumpukan mode/interrupt
    r_u32 vec = (s.cop0[12] & (1u << 22)) ? 0xBFC00180u : 0x80000080u;
    s.pc = vec; s.npc = vec + 4;
    s.inDelay = 0;
    iIrqCheck = true; iFaulted = true;
    }

inline void CR3000::W(r_u32 idx, r_u32 v)
    {
    s.r[idx] = v;
    if (idx == iLr) iLr = 0;                              // ALU menimpa tujuan load tertunda
    }

inline void CR3000::Load(r_u32 idx, r_u32 v)
    {
    if (idx) { s.ldReg = idx; s.ldVal = v; }
    }

// ---------------- eksekusi ----------------
// Satu instruksi persis seperti interpreter lama (cek interrupt, fetch, load delay, eksekusi)
void CR3000::StepInterp()
    {
    iCurPc = s.pc; iCurBd = s.inDelay;
    if (iIrqCheck)                                       // jalur lambat: hanya saat SR/CAUSE/I_STAT/I_MASK berubah
        {
        if (s.istat & s.imask) s.cop0[13] |= 0x400u; else s.cop0[13] &= ~0x400u;           // garis interrupt eksternal -> CAUSE.IP2
        if ((s.cop0[13] & s.cop0[12] & 0xFF00u) && (s.cop0[12] & 1u)) { Exception(0); return; }
        iIrqCheck = false;
        }
    const r_u32 pc = iCurPc;
    if (pc & 3) { s.cop0[8] = pc; Exception(4); return; }
    r_u32 p = pc & 0x1FFFFFFF;
    const r_u32 op = (p < 0x00800000) ? *(const r_u32*)(iRam + (p & KRamMask)) : Fetch(pc);
    s.inDelay = 0;
    s.pc = s.npc; s.npc += 4;
    iLr = s.ldReg; iLv = s.ldVal; s.ldReg = 0;           // load dari instruksi sebelumnya berlaku setelah instruksi ini
    Execute(op);
    if (iLr) s.r[iLr] = iLv;
    s.r[0] = 0;
    }

r_u32 CR3000::RunInterp(r_u32 count)
    {
    iIrqCheck = true;                                    // perubahan dari luar (bus, uji) dievaluasi di awal tiap irisan
    for (r_u32 i = 0; i < count; i++) StepInterp();
    iInstrTotal += count;
    return count;
    }

r_u32 CR3000::Run(r_u32 count) { return iUseBlocks ? RunBlocks(count) : RunInterp(count); }

void CR3000::Execute(r_u32 op)
    {
    const r_u32 rs = (op >> 21) & 31, rt = (op >> 16) & 31, rd = (op >> 11) & 31, sh = (op >> 6) & 31;
    const r_u32 imm = op & 0xFFFF;
    r_u32* r = s.r;

    switch (op >> 26)
        {
        case 0x00:  // SPECIAL
            switch (op & 63)
                {
                case 0x00: W(rd, r[rt] << sh); break;                             // SLL
                case 0x02: W(rd, r[rt] >> sh); break;                             // SRL
                case 0x03: W(rd, (r_u32)((r_s32)r[rt] >> sh)); break;             // SRA
                case 0x04: W(rd, r[rt] << (r[rs] & 31)); break;                   // SLLV
                case 0x06: W(rd, r[rt] >> (r[rs] & 31)); break;                   // SRLV
                case 0x07: W(rd, (r_u32)((r_s32)r[rt] >> (r[rs] & 31))); break;   // SRAV
                case 0x08: s.inDelay = 1; s.npc = r[rs]; break;                   // JR
                case 0x09: { r_u32 t = r[rs]; r_u32 ra = s.npc; s.inDelay = 1; s.npc = t; W(rd, ra); } break;   // JALR
                case 0x0C: Exception(8); break;                                   // SYSCALL
                case 0x0D: Exception(9); break;                                   // BREAK
                case 0x10: W(rd, s.hi); break;                                    // MFHI
                case 0x11: s.hi = r[rs]; break;                                   // MTHI
                case 0x12: W(rd, s.lo); break;                                    // MFLO
                case 0x13: s.lo = r[rs]; break;                                   // MTLO
                case 0x18: { r_s64 p = (r_s64)(r_s32)r[rs] * (r_s64)(r_s32)r[rt]; s.lo = (r_u32)p; s.hi = (r_u32)((r_u64)p >> 32); } break;  // MULT
                case 0x19: { r_u64 p = (r_u64)r[rs] * (r_u64)r[rt]; s.lo = (r_u32)p; s.hi = (r_u32)(p >> 32); } break;                      // MULTU
                case 0x1A: { r_s32 n = (r_s32)r[rs], d = (r_s32)r[rt];                                                                        // DIV
                    if (d == 0) { s.lo = (n < 0) ? 1u : 0xFFFFFFFFu; s.hi = (r_u32)n; }
                    else if ((r_u32)n == 0x80000000u && d == -1) { s.lo = 0x80000000u; s.hi = 0; }
                    else { s.lo = (r_u32)(n / d); s.hi = (r_u32)(n % d); } } break;
                case 0x1B: { r_u32 n = r[rs], d = r[rt];                                                                                      // DIVU
                    if (d == 0) { s.lo = 0xFFFFFFFFu; s.hi = n; } else { s.lo = n / d; s.hi = n % d; } } break;
                case 0x20: { r_u32 a = r[rs], b = r[rt], v = a + b;                                                                           // ADD
                    if ((~(a ^ b) & (a ^ v)) & 0x80000000u) Exception(12); else W(rd, v); } break;
                case 0x21: W(rd, r[rs] + r[rt]); break;                           // ADDU
                case 0x22: { r_u32 a = r[rs], b = r[rt], v = a - b;                                                                           // SUB
                    if (((a ^ b) & (a ^ v)) & 0x80000000u) Exception(12); else W(rd, v); } break;
                case 0x23: W(rd, r[rs] - r[rt]); break;                           // SUBU
                case 0x24: W(rd, r[rs] & r[rt]); break;                           // AND
                case 0x25: W(rd, r[rs] | r[rt]); break;                           // OR
                case 0x26: W(rd, r[rs] ^ r[rt]); break;                           // XOR
                case 0x27: W(rd, ~(r[rs] | r[rt])); break;                        // NOR
                case 0x2A: W(rd, (r_s32)r[rs] < (r_s32)r[rt] ? 1u : 0u); break;   // SLT
                case 0x2B: W(rd, r[rs] < r[rt] ? 1u : 0u); break;                 // SLTU
                default: Exception(10); break;                                    // instruksi tak dikenal
                }
            break;

        case 0x01:  // REGIMM: BLTZ BGEZ BLTZAL BGEZAL
            {
            r_s32 v = (r_s32)r[rs]; r_u32 link = s.npc;
            s.inDelay = 1;
            bool ge = (rt & 1) != 0;
            bool take = ge ? (v >= 0) : (v < 0);
            if (rt & 0x10) W(31, link);                                           // link selalu ditulis
            if (take) s.npc = s.pc + (SignExt16(imm) << 2);
            }
            break;
        case 0x02: s.inDelay = 1; s.npc = (s.pc & 0xF0000000u) | ((op & 0x03FFFFFFu) << 2); break;                 // J
        case 0x03: { r_u32 ra = s.npc; s.inDelay = 1; s.npc = (s.pc & 0xF0000000u) | ((op & 0x03FFFFFFu) << 2); W(31, ra); } break;   // JAL
        case 0x04: s.inDelay = 1; if (r[rs] == r[rt])          s.npc = s.pc + (SignExt16(imm) << 2); break;     // BEQ
        case 0x05: s.inDelay = 1; if (r[rs] != r[rt])          s.npc = s.pc + (SignExt16(imm) << 2); break;     // BNE
        case 0x06: s.inDelay = 1; if ((r_s32)r[rs] <= 0)       s.npc = s.pc + (SignExt16(imm) << 2); break;     // BLEZ
        case 0x07: s.inDelay = 1; if ((r_s32)r[rs] > 0)        s.npc = s.pc + (SignExt16(imm) << 2); break;     // BGTZ

        case 0x08: { r_u32 a = r[rs], b = SignExt16(imm), v = a + b;                                            // ADDI
            if ((~(a ^ b) & (a ^ v)) & 0x80000000u) Exception(12); else W(rt, v); } break;
        case 0x09: W(rt, r[rs] + SignExt16(imm)); break;                                                        // ADDIU
        case 0x0A: W(rt, (r_s32)r[rs] < (r_s32)SignExt16(imm) ? 1u : 0u); break;                                // SLTI
        case 0x0B: W(rt, r[rs] < SignExt16(imm) ? 1u : 0u); break;                                              // SLTIU
        case 0x0C: W(rt, r[rs] & imm); break;                                                                   // ANDI
        case 0x0D: W(rt, r[rs] | imm); break;                                                                   // ORI
        case 0x0E: W(rt, r[rs] ^ imm); break;                                                                   // XORI
        case 0x0F: W(rt, imm << 16); break;                                                                     // LUI

        case 0x10:  // COP0
            switch (rs)
                {
                case 0x00: Load(rt, s.cop0[rd]); break;                                                         // MFC0 (load delay)
                case 0x04:                                                                                      // MTC0
                    if (rd == 13) { s.cop0[13] = (s.cop0[13] & ~0x300u) | (r[rt] & 0x300u); iIrqCheck = true; }   // hanya bit software IP
                    else if (rd == 12 || rd == 3 || rd == 5 || rd == 6 || rd == 7 || rd == 9 || rd == 11) { s.cop0[rd] = r[rt]; if (rd == 12) iIrqCheck = true; }
                    break;
                case 0x10: if ((op & 63) == 0x10) { s.cop0[12] = (s.cop0[12] & ~0xFu) | ((s.cop0[12] >> 2) & 0xFu); iIrqCheck = true; } break;   // RFE
                default: Exception(10); break;
                }
            break;

        case 0x12:  // COP2 (GTE)
            if (!(s.cop0[12] & (1u << 30))) { s.cop0[13] = (s.cop0[13] & ~0x30000000u) | (2u << 28); Exception(11); break; }   // COP2 tidak aktif
            if (op & 0x02000000u) iGte->Execute(op & 0x01FFFFFFu);
            else switch (rs)
                {
                case 0x00: Load(rt, iGte->ReadData((int)rd)); break;                                            // MFC2
                case 0x02: Load(rt, iGte->ReadCtrl((int)rd)); break;                                            // CFC2
                case 0x04: iGte->WriteData((int)rd, r[rt]); break;                                              // MTC2
                case 0x06: iGte->WriteCtrl((int)rd, r[rt]); break;                                              // CTC2
                default: Exception(10); break;
                }
            break;

        case 0x20: { r_u32 a = r[rs] + SignExt16(imm); Load(rt, (r_u32)(r_s32)(r_s8)Ld8(a)); } break;    // LB
        case 0x21: { r_u32 a = r[rs] + SignExt16(imm); if (a & 1) { s.cop0[8] = a; Exception(4); break; }
                     Load(rt, SignExt16(Ld16(a))); } break;                                               // LH
        case 0x22: { r_u32 a = r[rs] + SignExt16(imm); r_u32 w = MemRead(a & ~3u, 4);                           // LWL
                     r_u32 cur = (iLr == rt) ? iLv : r[rt]; r_u32 v;
                     switch (a & 3) { case 0: v = (cur & 0x00FFFFFFu) | (w << 24); break; case 1: v = (cur & 0x0000FFFFu) | (w << 16); break;
                                      case 2: v = (cur & 0x000000FFu) | (w << 8);  break; default: v = w; }
                     Load(rt, v); } break;
        case 0x23: { r_u32 a = r[rs] + SignExt16(imm); if (a & 3) { s.cop0[8] = a; Exception(4); break; }
                     Load(rt, Ld32(a)); } break;                                                          // LW
        case 0x24: { r_u32 a = r[rs] + SignExt16(imm); Load(rt, Ld8(a)); } break;                        // LBU
        case 0x25: { r_u32 a = r[rs] + SignExt16(imm); if (a & 1) { s.cop0[8] = a; Exception(4); break; }
                     Load(rt, Ld16(a)); } break;                                                          // LHU
        case 0x26: { r_u32 a = r[rs] + SignExt16(imm); r_u32 w = MemRead(a & ~3u, 4);                           // LWR
                     r_u32 cur = (iLr == rt) ? iLv : r[rt]; r_u32 v;
                     switch (a & 3) { case 0: v = w; break; case 1: v = (cur & 0xFF000000u) | (w >> 8); break;
                                      case 2: v = (cur & 0xFFFF0000u) | (w >> 16); break; default: v = (cur & 0xFFFFFF00u) | (w >> 24); }
                     Load(rt, v); } break;
        case 0x28: { r_u32 a = r[rs] + SignExt16(imm); St8(a, r[rt] & 0xFF); } break;                   // SB
        case 0x29: { r_u32 a = r[rs] + SignExt16(imm); if (a & 1) { s.cop0[8] = a; Exception(5); break; }
                     St16(a, r[rt] & 0xFFFF); } break;                                                   // SH
        case 0x2A: { r_u32 a = r[rs] + SignExt16(imm); r_u32 m = MemRead(a & ~3u, 4), t = r[rt], v;             // SWL
                     switch (a & 3) { case 0: v = (m & 0xFFFFFF00u) | (t >> 24); break; case 1: v = (m & 0xFFFF0000u) | (t >> 16); break;
                                      case 2: v = (m & 0xFF000000u) | (t >> 8);  break; default: v = t; }
                     MemWrite(a & ~3u, v, 4); } break;
        case 0x2B: { r_u32 a = r[rs] + SignExt16(imm); if (a & 3) { s.cop0[8] = a; Exception(5); break; }
                     St32(a, r[rt]); } break;                                                            // SW
        case 0x2E: { r_u32 a = r[rs] + SignExt16(imm); r_u32 m = MemRead(a & ~3u, 4), t = r[rt], v;             // SWR
                     switch (a & 3) { case 0: v = t; break; case 1: v = (m & 0x000000FFu) | (t << 8); break;
                                      case 2: v = (m & 0x0000FFFFu) | (t << 16); break; default: v = (m & 0x00FFFFFFu) | (t << 24); }
                     MemWrite(a & ~3u, v, 4); } break;
        case 0x32: { r_u32 a = r[rs] + SignExt16(imm); if (a & 3) { s.cop0[8] = a; Exception(4); break; }
                     iGte->WriteData((int)rt, MemRead(a, 4)); } break;                                          // LWC2
        case 0x3A: { r_u32 a = r[rs] + SignExt16(imm); if (a & 3) { s.cop0[8] = a; Exception(5); break; }
                     MemWrite(a, iGte->ReadData((int)rt), 4); } break;                                          // SWC2
        default: Exception(10); break;                                                                          // reserved instruction
        }
    }

// ---------------- save / load state ----------------
void CR3000::SaveState(CStateWriter& w) const
    {
    r_u32 instr[2] = { (r_u32)iInstrTotal, (r_u32)(iInstrTotal >> 32) };
    w.Section("CPU0", &s, (r_u32)sizeof(TR3000State)); w.Section("CPUI", instr, 8);
    }
bool CR3000::LoadState(const CStateReader& r)
    {
    if (!r.Has("CPU0", (r_u32)sizeof(TR3000State)) || !r.Has("CPUI", 8)) return false;
    r_u32 instr[2]; r.Copy("CPUI", instr, 8); r.Copy("CPU0", &s, (r_u32)sizeof(TR3000State));
    iInstrTotal = (r_u64)instr[0] | ((r_u64)instr[1] << 32);
    iLr = 0; iLv = 0; iIrqCheck = true; FlushBlocks();
    return true;
    }
