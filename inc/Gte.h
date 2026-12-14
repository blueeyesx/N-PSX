// GTE (COP2) PS1: transformasi 3D, pencahayaan, depth cue. C++ murni, bekerja pada array register milik CPU.
#ifndef GTE_H
#define GTE_H
#include "R3000.h"

class CGte
    {
public:
    CGte(r_u32* aData32, r_u32* aCtrl32);
    r_u32 ReadData(int aReg);
    void  WriteData(int aReg, r_u32 aVal);
    r_u32 ReadCtrl(int aReg);
    void  WriteCtrl(int aReg, r_u32 aVal);
    void  Execute(r_u32 aCmd);                  // kata perintah COP2 (bit 0-5 = opcode)
private:
    typedef r_s32 TMat[3][3];
    r_s64 A(int aN, r_s64 aV);                  // cek overflow MAC1..3 (44 bit)
    r_s64 A0(r_s64 aV);                         // cek overflow MAC0 (32 bit)
    r_s32 SatIr(int aN, r_s32 aV, bool aLm);    // IR1..3 dengan flag
    void  SetMac(int aN, r_s64 aAcc, int aShift);
    void  SetIrFromMac(int aN, bool aLm);
    void  GetMatrix(int aSel, TMat& aM);
    void  GetVector(int aSel, r_s32* aV);
    void  GetTrans(int aSel, r_s32* aT);
    void  MulMatVec(const TMat& aM, const r_s32* aV, const r_s32* aT, bool aFarBug, int aSf, bool aLm);
    void  PushColor();
    void  PushSz(r_u32 aSz);
    void  PushSxy(r_s32 aX, r_s32 aY);
    r_u32 Divide(r_u32 aH, r_u32 aSz3);
    void  Rtps(int aVec, int aSf, bool aLm);
    void  RtpsPrepared(int aVec, int aSf, bool aLm, const TMat& aM, const r_s32* aT);
    void  Interp(r_s64 aT1, r_s64 aT2, r_s64 aT3, int aSf, bool aLm);
    void  LightStep1(int aVec, int aSf, bool aLm);
    void  LightStep2(int aSf, bool aLm);
    void  ColorMul(int aSf, bool aLm);          // (RGB * IR) << 4 -> MAC/IR + push warna (tanpa depth cue)
    void  ColorDepth(int aSf, bool aLm);        // (RGB * IR) << 4 lalu interpolasi ke far color
    r_u32* d; r_u32* c;
    r_u8 iUnr[0x101];
    };
#endif
