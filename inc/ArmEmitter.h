// Clean-room ARM32 instruction emitter for the N-PSX MIPS dynarec.
// Emits ARM-state words into caller-owned memory; it does not allocate or execute code.
#ifndef NPSX_ARM_EMITTER_H
#define NPSX_ARM_EMITTER_H

typedef unsigned int TArmWord;
typedef unsigned int TArmSize;

class CArmEmitter
    {
public:
    enum { KCondEQ=0x0, KCondNE=0x1, KCondCS=0x2, KCondCC=0x3,
           KCondMI=0x4, KCondPL=0x5, KCondVS=0x6, KCondVC=0x7,
           KCondHI=0x8, KCondLS=0x9, KCondGE=0xA, KCondLT=0xB,
           KCondGT=0xC, KCondLE=0xD, KCondAL=0xE };
    CArmEmitter(TArmWord* aBuffer, TArmSize aCapacity);
    void Reset();
    TArmSize Size() const { return iUsed; }
    TArmSize Capacity() const { return iCapacity; }
    bool Good() const { return iGood; }
    bool EmitMovImm(unsigned aRd, TArmWord aValue, unsigned aCond=KCondAL);
    bool EmitMovReg(unsigned aRd, unsigned aRm, unsigned aCond=KCondAL);
    bool EmitData(unsigned aOpcode, unsigned aRd, unsigned aRn, unsigned aRm, unsigned aCond=KCondAL);
    bool EmitCmpReg(unsigned aRn, unsigned aRm, unsigned aCond=KCondAL);
    // Emit a supported MIPS-I SPECIAL ALU instruction. Host registers must be r0-r12;
    // caller owns guest-register mapping and guarantees the mapped $zero register is zero.
    // aTempHost is a scratch register for variable shifts and must not alias aRtHost.
    bool EmitMipsAlu(TArmWord aMips, unsigned aRdHost, unsigned aRsHost, unsigned aRtHost, unsigned aTempHost);
    // Emit selected MIPS-I immediate ALU instructions. aTempHost must not alias aRsHost
    // for operations that read Rs; it may alias Rd. LUI does not read Rs.
    bool EmitMipsImmediate(TArmWord aMips, unsigned aRdHost, unsigned aRsHost, unsigned aTempHost);
    bool EmitBranch(unsigned aCond, TArmSize& aPatchWord);
    bool PatchBranch(TArmSize aPatchWord, TArmSize aTargetWord);
private:
    bool Put(TArmWord aWord);
    bool ValidReg(unsigned aReg) const { return aReg < 16; }
    TArmWord* iBuffer;
    TArmSize iCapacity;
    TArmSize iUsed;
    bool iGood;
    };

#endif
