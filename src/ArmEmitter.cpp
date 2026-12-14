// Clean-room ARM-state encoder. ARMv5-compatible integer instructions only.
#include "ArmEmitter.h"

CArmEmitter::CArmEmitter(TArmWord* aBuffer, TArmSize aCapacity)
: iBuffer(aBuffer), iCapacity(aCapacity), iUsed(0), iGood(aBuffer != 0 && aCapacity != 0)
    {
    }

void CArmEmitter::Reset()
    {
    iUsed = 0;
    iGood = (iBuffer != 0 && iCapacity != 0);
    }

bool CArmEmitter::Put(TArmWord aWord)
    {
    if (!iGood || iUsed >= iCapacity) { iGood = false; return false; }
    iBuffer[iUsed++] = aWord;
    return true;
    }

// ARM data-processing immediate: imm8 rotated right by an even number of bits.
bool CArmEmitter::EmitMovImm(unsigned aRd, TArmWord aValue, unsigned aCond)
    {
    if (!ValidReg(aRd) || aCond > KCondAL) { iGood = false; return false; }
    for (unsigned rot=0; rot<16; ++rot)
        {
        const unsigned shift = rot * 2;
        const TArmWord candidate = (aValue << shift) | (aValue >> (32-shift == 32 ? 0 : 32-shift));
        if ((candidate & 0xFFFFFF00u) == 0)
            {
            const TArmWord imm = (rot << 8) | (candidate & 0xFFu);
            return Put((aCond<<28) | 0x03A00000u | (aRd<<12) | imm);
            }
        }

    // Any 32-bit value can be assembled from four rotated byte immediates.
    // Start with MOV rd,#0, then ORR each non-zero byte into its lane.
    if (!Put((aCond<<28) | 0x03A00000u | (aRd<<12))) return false;
    for (unsigned lane=0; lane<4; ++lane)
        {
        const unsigned shift = lane * 8;
        const TArmWord byte = (aValue >> shift) & 0xFFu;
        if (byte == 0) continue;
        const unsigned rot = ((32 - shift) & 31) / 2;
        const TArmWord imm = (rot << 8) | byte;
        if (!Put((aCond<<28) | 0x03800000u | (aRd<<16) | (aRd<<12) | imm)) return false;
        }
    return true;
    }

bool CArmEmitter::EmitMovReg(unsigned aRd, unsigned aRm, unsigned aCond)
    {
    if (!ValidReg(aRd) || !ValidReg(aRm) || aCond > KCondAL) { iGood = false; return false; }
    return Put((aCond<<28) | 0x01A00000u | (aRd<<12) | aRm);
    }

// aOpcode uses ARM data-processing opcode values (AND=0, EOR=1, SUB=2,
// ADD=4, CMP=10, ORR=12). This helper emits register Operand2.
bool CArmEmitter::EmitData(unsigned aOpcode, unsigned aRd, unsigned aRn, unsigned aRm, unsigned aCond)
    {
    if (aOpcode > 15 || !ValidReg(aRn) || !ValidReg(aRm) ||
        (aOpcode != 10 && !ValidReg(aRd)) || aCond > KCondAL)
        { iGood = false; return false; }
    const TArmWord rd = (aOpcode == 10) ? 0 : (aRd << 12);
    return Put((aCond<<28) | (aOpcode<<21) | (aOpcode == 10 ? 0x00100000u : 0u) | (aRn<<16) | rd | aRm);
    }

bool CArmEmitter::EmitCmpReg(unsigned aRn, unsigned aRm, unsigned aCond)
    {
    return EmitData(10, 0, aRn, aRm, aCond);
    }

// Emit a branch with a zero displacement; patch after target word is known.
bool CArmEmitter::EmitMipsImmediate(TArmWord aMips, unsigned aRdHost, unsigned aRsHost, unsigned aTempHost)
    {
    const unsigned op = aMips >> 26;
    const unsigned imm16 = aMips & 0xFFFFu;
    const bool readsRs = (op != 0x0F);
    switch (op)
        {
        case 0x09: // ADDIU
        case 0x0C: // ANDI
        case 0x0D: // ORI
        case 0x0E: // XORI
        case 0x0F: // LUI
        case 0x0A: // SLTI
        case 0x0B: // SLTIU
            break;
        default:
            return false;
        }
    if (aRdHost > 12 || aRsHost > 12 || aTempHost > 12)
        { iGood = false; return false; }
    if (readsRs && aTempHost == aRsHost)
        { iGood = false; return false; }
    // A write to guest $zero has no architectural effect. Validate opcode/registers first.
    if (((aMips >> 16) & 31u) == 0) return true;

    TArmWord value = imm16;
    if (op == 0x09 || op == 0x0A || op == 0x0B)
        value = (TArmWord)(int)(short)imm16; // sign-extended 16-bit immediate
    else if (op == 0x0F)
        value = imm16 << 16; // LUI

    if (op == 0x0F)
        return EmitMovImm(aRdHost, value);

    if (!EmitMovImm(aTempHost, value)) return false;
    switch (op)
        {
        case 0x09: // ADDIU: modulo-32-bit addition, no signed-overflow trap
            return EmitData(4, aRdHost, aRsHost, aTempHost);
        case 0x0C: // ANDI: zero-extended immediate
            return EmitData(0, aRdHost, aRsHost, aTempHost);
        case 0x0D: // ORI
            return EmitData(12, aRdHost, aRsHost, aTempHost);
        case 0x0E: // XORI
            return EmitData(1, aRdHost, aRsHost, aTempHost);
        case 0x0A: // SLTI: signed comparison
            if (!EmitCmpReg(aRsHost, aTempHost)) return false;
            if (!EmitMovImm(aRdHost, 0)) return false;
            return EmitMovImm(aRdHost, 1, KCondLT);
        case 0x0B: // SLTIU: unsigned comparison against sign-extended immediate bit pattern
            if (!EmitCmpReg(aRsHost, aTempHost)) return false;
            if (!EmitMovImm(aRdHost, 0)) return false;
            return EmitMovImm(aRdHost, 1, KCondCC);
        default:
            return false;
        }
    }

