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
        if ((candidate & 0xFFFFFF00u) == 0 && ((candidate >> 0) & 0xFFu) == (aValue >> (32-shift == 32 ? 0 : 32-shift)))
            {
            const TArmWord imm = (rot << 8) | (candidate & 0xFFu);
            return Put((aCond<<28) | 0x03A00000u | (aRd<<12) | imm);
            }
        }
    iGood = false;
    return false;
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
    return Put((aCond<<28) | (aOpcode<<21) | 0x00000000u | (aRn<<16) | rd | aRm);
    }

bool CArmEmitter::EmitCmpReg(unsigned aRn, unsigned aRm, unsigned aCond)
    {
    return EmitData(10, 0, aRn, aRm, aCond);
    }

// Emit a branch with a zero displacement; patch after target word is known.
bool CArmEmitter::EmitBranch(unsigned aCond, TArmSize& aPatchWord)
    {
    if (aCond > KCondAL || !iGood || iUsed >= iCapacity) { iGood = false; return false; }
    aPatchWord = iUsed;
    return Put((aCond<<28) | 0x0A000000u);
    }

bool CArmEmitter::PatchBranch(TArmSize aPatchWord, TArmSize aTargetWord)
    {
    if (!iGood || aPatchWord >= iUsed || aTargetWord >= iUsed) { iGood = false; return false; }
    const TArmWord old = iBuffer[aPatchWord];
    if ((old & 0x0E000000u) != 0x0A000000u) { iGood = false; return false; }
    const int offset = (int)aTargetWord - (int)aPatchWord - 2;
    if (offset < -0x800000 || offset > 0x7FFFFF) { iGood = false; return false; }
    iBuffer[aPatchWord] = (old & 0xFF000000u) | ((TArmWord)offset & 0x00FFFFFFu);
    return true;
    }
