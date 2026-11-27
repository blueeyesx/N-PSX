// Memory card PS1 (128 KB = 1024 sektor x 128 byte) dan protokol serialnya lewat SIO0. C++ murni.
// Format berkas: gambar mentah 131.072 byte (.mcr / .mcd), kompatibel dengan emulator lain.
#ifndef MEMCARD_H
#define MEMCARD_H
#include "R3000.h"

class CMemCard
    {
public:
    enum { KSize = 128 * 1024, KSectors = 1024 };
    CMemCard();
    void  Format();                                   // kartu kosong terformat (header "MC", direktori kosong)
    bool  Load(const r_u8* aData, r_u32 aLen);        // aLen harus 131.072; mengembalikan false bila salah ukuran
    const r_u8* Data() const { return iData; }
    bool  Dirty() const { return iDirty; }
    void  ClearDirty() { iDirty = false; }
    void  Reset() { iStep = 0; }                      // dipanggil saat /JOY dilepas: transaksi baru
    r_u8  Transfer(r_u8 aTx, bool& aAck);             // satu byte pertukaran SIO; aAck=false pada byte terakhir
private:
    r_u8  iData[KSize];
    bool  iDirty;
    r_u8  iFlag;                                      // bit3 = kartu baru (belum ditulis sejak dihidupkan)
    int   iStep; r_u8 iCmd; r_u32 iSector; r_u8 iMsb, iLsb, iChk, iPrev, iStatus; r_u8 iBuf[128];
    };
#endif