bool CArmEmitter::EmitBranch(unsigned aCond, TArmSize& aPatchWord)
    {
    if (aCond > KCondAL || !iGood || iUsed >= iCapacity) { iGood = false; return false; }
    aPatchWord = iUsed;
    return Put((aCond<<28) | 0x0A000000u);
    }

bool CArmEmitter::PatchBranch(TArmSize aPatchWord, TArmSize aTargetWord)
    {
    if (!iGood || aPatchWord >= iUsed || aTargetWord > iUsed) { iGood = false; return false; }
    const TArmWord old = iBuffer[aPatchWord];
    if ((old & 0x0E000000u) != 0x0A000000u) { iGood = false; return false; }
    const int offset = (int)aTargetWord - (int)aPatchWord - 2;
    if (offset < -0x800000 || offset > 0x7FFFFF) { iGood = false; return false; }
    iBuffer[aPatchWord] = (old & 0xFF000000u) | ((TArmWord)offset & 0x00FFFFFFu);
    return true;
    }

bool CArmEmitter::EmitMipsAlu(TArmWord aMips, unsigned aRdHost, unsigned aRsHost, unsigned aRtHost, unsigned aTempHost)
    {
    if ((aMips >> 26) != 0) return false;
    const unsigned funct = aMips & 63;
    const unsigned sh = (aMips >> 6) & 31;
    // r13-r15 are reserved for stack, link and program counter by the generated-code ABI.
    if (aRdHost > 12 || aRsHost > 12 || aRtHost > 12 || aTempHost > 12)
        { iGood = false; return false; }
    // Accept only operations this helper actually translates. In particular, do not
    // swallow control-flow instructions such as JR merely because their rd field is zero.
    switch (funct)
        {
        case 0x21: case 0x23: case 0x24: case 0x25: case 0x26: case 0x27:
        case 0x2A: case 0x2B: case 0x00: case 0x02: case 0x03:
        case 0x04: case 0x06: case 0x07: break;
        default: return false;
        }
    // MIPS register zero is supplied by the caller as a permanently zero host register.
    if (((aMips >> 11) & 31) == 0) return true;
    switch (funct)
        {
        case 0x21: return EmitData(4, aRdHost, aRsHost, aRtHost); // ADDU
        case 0x23: return EmitData(2, aRdHost, aRsHost, aRtHost); // SUBU
        case 0x24: return EmitData(0, aRdHost, aRsHost, aRtHost); // AND
        case 0x25: return EmitData(12, aRdHost, aRsHost, aRtHost); // OR
        case 0x26: return EmitData(1, aRdHost, aRsHost, aRtHost); // XOR
        case 0x2A: // SLT: signed comparison
            if (!EmitCmpReg(aRsHost, aRtHost)) return false;
            if (!EmitMovImm(aRdHost, 0)) return false;
            return EmitMovImm(aRdHost, 1, KCondLT);
        case 0x2B: // SLTU: unsigned comparison
            if (!EmitCmpReg(aRsHost, aRtHost)) return false;
            if (!EmitMovImm(aRdHost, 0)) return false;
            return EmitMovImm(aRdHost, 1, KCondCC);
        case 0x27: // NOR rd,rs,rt = MVN rd,(rs OR rt)
            if (!EmitData(12, aRdHost, aRsHost, aRtHost)) return false;
            return Put(0xE1E00000u | (aRdHost << 12) | aRdHost);
        case 0x00: // SLL rd,rt,sh
        case 0x02: // SRL
        case 0x03: // SRA
            {
            const unsigned type = (funct == 0x00) ? 0 : ((funct == 0x02) ? 1 : 2);
            const TArmWord shift = (sh << 7) | (type << 5);
            return Put(0xE1A00000u | (aRdHost << 12) | shift | aRtHost);
            }
        case 0x04: // SLLV
        case 0x06: // SRLV
        case 0x07: // SRAV
            {
            const unsigned type = (funct == 0x04) ? 0 : ((funct == 0x06) ? 1 : 2);
            // MIPS variable shifts use only the low five bits of Rs. ARM register
            // shifts consume the low eight bits, so mask into a scratch first.
            // The scratch may alias rd or rs, but must not destroy the value in rt.
            if (aTempHost == aRtHost) { iGood = false; return false; }
            if (!Put(0xE200001Fu | (aTempHost << 12) | (aRsHost << 16))) return false; // AND temp,rs,#31
            const TArmWord operand = (aTempHost << 8) | 0x10u | (type << 5) | aRtHost;
            return Put(0xE1A00000u | (aRdHost << 12) | operand);
            }
        default:
            return false;
        }
    }
