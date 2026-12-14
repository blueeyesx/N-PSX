// Cache blok instruksi terdekode untuk R3000A (portabel, C++ murni).
// Satu blok = deretan instruksi lurus hingga cabang + delay slot-nya (maks 64, tidak melintasi halaman 4 KB).
// Dibanding interpreter per-instruksi: tidak ada fetch/decode/cek alignment/cek interrupt per instruksi; PC dihitung di register lokal.
// Instruksi rumit (SYSCALL, BREAK, MTC0, RFE, cabang di delay slot, instruksi tak dikenal) TIDAK dikompilasi: dijalankan interpreter satu per satu,
// sehingga semantik tetap persis. Kode RAM yang berubah (CPU, DMA, cheat) membuang blok halaman itu.
#include "R3000.h"
#include "Gte.h"
#include "R3000Dynarec.h"

#include "R3000Ops.h"

static inline r_u32 SExt16(r_u32 v) { return (r_u32)(r_s32)(r_s16)(v & 0xFFFF); }

// kind: 0 = biasa, 1 = cabang/lompat (butuh delay slot), 2 = penghalang (tidak dikompilasi)
static int Decode(r_u32 w, CR3000::TOp& o)
    {
    const r_u32 op = w >> 26, rs = (w >> 21) & 31, rt = (w >> 16) & 31, rd = (w >> 11) & 31, sh = (w >> 6) & 31, imm = w & 0xFFFF;
    o.rs = (r_u8)rs; o.rt = (r_u8)rt; o.rd = (r_u8)rd; o.imm = 0; o.id = OP_FB;
    switch (op)
        {
        case 0x00:
            switch (w & 63)
                {
                case 0x00: o.id = OP_SLL;  o.imm = sh; return 0;
                case 0x02: o.id = OP_SRL;  o.imm = sh; return 0;
                case 0x03: o.id = OP_SRA;  o.imm = sh; return 0;
                case 0x04: o.id = OP_SLLV; return 0;
                case 0x06: o.id = OP_SRLV; return 0;
                case 0x07: o.id = OP_SRAV; return 0;
                case 0x08: o.id = OP_JR;   return 1;
                case 0x09: o.id = OP_JALR; return 1;
                case 0x10: o.id = OP_MFHI; return 0;  case 0x11: o.id = OP_MTHI; return 0;
                case 0x12: o.id = OP_MFLO; return 0;  case 0x13: o.id = OP_MTLO; return 0;
                case 0x18: o.id = OP_MULT; return 0;  case 0x19: o.id = OP_MULTU; return 0;
                case 0x1A: o.id = OP_DIV;  return 0;  case 0x1B: o.id = OP_DIVU; return 0;
                case 0x20: o.id = OP_ADD;  return 0;  case 0x21: o.id = OP_ADDU; return 0;
                case 0x22: o.id = OP_SUB;  return 0;  case 0x23: o.id = OP_SUBU; return 0;
                case 0x24: o.id = OP_AND;  return 0;  case 0x25: o.id = OP_OR;   return 0;
                case 0x26: o.id = OP_XOR;  return 0;  case 0x27: o.id = OP_NOR;  return 0;
                case 0x2A: o.id = OP_SLT;  return 0;  case 0x2B: o.id = OP_SLTU; return 0;
                default: return 2;                                   // SYSCALL, BREAK, tak dikenal
                }
        case 0x01: o.id = OP_REGIMM; o.imm = SExt16(imm) << 2; return 1;
        case 0x02: o.id = OP_J;   o.imm = (w & 0x03FFFFFFu) << 2; return 1;
        case 0x03: o.id = OP_JAL; o.imm = (w & 0x03FFFFFFu) << 2; return 1;
        case 0x04: o.id = OP_BEQ;  o.imm = SExt16(imm) << 2; return 1;
        case 0x05: o.id = OP_BNE;  o.imm = SExt16(imm) << 2; return 1;
        case 0x06: o.id = OP_BLEZ; o.imm = SExt16(imm) << 2; return 1;
        case 0x07: o.id = OP_BGTZ; o.imm = SExt16(imm) << 2; return 1;
        case 0x08: o.id = OP_ADDI;  o.imm = SExt16(imm); return 0;
        case 0x09: o.id = OP_ADDIU; o.imm = SExt16(imm); return 0;
        case 0x0A: o.id = OP_SLTI;  o.imm = SExt16(imm); return 0;
        case 0x0B: o.id = OP_SLTIU; o.imm = SExt16(imm); return 0;
        case 0x0C: o.id = OP_ANDI; o.imm = imm; return 0;
        case 0x0D: o.id = OP_ORI;  o.imm = imm; return 0;
        case 0x0E: o.id = OP_XORI; o.imm = imm; return 0;
        case 0x0F: o.id = OP_LUI;  o.imm = imm << 16; return 0;
        case 0x10: if (rs == 0) { o.id = OP_FB; o.imm = w; return 0; } return 2;      // MFC0 biasa; MTC0/RFE/lainnya = penghalang
        case 0x12: o.id = OP_FB; o.imm = w; return 0;                                  // COP2 (GTE)
        case 0x20: o.id = OP_LB;  o.imm = SExt16(imm); return 0;
        case 0x21: o.id = OP_LH;  o.imm = SExt16(imm); return 0;
        case 0x23: o.id = OP_LW;  o.imm = SExt16(imm); return 0;
        case 0x24: o.id = OP_LBU; o.imm = SExt16(imm); return 0;
        case 0x25: o.id = OP_LHU; o.imm = SExt16(imm); return 0;
        case 0x28: o.id = OP_SB;  o.imm = SExt16(imm); return 0;
        case 0x29: o.id = OP_SH;  o.imm = SExt16(imm); return 0;
        case 0x2B: o.id = OP_SW;  o.imm = SExt16(imm); return 0;
        case 0x22: case 0x26: case 0x2A: case 0x2E: case 0x32: case 0x3A: o.id = OP_FB; o.imm = w; return 0;   // LWL LWR SWL SWR LWC2 SWC2
        default: return 2;
        }
    }

