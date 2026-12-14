// Bus PS1: menyambungkan CPU ke GPU, DMA, timer, SPU/CD-ROM/joypad (stub). C++ murni.
#ifndef PSXBUS_H
#define PSXBUS_H
#include "R3000.h"
#include "Gpu.h"
#include "Cdrom.h"
#include "Spu.h"
#include "Mdec.h"
#include "MemCard.h"

class CPsxBus : public CR3000, public ICdIrq
    {
public:
    CPsxBus();
    void  SetGpu(CGpu* aGpu) { iGpu = aGpu; }
    void  Reset();
    CCdrom& Cd() { return iCd; }
    CSpu&   Spu() { return iSpu; }
    CMdec&  Mdec() { return iMdec; }
    // Save/load state seluruh mesin (CPU, RAM, bus, CD-ROM, SPU, MDEC). GPU + VRAM disimpan oleh pemilik. Disc dan kartu memori TIDAK ikut.
    void    SaveState(CStateWriter& aW) const;
    bool    ValidateState(const CStateReader& aR) const;          // periksa semua bagian ada & ukurannya cocok SEBELUM memuat
    bool    LoadState(const CStateReader& aR);
    CMemCard& Card(int aSlot) { return iCard[aSlot & 1]; }
    int iDbgPad, iDbgCard[2], iDbgNoDev;                     // diagnosis: jumlah transaksi pad / kartu / tanpa perangkat
    void    SetCardPresent(int aSlot, bool aOn) { iCardPresent[aSlot & 1] = aOn; }
    void  CdIrq() { RaiseIrq(2); }              // IRQ2 = CD-ROM
    r_u32 RunTimed(r_u32 aInstrCount);          // jalankan CPU sambil memajukan waktu perangkat (CD-ROM)                              // reset CPU + register I/O (DPCR bawaan, dst.)
    void  SetPad(int aPad, r_u16 aMask) { if (aPad >= 0 && aPad < 2) iPad[aPad] = aMask; }   // bit: 0 Select,3 Start,4 Atas,5 Kanan,6 Bawah,7 Kiri,8 L2,9 R2,10 L1,11 R1,12 Segitiga,13 Lingkaran,14 Silang,15 Kotak; 1 = ditekan
protected:
    virtual r_u32 IoRead(r_u32 aPhys, int aSize);
    virtual void  IoWrite(r_u32 aPhys, r_u32 aVal, int aSize);
private:
    r_u32 Io32(r_u32 aOff) const;
    void  SetIo32(r_u32 aOff, r_u32 aVal);
    void  DmaRun(int aCh);
    void  DmaDone(int aCh);
    void  ServiceMdecOut();                     // salin keluaran MDEC ke RAM untuk DMA kanal 1 yang menunggu data
    void  TimersAdvance(r_u32 aCycles);
    r_u32 TimerRead(r_u32 aPhys);
    void  TimerWrite(r_u32 aPhys, r_u32 aVal);
    r_u32 JoyRead(r_u32 aPhys);
    void  JoyWrite(r_u32 aPhys, r_u32 aVal);
    void  JoyTransfer(r_u8 aTx);
    void  JoyAdvance(r_u32 aCycles);
    r_u32 RamWord(r_u32 aAddr) const { return *(const r_u32*)(iRam + (aAddr & 0x1FFFFC)); }
    void  SetRamWord(r_u32 aAddr, r_u32 aVal) { *(r_u32*)(iRam + (aAddr & 0x1FFFFC)) = aVal; InvalidateRam(aAddr & 0x1FFFFC, 4, KInvDma); }   // DMA ke RAM: buang blok kode yang tertimpa
    CGpu*  iGpu;
    CCdrom iCd;
    CSpu   iSpu;
    CMdec  iMdec;
    bool   iMdecOutOn; r_u32 iMdecOutAddr; r_s32 iMdecOutLeft, iMdecOutStep;   // DMA kanal 1 yang masih menunggu data
    struct TTimer { r_u32 cnt, target, mode, frac; bool armed, reached, wrapped; };
    TTimer iTmr[3];
    CMemCard iCard[2]; bool iCardPresent[2]; int iJoyDev;     // iJoyDev: 0 tak ada, 1 pad, 2 memory card
    r_u16  iPad[2];
    // SIO0 (joypad / memory card)
    r_u16  iJoyCtrl, iJoyMode, iJoyBaud; r_u8 iJoyRx; bool iJoyRxFull, iJoyIrq; int iPadStep;
    r_s32  iJoyTxCnt, iJoyAckCnt, iJoyAckPulse; r_u8 iJoyPendRx; bool iJoyPendAck, iJoyAckLvl;   // iJoyAckLvl: level /ACK (denyut singkat, terpisah dari flag IRQ)       // transfer byte butuh waktu; ACK datang sesudahnya
    };
#endif
