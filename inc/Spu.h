// SPU PS1: 24 voice ADPCM, envelope ADSR, volume, pitch, RAM suara 512 KB, DMA kanal 4. C++ murni.
// Belum ada: reverb, modulasi pitch, noise, audio CD/XA, sweep volume penuh, interpolasi Gaussian (dipakai linear).
#ifndef SPU_H
#define SPU_H
#include "R3000.h"
#include "StateIO.h"

class CSpu
    {
public:
    CSpu();
    ~CSpu();
    void  Reset();
    r_u32 Read(r_u32 aOff, int aSize);                 // aOff: 0..0x1FF dari 0x1F801C00
    void  Write(r_u32 aOff, r_u32 aVal, int aSize);
    void  Advance(r_u32 aCycles);                      // 1 sampel per 768 siklus CPU (44.100 Hz)
    void  DmaWrite(r_u32 aWord);                       // RAM -> SPU (kanal 4)
    r_u32 DmaRead();                                   // SPU -> RAM
    bool  TakeIrq() { bool v = iIrqPending; iIrqPending = false; return v; }   // true = naikkan IRQ9
    int   ReadSamples(r_s16* aOut, int aFrames);       // stereo interleaved; kembalikan jumlah frame yang tersedia
    int   Buffered() const;
    r_u8* Ram() { return iRam; }
    void  SaveState(CStateWriter& aW) const;
    bool  LoadState(const CStateReader& aR);
    // untuk uji: dekode satu blok ADPCM 16 byte -> 28 sampel
    static void DecodeBlock(const r_u8* aBlock, r_s32& aOld, r_s32& aOlder, r_s16* aOut28);

private:
    struct TVoice
        {
        bool  on; int phase;                           // 0 mati, 1 attack, 2 decay, 3 sustain, 4 release
        r_u32 addr, nextAddr, repeat; bool stopAfter;
        r_u32 counter; r_s16 s0, s1; r_s16 blk[28]; int idx;
        r_s32 old, older, level; int envCnt;
        };
    void  KeyOn(int v);
    void  KeyOff(int v);
    void  FetchBlock(TVoice& v);
    void  Envelope(int n, TVoice& v);
    void  Mix(r_s16& l, r_s16& r);
    void  CheckIrq(r_u32 aAddr, r_u32 aLen);
    void  Push(r_s16 l, r_s16 r);
    static r_s32 Vol(r_u32 v) { return (r_s32)(r_s16)(v << 1); }   // volume tetap 15-bit; mode sweep didekati sebagai tetap

    r_u8* iRam;
    r_u16 iReg[0x100];                                 // register 0x1F801C00..0x1F801DFF (per halfword)
    TVoice iVoice[24];
    r_u32 iEndx, iXferAddr; bool iIrqPending, iIrqFlag;
    r_u32 iAcc;
    r_s16* iRing; int iHead, iTail;                    // buffer cincin frame stereo
    };
#endif