static inline r_u32 HashPc(r_u32 pc) { return ((pc >> 2) ^ (pc >> 14)) & (CR3000::KTable - 1); }

void CR3000::FlushBlocks()
    {
    for (int i = 0; i < KTable; i++) iTable[i] = 0;
    for (int i = 0; i < KPages; i++) iPageHead[i] = 0;
    iArenaUsed = 0; iSmc = true; ++iLinkEpoch; for (int k = 0; k < 4; k++) iHotBlocks[k] = 0; iDbgFlush++; IdleReset(); if (iDyn) iDyn->Reset();
    }

void CR3000::InvalidatePage(r_u32 pg)
    {
    for (TBlock* b = iPageHead[pg]; b; b = b->nextInPage) { r_u32 i = HashPc(b->pc); if (iTable[i] == b) iTable[i] = 0; }
    iPageHead[pg] = 0; ++iLinkEpoch; for (int k = 0; k < 4; k++) iHotBlocks[k] = 0; iDbgInval++; IdleReset();
    if (pg == iCurPage) iSmc = true;                     // blok yang sedang berjalan ikut tertulis: hentikan di batas instruksi
    }

CR3000::TBlock* CR3000::Compile(r_u32 pc)
    {
    const r_u32 p0 = pc & 0x1FFFFFFF; const bool ram = p0 < 0x00800000;
    if ((pc & 3) || !(ram || (p0 >= 0x1FC00000 && p0 < 0x1FC80000))) return 0;
    const r_u32 need = (r_u32)sizeof(TBlock) + KMaxOps * (r_u32)sizeof(TOp);
    if (iArenaUsed + need > (r_u32)KArenaBytes) FlushBlocks();
    TBlock* b = (TBlock*)(iArena + iArenaUsed);
    TOp* ops = (TOp*)((r_u8*)b + sizeof(TBlock));
    int n = 0; bool hasBr = false; r_u32 p = p0;
    while (n < KMaxOps)
        {
        if (n > 0 && (p & 0xFFF) == 0) break;                                         // jangan melintasi halaman 4 KB
        const r_u32 w = ram ? *(const r_u32*)(iRam + (p & KRamMask)) : *(const r_u32*)(iBios + (p - 0x1FC00000));
        TOp op; const int kind = Decode(w, op);
        if (kind == 2) break;
        if (kind == 1)
            {
            if ((p & 0xFFF) == 0xFFC) break;                                          // delay slot di halaman lain
            const r_u32 w2 = ram ? *(const r_u32*)(iRam + ((p + 4) & KRamMask)) : *(const r_u32*)(iBios + (p + 4 - 0x1FC00000));
            TOp op2; if (Decode(w2, op2) != 0) break;                                 // delay slot rumit: serahkan ke interpreter
            if (n + 2 > KMaxOps) break;
            ops[n++] = op; ops[n++] = op2; hasBr = true; break;
            }
        ops[n++] = op; p += 4;
        }
    // loop tunggu: blok murni (tidak ada store, COP/LWL/LWR/SWL/SWR, dsb.) yang cabang/lompat-nya kembali ke awal blok sendiri
    bool idle = false;
    if (hasBr && n >= 2)
        {
        bool pure = true;
        for (int k = 0; k < n; k++) { const r_u8 id = ops[k].id; if (id == OP_FB || id == OP_SB || id == OP_SH || id == OP_SW) { pure = false; break; } }
        if (pure)
            {
            const TOp& br = ops[n - 2]; const r_u32 bpc = pc + (r_u32)(n - 2) * 4;
            r_u32 tgt = 0; bool known = true;
            switch (br.id)
                {
                case OP_BEQ: case OP_BNE: case OP_BLEZ: case OP_BGTZ: case OP_REGIMM: tgt = bpc + 4 + br.imm; break;
                case OP_J: tgt = ((bpc + 4) & 0xF0000000u) | br.imm; break;
                default: known = false; break;
                }
            idle = known && tgt == pc;
            }
        }
    b->idleOk = idle ? 1 : 0; b->native = 0; b->linkPc = 0; b->linkEpoch = 0; b->linkTarget = 0; b->hot = 0; b->natState = 0;
    b->pc = pc; b->len = (r_u16)n; b->hasBranch = hasBr ? 1 : 0; b->page = ram ? (r_u16)((p0 & KRamMask) >> 12) : 0xFFFF; b->nextInPage = 0;
    iArenaUsed += ((r_u32)sizeof(TBlock) + (r_u32)n * (r_u32)sizeof(TOp) + 7u) & ~7u;
    if (ram)
        {
        const r_u32 off0 = p0 & KRamMask, end = off0 + (r_u32)(n > 0 ? n : 1) * 4u;
        if (!iPageHead[b->page]) { iPageLo[b->page] = off0; iPageHi[b->page] = end; }
        else { if (off0 < iPageLo[b->page]) iPageLo[b->page] = off0; if (end > iPageHi[b->page]) iPageHi[b->page] = end; }
        b->nextInPage = iPageHead[b->page]; iPageHead[b->page] = b;
        }          // blok mati (n=0) juga dicatat: kode bisa berubah
    return b;
    }

