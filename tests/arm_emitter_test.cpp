#include "../inc/ArmEmitter.h"
#include <assert.h>
#include <stdio.h>

static TArmWord MipsSpecial(unsigned rs, unsigned rt, unsigned rd, unsigned sh, unsigned fn)
    {
    return (rs << 21) | (rt << 16) | (rd << 11) | (sh << 6) | fn;
    }


static TArmWord MipsImmediate(unsigned op, unsigned rs, unsigned rt, unsigned imm)
    {
    return (op << 26) | (rs << 21) | (rt << 16) | (imm & 0xFFFFu);
    }

static TArmWord Ror32(TArmWord value, unsigned shift)
    {
    shift &= 31;
    return shift ? ((value >> shift) | (value << (32 - shift))) : value;
    }

int main()
    {
    TArmWord code[64];
    CArmEmitter e(code, 16);

    // MOV r0,#1
    assert(e.EmitMovImm(0, 1));
    assert(e.Size() == 1 && code[0] == 0xE3A00001u);

    // An arbitrary 32-bit constant is reconstructed from ARM rotated immediates.
    e.Reset();
    assert(e.EmitMovImm(8, 0x12345678u));
    assert(e.Size() > 1);
    TArmWord rebuilt = 0;
    for (TArmSize i=1; i<e.Size(); ++i)
        {
        assert((code[i] & 0x0FE00000u) == 0x03800000u); // ORR immediate
        assert(((code[i] >> 16) & 15u) == 8u);
        assert(((code[i] >> 12) & 15u) == 8u);
        rebuilt |= Ror32(code[i] & 0xFFu, ((code[i] >> 8) & 15u) * 2u);
        }
    assert(rebuilt == 0x12345678u);

    // CMP r1,r2
    e.Reset();
    assert(e.EmitCmpReg(1, 2));
    assert(e.Size() == 1 && code[0] == 0xE1510002u);

    // Branch from word 0 to word 3: ARM PC is current+2, so imm24=1.
    e.Reset();
    TArmSize patch = 0;
    assert(e.EmitBranch(CArmEmitter::KCondAL, patch));
    assert(e.EmitMovImm(0, 0));
    assert(e.EmitMovImm(0, 0));
    assert(e.PatchBranch(patch, 3));
    assert(code[0] == 0xEA000001u);

    // MIPS SLLV: mask Rs to five bits, then use it as ARM register shift.
    e.Reset();
    assert(e.EmitMipsAlu(MipsSpecial(5, 6, 4, 0, 0x04), 4, 5, 6, 7));
    assert(e.Size() == 2);
    assert(code[0] == (0xE200001Fu | (7u << 12) | (5u << 16))); // AND r7,r5,#31
    assert(code[1] == (0xE1A00000u | (4u << 12) | (7u << 8) | 0x10u | 6u));

    // MIPS SRAV uses ARM ASR register form after the same five-bit mask.
    e.Reset();
    assert(e.EmitMipsAlu(MipsSpecial(5, 6, 4, 0, 0x07), 4, 5, 6, 7));
    assert(e.Size() == 2);
    assert((code[1] & 0x00000060u) == 0x00000040u); // ASR

    // MIPS rd=$zero must not emit a write.
    e.Reset();
    assert(e.EmitMipsAlu(MipsSpecial(1, 2, 0, 0, 0x21), 0, 1, 2, 3));
    assert(e.Size() == 0);

    // JR is not an ALU operation and must not be accepted just because rd is zero.
    assert(!e.EmitMipsAlu(MipsSpecial(1, 0, 0, 0, 0x08), 0, 1, 0, 3));

    // SLT uses signed LT condition; SLTU uses unsigned CC condition.
    e.Reset();
    assert(e.EmitMipsAlu(MipsSpecial(1, 2, 3, 0, 0x2A), 3, 1, 2, 4));
    assert(e.Size() == 3);
    assert((code[2] >> 28) == CArmEmitter::KCondLT);
    e.Reset();
    assert(e.EmitMipsAlu(MipsSpecial(1, 2, 3, 0, 0x2B), 3, 1, 2, 4));
    assert(e.Size() == 3);
    assert((code[2] >> 28) == CArmEmitter::KCondCC);


    // ADDIU sign-extends the immediate and performs wrapping addition.
    e.Reset();
    assert(e.EmitMipsImmediate(MipsImmediate(0x09, 1, 2, 0xFFFF), 2, 1, 3));
    assert(e.Size() >= 2);
    assert((code[e.Size()-1] & 0x0FE00000u) == 0x00800000u); // ARM ADD register

    // ANDI/ORI/XORI use zero-extended immediates.
    e.Reset();
    assert(e.EmitMipsImmediate(MipsImmediate(0x0C, 1, 2, 0x00FF), 2, 1, 3));
    assert((code[e.Size()-1] & 0x0FE00000u) == 0x00000000u); // ARM AND register
    e.Reset();
    assert(e.EmitMipsImmediate(MipsImmediate(0x0D, 1, 2, 0x1234), 2, 1, 3));
    assert((code[e.Size()-1] & 0x0FE00000u) == 0x01800000u); // ARM ORR register
    e.Reset();
    assert(e.EmitMipsImmediate(MipsImmediate(0x0E, 1, 2, 0x0055), 2, 1, 3));
    assert((code[e.Size()-1] & 0x0FE00000u) == 0x00200000u); // ARM EOR register

    // LUI places the immediate in the upper half and does not need Rs.
    e.Reset();
    assert(e.EmitMipsImmediate(MipsImmediate(0x0F, 0, 2, 0x1234), 2, 0, 3));
    assert(e.Size() >= 1);

    // SLTI and SLTIU use signed and unsigned ARM conditions respectively.
    e.Reset();
    assert(e.EmitMipsImmediate(MipsImmediate(0x0A, 1, 2, 0xFFFF), 2, 1, 3));
    assert((code[e.Size()-1] >> 28) == CArmEmitter::KCondLT);
    e.Reset();
    assert(e.EmitMipsImmediate(MipsImmediate(0x0B, 1, 2, 0xFFFF), 2, 1, 3));
    assert((code[e.Size()-1] >> 28) == CArmEmitter::KCondCC);

    // Reject ADDI because this backend does not yet implement MIPS overflow traps.
    e.Reset();
    assert(!e.EmitMipsImmediate(MipsImmediate(0x08, 1, 2, 1), 2, 1, 3));
    // Reject scratch/source aliasing when the operation reads Rs.
    e.Reset();
    assert(!e.EmitMipsImmediate(MipsImmediate(0x09, 1, 2, 1), 2, 1, 1));

    puts("ARM emitter tests passed");
    return 0;
    }
