// Kontroler CD-ROM PS1 + pembaca citra disc (.cue/.bin/.iso). C++ murni.
#ifndef CDROM_H
#define CDROM_H
#include "R3000.h"
#include "StateIO.h"

// Sumber byte untuk citra disc (di Symbian dibungkus RFile; di PC bisa memori/FILE)
class IFileReader
    {
public:
    virtual ~IFileReader() {}
    virtual bool   Read(r_u32 aOffset, r_u8* aBuf, r_u32 aLen) = 0;
    virtual r_u32  Size() = 0;
    };

struct TCueInfo { char file[260]; int sectorSize; int tracks; };
bool ParseCue(const char* aText, int aLen, TCueInfo& aOut);   // ambil FILE, ukuran sektor track 1, jumlah TRACK

// Citra disc satu berkas. Sektor 2352 mentah dikembalikan seragam (untuk 2048/2336 dibuatkan sync + header).
class CDisc
    {
public:
    CDisc(IFileReader* aReader, int aSectorSize, int aTracks);
    int  SectorCount() const;                       // jumlah sektor dalam berkas
    int  Tracks() const { return iTracks; }
    bool ReadSector(int aAbsLba, r_u8* aOut2352);   // aAbsLba termasuk 150 sektor lead-in (MSF 00:02:00 = 150)
private:
    IFileReader* iReader; int iSectorSize; int iTracks;
    };

class ICdIrq { public: virtual ~ICdIrq() {} virtual void CdIrq() = 0; };

class CCdrom
    {
public:
    CCdrom();
    void  SetIrq(ICdIrq* aIrq) { iIrq = aIrq; }
    void  Reset();                                  // reset kontroler (disc tetap terpasang)
    void  InsertDisc(CDisc* aDisc);                 // pemanggil memiliki disc; NULL = tidak ada disc
    void  SetRegion(const char* a4) { for (int i = 0; i < 4; i++) iRegion[i] = a4[i]; }   // "SCEA", "SCEE", "SCEI"
    void  SetSpeedDiv(int aDiv) { iSpeedDiv = aDiv < 1 ? 1 : aDiv; }                      // percepat jeda (1 = waktu asli)
    r_u32 ReadReg(int aReg, int aSize);             // 0x1F801800 + aReg
    void  WriteReg(int aReg, r_u32 aVal);
    void  Advance(r_u32 aCycles);                   // majukan waktu (satuan siklus CPU)
    r_u32 ReadDataWord();                           // untuk DMA kanal 3
    void  SaveState(CStateWriter& aW) const;
    bool  LoadState(const CStateReader& aR);        // disc & sink IRQ tetap yang terpasang (tidak ikut state)
    // statistik untuk diagnosis (tidak memengaruhi emulasi)
    int   iDbgCmd[64]; int iDbgSectors; int iDbgLastCmd; int iDbgLastLoc;
private:
    struct TEvt { r_s32 delay; r_u8 intNum; r_u8 len; bool first; r_u8 resp[16]; };
    void  Command(r_u8 aCmd);
    void  Queue(r_s32 aDelay, r_u8 aInt, const r_u8* aResp, int aLen, bool aFirst);
    void  Deliver(const TEvt& e);
    void  ProduceSector();
    void  Raise();
    r_u8  Stat() const;
    r_u8  ReadDataByte();
    r_u32 Period() const;

    CDisc* iDisc; ICdIrq* iIrq;
    int   iIndex; r_u8 iIntEnable, iIntFlag;
    r_u8  iParam[16]; int iParamCount;
    r_u8  iResp[16]; int iRespLen, iRespPos;
    TEvt  iEvt[8]; int iEvtCount;
    bool  iMotor, iReading, iBusy, iHaveLoc, iSectorReady, iPlaying;   // iPlaying: putar audio CD (tanpa keluaran suara)
    int   iPlayLba;
    r_u8  iMode, iFileFilter, iChanFilter;
    int   iLoc, iReadLba; r_s32 iReadCountdown;
    r_u8  iSector[2352]; int iDataOff, iDataLen, iDataPos;
    char  iRegion[4]; int iSpeedDiv;
    };
#endif