CR3000::TBlock* CR3000::Lookup(r_u32 pc)
    {
    // Cari dahulu di empat target terakhir. Ini menghindari hash-table lookup pada pola branch
    // yang bolak-balik di antara beberapa blok panas (umum pada loop game PS1).
    for (int k = 0; k < 4; k++)
        if (iHotBlocks[k] && iHotBlocks[k]->pc == pc)
            {
            TBlock* hit = iHotBlocks[k];
            for (int j = k; j > 0; j--) iHotBlocks[j] = iHotBlocks[j - 1];
            iHotBlocks[0] = hit;
            return hit;
            }
    const r_u32 index = HashPc(pc);
    TBlock*& slot = iTable[index];
    TBlock* b = (slot && slot->pc == pc) ? slot : Compile(pc);
    if (b)
        {
        if (slot != b) slot = b;                         // Compile bisa mengosongkan tabel bila arena penuh
        for (int j = 3; j > 0; j--) iHotBlocks[j] = iHotBlocks[j - 1];
        iHotBlocks[0] = b;
        }
    return b;
    }

r_u32 CR3000::RunBlocks(r_u32 count)
    {
    r_u32 done = 0;
    TBlock* previous = 0;
    r_u32 previousEpoch = 0;
    // Link langsung ke successor terakhir menghindari empat pemeriksaan MRU dan hash
    // untuk pola branch berulang. Epoch global membuat pointer otomatis gugur saat
    // flush/SMC; pointer lama tidak pernah disentuh setelah epoch berubah.
    while (done < count)
        {
        if (iIrqCheck || s.inDelay || (s.pc & 3)) { previous = 0; StepInterp(); done++; continue; }
        TBlock* b = 0;
        if (previous && previousEpoch == iLinkEpoch &&
            previous->linkEpoch == iLinkEpoch && previous->linkPc == s.pc && previous->linkTarget)
            { b = previous->linkTarget; iDbgLinkHits++; }
        else b = Lookup(s.pc);
        if (!b || b->len == 0) { previous = 0; StepInterp(); done++; iDbgStepFallback++; continue; }
        if (iBlockExact && done + b->len > count) { previous = 0; StepInterp(); done++; continue; }
        if (previous && previousEpoch == iLinkEpoch)
            { previous->linkPc = s.pc; previous->linkTarget = b; previous->linkEpoch = iLinkEpoch; }
        const r_u32 blockEpoch = iLinkEpoch;
        r_u32 e;
        if (iDyn && b->natState != 2)
            {
            if (b->natState == 0 && ++b->hot >= 2)                                   // kompilasi native pada eksekusi ke-2
                {
                const TOp* ops = (const TOp*)((const r_u8*)b + sizeof(TBlock));
                b->native = iDyn->Compile(b, ops, b->len);
                if (b->native) b->natState = 1;
                else if (iDyn->iFull) { FlushBlocks(); continue; }                   // buffer kode penuh: buang semua, mulai lagi
                else b->natState = 2;                                                // berisi instruksi COP/LWL dsb.: tetap lewat ExecBlock
                }
            }
        if (b->natState == 1 && s.ldReg == 0)
            { iCurPage = b->page; iSmc = false; e = RunNative(b->native); iCurPage = 0xFFFF; iDbgNativeBlocks++; iDbgNativeInstr += e; }
        else e = ExecBlock(b);
        { done += e;
          iDbgBlocks++; iDbgBlockInstr += e;
          if (b->idleOk && iIdleSkip && !iBlockExact)
              {
              if (s.pc == b->pc && e == (r_u32)b->len && !iIrqCheck)
                  { if (IdleCheck(b) && done < count) { iDbgIdleSkips++; iDbgIdleInstr += count - done; done = count; } }   // lewati sisa irisan: keadaan identik
              else if (iIdleBlk == b) IdleReset();
              }
        }
        }
        if (iLinkEpoch == blockEpoch) { previous = b; previousEpoch = blockEpoch; }
        else { previous = 0; previousEpoch = 0; }
        }
    iInstrTotal += done;
    return done;
    }

