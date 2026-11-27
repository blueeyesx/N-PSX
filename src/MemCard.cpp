#include "MemCard.h"

CMemCard::CMemCard() : iDirty(false), iFlag(0x08), iStep(0), iCmd(0), iSector(0), iMsb(0), iLsb(0), iChk(0), iPrev(0), iStatus(0)
    { Format(); iDirty = false; }

static void FrameChecksum(r_u8* f) { r_u8 c = 0; for (int i = 0; i < 127; i++) c ^= f[i]; f[127] = c; }

void CMemCard::Format()
    {
    for (int i = 0; i < KSize; i++) iData[i] = 0;
    iData[0] = 'M'; iData[1] = 'C'; FrameChecksum(iData);                                   // frame 0: header
    for (int s = 1; s <= 15; s++)                                                           // frame 1..15: direktori, semua blok bebas
        { r_u8* f = iData + s * 128; f[0] = 0xA0; f[8] = 0xFF; f[9] = 0xFF; FrameChecksum(f); }
    for (int s = 16; s <= 35; s++)                                                          // frame 16..35: daftar sektor rusak (kosong)
        { r_u8* f = iData + s * 128; f[0] = f[1] = f[2] = f[3] = 0xFF; FrameChecksum(f); }
    for (int i = 0; i < 128; i++) iData[63 * 128 + i] = iData[i];                           // frame 63: salinan header (tes tulis)
    iFlag = 0x08; iDirty = true; iStep = 0;
    }

bool CMemCard::Load(const r_u8* d, r_u32 len)
    {
    if (len != (r_u32)KSize) return false;
    for (int i = 0; i < KSize; i++) iData[i] = d[i];
    iFlag = 0x08; iDirty = false; iStep = 0;
    return true;
    }

r_u8 CMemCard::Transfer(r_u8 tx, bool& ack)
    {
    ack = true;
    if (iStep == 0) { iStep = 1; return 0xFF; }                                              // 0x81: alamat kartu (balasan hi-z)
    if (iStep == 1)
        {
        iCmd = tx;
        if (tx == 0x52 || tx == 0x57 || tx == 0x53) { iStep = 2; return iFlag; }            // R, W, S -> balas FLAG
        ack = false; iStep = 1000; return 0xFF;                                              // perintah tak dikenal
        }
    if (iStep >= 1000) { ack = false; return 0xFF; }
    const int i = iStep - 2; iStep++;
    r_u8 rx = 0xFF;
    switch (iCmd)
        {
        case 0x53:                                                                           // Get ID
            { static const r_u8 id[8] = { 0x5A, 0x5D, 0x5C, 0x5D, 0x04, 0x00, 0x00, 0x80 }; rx = id[i]; if (i == 7) { ack = false; iStep = 1000; } }
            break;
        case 0x52:                                                                           // Read sektor
            if (i == 0) rx = 0x5A;
            else if (i == 1) rx = 0x5D;
            else if (i == 2) { iMsb = tx; rx = 0x00; }
            else if (i == 3) { iLsb = tx; iSector = ((r_u32)iMsb << 8) | iLsb; rx = iMsb; }
            else if (i == 4) rx = 0x5C;
            else if (i == 5) rx = 0x5D;
            else if (i == 6) rx = (iSector < (r_u32)KSectors) ? iMsb : 0xFF;
            else if (i == 7)
                {
                if (iSector >= (r_u32)KSectors) { rx = 0xFF; ack = false; iStep = 1000; }    // sektor tidak valid: berhenti
                else { rx = iLsb; iChk = iMsb ^ iLsb; }
                }
            else if (i >= 8 && i < 136) { rx = iData[iSector * 128 + (i - 8)]; iChk ^= rx; }
            else if (i == 136) rx = iChk;
            else { rx = 0x47; ack = false; iStep = 1000; }                                   // 'G' = baik
            break;
        case 0x57:                                                                           // Write sektor
            if (i == 0) rx = 0x5A;
            else if (i == 1) rx = 0x5D;
            else if (i == 2) { iMsb = tx; rx = 0x00; }
            else if (i == 3) { iLsb = tx; iSector = ((r_u32)iMsb << 8) | iLsb; rx = iMsb; iChk = iMsb ^ iLsb; iPrev = iLsb; }
            else if (i >= 4 && i < 132) { iBuf[i - 4] = tx; iChk ^= tx; rx = iPrev; iPrev = tx; }   // balasan = byte sebelumnya
            else if (i == 132)                                                               // checksum dari host
                {
                rx = iPrev;
                if (iSector >= (r_u32)KSectors) iStatus = 0xFF;
                else if (tx != iChk) iStatus = 0x4E;
                else
                    {
                    for (int k = 0; k < 128; k++) iData[iSector * 128 + k] = iBuf[k];
                    iFlag &= (r_u8)~0x08; iDirty = true; iStatus = 0x47;
                    }
                }
            else if (i == 133) rx = 0x5C;
            else if (i == 134) rx = 0x5D;
            else { rx = iStatus; ack = false; iStep = 1000; }
            break;
        default: break;
        }
    return rx;
    }