// Dipanggil setiap kali blok kandidat (lompat ke diri sendiri) selesai satu iterasi. Bukti idle = SATU iterasi penuh meninggalkan semua register
// (r1..r31, HI, LO) persis sama. Memori tidak berubah (tanpa store); perangkat tidak maju di dalam irisan; maka iterasi berikutnya identik.
bool CR3000::IdleCheck(TBlock* b)
    {
    if (iIdleBlk != b) { iIdleBlk = b; iSpinCnt = 0; iSpinState = 0; }
    const r_u32* r = s.r;
    if (iSpinState != 0)
        {
        bool same = iSpinSnap[32] == s.hi && iSpinSnap[33] == s.lo && iSpinSnap[34] == s.ldReg && (s.ldReg == 0 || iSpinSnap[35] == s.ldVal);   // termasuk load tertunda (load di delay slot)
        for (int i = 1; same && i < 32; i++) if (iSpinSnap[i] != r[i]) same = false;
        if (same) { iSpinState = 2; return true; }
        iSpinState = 0; iSpinCnt = 0; return false;                 // register berubah: bukan idle (mis. loop penunda berhitung)
        }
    iSpinCnt++;
    if (iSpinCnt >= 4 && (iSpinCnt & (iSpinCnt - 1)) == 0)           // snapshot hanya pada iterasi ke-4, 8, 16, ...: murah untuk loop penunda
        { for (int i = 1; i < 32; i++) iSpinSnap[i] = r[i]; iSpinSnap[0] = 0; iSpinSnap[32] = s.hi; iSpinSnap[33] = s.lo; iSpinSnap[34] = s.ldReg; iSpinSnap[35] = s.ldVal; iSpinState = 1; }
    return false;
    }

// Salin persis semantik Execute() untuk instruksi yang dikompilasi. lr/lv = load tertunda dari instruksi sebelumnya.
#define WRG(idx, val) { r_u32 _i = (idx); if (_i) { r[_i] = (val); if (_i == lr) lr = 0; } }
#define LOADRG(idx, val) { r_u32 _i = (idx); if (_i) { s.ldReg = _i; s.ldVal = (val); } }
#define FAULT(code) { iDbgFault++; iCurPc = pc; iCurBd = delay; Exception(code); if (lr) r[lr] = lv; return (r_u32)(i + 1); }
#define AFTER_STORE { if ((iIrqCheck || iSmc) && i < n - 1) { if (lr) r[lr] = lv; s.pc = pc + 4; s.npc = pc + 8; s.inDelay = 0; iCurPage = 0xFFFF; return (r_u32)(i + 1); } }

r_u32 CR3000::ExecBlock(TBlock* b)
    {
    const TOp* o = (const TOp*)((const r_u8*)b + sizeof(TBlock));
    const int n = b->len; const bool hasBr = b->hasBranch != 0;
    r_u32* const r = s.r;
    r_u32 pc = b->pc, target = 0; bool taken = false;
    iCurPage = b->page; iSmc = false;
    for (int i = 0; i < n; i++, o++, pc += 4)
        {
        r_u32 lr = s.ldReg, lv = s.ldVal; s.ldReg = 0;
        const bool delay = hasBr && i == n - 1;
        switch (o->id)
            {
            case OP_SLL:  WRG(o->rd, r[o->rt] << o->imm); break;
            case OP_SRL:  WRG(o->rd, r[o->rt] >> o->imm); break;
            case OP_SRA:  WRG(o->rd, (r_u32)((r_s32)r[o->rt] >> o->imm)); break;
            case OP_SLLV: WRG(o->rd, r[o->rt] << (r[o->rs] & 31)); break;
            case OP_SRLV: WRG(o->rd, r[o->rt] >> (r[o->rs] & 31)); break;
            case OP_SRAV: WRG(o->rd, (r_u32)((r_s32)r[o->rt] >> (r[o->rs] & 31))); break;
            case OP_MFHI: WRG(o->rd, s.hi); break;
            case OP_MTHI: s.hi = r[o->rs]; break;
            case OP_MFLO: WRG(o->rd, s.lo); break;
            case OP_MTLO: s.lo = r[o->rs]; break;
            case OP_MULT: { r_s64 p = (r_s64)(r_s32)r[o->rs] * (r_s64)(r_s32)r[o->rt]; s.lo = (r_u32)p; s.hi = (r_u32)((r_u64)p >> 32); } break;
            case OP_MULTU: { r_u64 p = (r_u64)r[o->rs] * (r_u64)r[o->rt]; s.lo = (r_u32)p; s.hi = (r_u32)(p >> 32); } break;
            case OP_DIV: { r_s32 nn = (r_s32)r[o->rs], d = (r_s32)r[o->rt];
                if (d == 0) { s.lo = (nn < 0) ? 1u : 0xFFFFFFFFu; s.hi = (r_u32)nn; }
                else if ((r_u32)nn == 0x80000000u && d == -1) { s.lo = 0x80000000u; s.hi = 0; }
                else { s.lo = (r_u32)(nn / d); s.hi = (r_u32)(nn % d); } } break;
            case OP_DIVU: { r_u32 nn = r[o->rs], d = r[o->rt]; if (d == 0) { s.lo = 0xFFFFFFFFu; s.hi = nn; } else { s.lo = nn / d; s.hi = nn % d; } } break;
            case OP_ADD: { r_u32 a = r[o->rs], c = r[o->rt], v = a + c; if ((~(a ^ c) & (a ^ v)) & 0x80000000u) FAULT(12) WRG(o->rd, v); } break;
            case OP_ADDU: WRG(o->rd, r[o->rs] + r[o->rt]); break;
            case OP_SUB: { r_u32 a = r[o->rs], c = r[o->rt], v = a - c; if (((a ^ c) & (a ^ v)) & 0x80000000u) FAULT(12) WRG(o->rd, v); } break;
            case OP_SUBU: WRG(o->rd, r[o->rs] - r[o->rt]); break;
            case OP_AND:  WRG(o->rd, r[o->rs] & r[o->rt]); break;
            case OP_OR:   WRG(o->rd, r[o->rs] | r[o->rt]); break;
            case OP_XOR:  WRG(o->rd, r[o->rs] ^ r[o->rt]); break;
            case OP_NOR:  WRG(o->rd, ~(r[o->rs] | r[o->rt])); break;
            case OP_SLT:  WRG(o->rd, (r_s32)r[o->rs] < (r_s32)r[o->rt] ? 1u : 0u); break;
            case OP_SLTU: WRG(o->rd, r[o->rs] < r[o->rt] ? 1u : 0u); break;
            case OP_ADDI: { r_u32 a = r[o->rs], c = o->imm, v = a + c; if ((~(a ^ c) & (a ^ v)) & 0x80000000u) FAULT(12) WRG(o->rt, v); } break;
            case OP_ADDIU: WRG(o->rt, r[o->rs] + o->imm); break;
            case OP_SLTI:  WRG(o->rt, (r_s32)r[o->rs] < (r_s32)o->imm ? 1u : 0u); break;
            case OP_SLTIU: WRG(o->rt, r[o->rs] < o->imm ? 1u : 0u); break;
            case OP_ANDI: WRG(o->rt, r[o->rs] & o->imm); break;
            case OP_ORI:  WRG(o->rt, r[o->rs] | o->imm); break;
            case OP_XORI: WRG(o->rt, r[o->rs] ^ o->imm); break;
            case OP_LUI:  WRG(o->rt, o->imm); break;
            case OP_LB:  { r_u32 a = r[o->rs] + o->imm; LOADRG(o->rt, (r_u32)(r_s32)(r_s8)Ld8(a)); } break;
            case OP_LBU: { r_u32 a = r[o->rs] + o->imm; LOADRG(o->rt, Ld8(a)); } break;
            case OP_LH:  { r_u32 a = r[o->rs] + o->imm; if (a & 1) { s.cop0[8] = a; FAULT(4) } LOADRG(o->rt, SExt16(Ld16(a))); } break;
            case OP_LHU: { r_u32 a = r[o->rs] + o->imm; if (a & 1) { s.cop0[8] = a; FAULT(4) } LOADRG(o->rt, Ld16(a)); } break;
            case OP_LW:  { r_u32 a = r[o->rs] + o->imm; if (a & 3) { s.cop0[8] = a; FAULT(4) } LOADRG(o->rt, Ld32(a)); } break;
            case OP_SB:  { r_u32 a = r[o->rs] + o->imm; St8(a, r[o->rt] & 0xFF); AFTER_STORE } break;
            case OP_SH:  { r_u32 a = r[o->rs] + o->imm; if (a & 1) { s.cop0[8] = a; FAULT(5) } St16(a, r[o->rt] & 0xFFFF); AFTER_STORE } break;
            case OP_SW:  { r_u32 a = r[o->rs] + o->imm; if (a & 3) { s.cop0[8] = a; FAULT(5) } St32(a, r[o->rt]); AFTER_STORE } break;
            case OP_BEQ:  taken = r[o->rs] == r[o->rt]; target = pc + 4 + o->imm; break;
            case OP_BNE:  taken = r[o->rs] != r[o->rt]; target = pc + 4 + o->imm; break;
            case OP_BLEZ: taken = (r_s32)r[o->rs] <= 0; target = pc + 4 + o->imm; break;
            case OP_BGTZ: taken = (r_s32)r[o->rs] > 0;  target = pc + 4 + o->imm; break;
            case OP_REGIMM: { r_s32 v = (r_s32)r[o->rs]; const bool take = (o->rt & 1) ? (v >= 0) : (v < 0); if (o->rt & 0x10) WRG(31, pc + 8); taken = take; target = pc + 4 + o->imm; } break;
            case OP_J:   taken = true; target = ((pc + 4) & 0xF0000000u) | o->imm; break;
            case OP_JAL: taken = true; target = ((pc + 4) & 0xF0000000u) | o->imm; WRG(31, pc + 8); break;
            case OP_JR:  taken = true; target = r[o->rs]; break;
            case OP_JALR: { r_u32 t = r[o->rs]; WRG(o->rd, pc + 8); taken = true; target = t; } break;
            default:                                                                   // OP_FB: lewat Execute()
                {
                iCurPc = pc; iCurBd = delay; iFaulted = false;
                s.pc = pc + 4; s.npc = pc + 8;
                iLr = lr; iLv = lv;
                Execute(o->imm);
                lr = iLr;
                if (iFaulted) { if (lr) r[lr] = lv; iCurPage = 0xFFFF; return (r_u32)(i + 1); }
                AFTER_STORE
                }
                break;
            }
        if (lr) r[lr] = lv;                              // load tertunda berlaku setelah instruksi ini
        }
    r[0] = 0;
    s.pc = (hasBr && taken) ? target : pc; s.npc = s.pc + 4; s.inDelay = 0;
    iCurPage = 0xFFFF;
    return (r_u32)n;
    }

typedef r_u32 (*TNativeFn)(CR3000*, TR3000State*, r_u8*, CR3000::TBlock**);
r_u32 CR3000::RunNative(const r_u32* code)
    {
    if (iNativeHook) return iNativeHook(code, this);
    return ((TNativeFn)(const void*)code)(this, &s, iRam, iPageHead);
    }
