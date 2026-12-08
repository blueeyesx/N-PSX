#include "Cdrom.h"
#ifdef NPSX_CD_TRACE
#include <stdio.h>
extern int gCdTrace;
#endif

static inline r_u8 ToBcd(int n) { return (r_u8)(((n / 10) << 4) | (n % 10)); }
static inline int  FromBcd(r_u8 b) { return (b >> 4) * 10 + (b & 15); }
static void LbaToMsf(int lba, r_u8* out) { if (lba < 0) lba = 0; out[0] = ToBcd(lba / 4500); out[1] = ToBcd((lba / 75) % 60); out[2] = ToBcd(lba % 75); }

// ---------------- CUE ----------------
static bool StartsWith(const char* s, const char* p) { while (*p) { if (*s != *p) return false; s++; p++; } return true; }

bool ParseCue(const char* t, int len, TCueInfo& out)
    {
    out.file[0] = 0; out.sectorSize = 2352; out.tracks = 0;
    bool gotFirst = false;
    for (int i = 0; i < len;)
        {
        while (i < len && (t[i] == ' ' || t[i] == '\t')) i++;
        const char* line = t + i; int j = i; while (j < len && t[j] != '\n' && t[j] != '\r') j++;
        int ll = j - i;
        if (ll > 5 && StartsWith(line, "FILE") && !out.file[0])
            {
            const char* q = line + 4; while (*q == ' ') q++;
            int n = 0;
            if (*q == '"') { q++; while (q < t + j && *q != '"' && n < 259) out.file[n++] = *q++; }
            else { while (q < t + j && *q != ' ' && n < 259) out.file[n++] = *q++; }
            out.file[n] = 0;
            }
        else if (ll > 6 && StartsWith(line, "TRACK"))
            {
            out.tracks++;
            if (!gotFirst)
                {
                gotFirst = true;
                for (int k = 5; k + 4 < ll; k++)
                    {
                    if (StartsWith(line + k, "/2048")) { out.sectorSize = 2048; break; }
                    if (StartsWith(line + k, "/2336")) { out.sectorSize = 2336; break; }
                    if (StartsWith(line + k, "/2352")) { out.sectorSize = 2352; break; }
                    }
                }
            }
        i = j; while (i < len && (t[i] == '\n' || t[i] == '\r')) i++;
        }
    return out.file[0] != 0 && out.tracks > 0;
    }

// ---------------- CDisc ----------------
CDisc::CDisc(IFileReader* r, int sz, int tracks) : iReader(r), iSectorSize(sz), iTracks(tracks < 1 ? 1 : tracks) {}
int CDisc::SectorCount() const { return (int)(iReader->Size() / (r_u32)iSectorSize); }

bool CDisc::ReadSector(int abs, r_u8* out)
    {
    for (int i = 0; i < 2352; i++) out[i] = 0;
    int fs = abs - 150;
    if (fs < 0) return true;                                  // lead-in: sektor kosong
    if (fs >= SectorCount()) return false;
    if (iSectorSize == 2352) return iReader->Read((r_u32)fs * 2352u, out, 2352);
    out[0] = 0; for (int i = 1; i <= 10; i++) out[i] = 0xFF; out[11] = 0;   // sync
    LbaToMsf(abs, out + 12); out[15] = 2;                                   // header: mode 2
    if (iSectorSize == 2048)
        {
        out[18] = 0x08; out[22] = 0x08;                                     // subheader form 1 (2x)
        return iReader->Read((r_u32)fs * 2048u, out + 24, 2048);
        }
    return iReader->Read((r_u32)fs * 2336u, out + 16, 2336);                // 2336: subheader + data + EDC
    }

// ---------------- CCdrom ----------------
CCdrom::CCdrom() : iDisc(0), iIrq(0), iSpeedDiv(1) { SetRegion("SCEA"); for (int i = 0; i < 64; i++) iDbgCmd[i] = 0; iDbgSectors = 0; iDbgLastCmd = 0; iDbgLastLoc = 0; Reset(); }

void CCdrom::Reset()
    {
    iIndex = 0; iIntEnable = 0; iIntFlag = 0; iParamCount = 0; iRespLen = iRespPos = 0; iEvtCount = 0;
    iMotor = (iDisc != 0); iReading = false; iPlaying = false; iPlayLba = 150; iBusy = false; iHaveLoc = false; iSectorReady = false;
    iMode = 0x00; iFileFilter = iChanFilter = 0; iLoc = iReadLba = 150; iReadCountdown = 0;
    iDataOff = 0; iDataLen = iDataPos = 0;
    }

void CCdrom::InsertDisc(CDisc* d) { iDisc = d; Reset(); }

r_u8 CCdrom::Stat() const
    {
    if (!iDisc) return 0x10;                                  // tutup/penutup terbuka, tanpa disc
    r_u8 s = 0; if (iMotor) s |= 0x02; if (iReading) s |= 0x20; if (iPlaying) s |= 0x80;
    return s;
    }

r_u32 CCdrom::Period() const { return ((iMode & 0x80) ? 225792u : 451584u) / (r_u32)iSpeedDiv; }

void CCdrom::Raise() { if ((iIntFlag & iIntEnable & 7) && iIrq) iIrq->CdIrq(); }

void CCdrom::Queue(r_s32 delay, r_u8 intNum, const r_u8* resp, int len, bool first)
    {
    if (iEvtCount >= 8) return;
    TEvt& e = iEvt[iEvtCount++];
    e.delay = delay / (r_s32)iSpeedDiv; if (e.delay < 1) e.delay = 1;
    e.intNum = intNum; e.first = first; e.len = (r_u8)(len > 16 ? 16 : len);
    for (int i = 0; i < e.len; i++) e.resp[i] = resp[i];
    }

void CCdrom::Deliver(const TEvt& e)
    {
    for (int i = 0; i < e.len; i++) iResp[i] = e.resp[i];
    iRespLen = e.len; iRespPos = 0; iIntFlag = e.intNum;
    if (e.first) iBusy = false;
    Raise();
    }

void CCdrom::Advance(r_u32 n)
    {
    for (int i = 0; i < iEvtCount; i++) iEvt[i].delay -= (r_s32)n;
    while (iEvtCount > 0 && iEvt[0].delay <= 0 && iIntFlag == 0)        // respons baru hanya masuk bila INT sebelumnya sudah di-ack
        {
        TEvt e = iEvt[0];
        for (int i = 1; i < iEvtCount; i++) iEvt[i - 1] = iEvt[i];
        iEvtCount--;
        Deliver(e);
        }
    if (iPlaying)                                                         // audio CD: laporan posisi (mode bit 2), berhenti di akhir disc
        {
        iReadCountdown -= (r_s32)n;
        if (iReadCountdown <= 0 && iIntFlag == 0 && iEvtCount == 0)
            {
            iReadCountdown += (r_s32)Period();
            if (!iDisc || iPlayLba >= iDisc->SectorCount() + 150)
                { iPlaying = false; TEvt e; e.delay = 0; e.intNum = 4; e.first = false; e.len = 1; e.resp[0] = Stat(); Deliver(e); }      // data end
            else
                {
                if (iMode & 4) { TEvt e; e.delay = 0; e.intNum = 1; e.first = false; e.len = 8; e.resp[0] = Stat(); e.resp[1] = 1; e.resp[2] = 1; LbaToMsf(iPlayLba, e.resp + 3); e.resp[6] = e.resp[7] = 0; Deliver(e); }
                iPlayLba++;
                }
            }
        }
    if (iReading)
        {
        iReadCountdown -= (r_s32)n;
        if (iReadCountdown <= 0 && iIntFlag == 0 && iEvtCount == 0) { ProduceSector(); iReadCountdown += (r_s32)Period(); }
        }
    }

void CCdrom::ProduceSector()
    {
    if (!iDisc || !iDisc->ReadSector(iReadLba, iSector))
        { iReading = false; r_u8 r[2] = { (r_u8)(Stat() | 1), 0x04 }; TEvt e; e.delay = 0; e.intNum = 5; e.first = false; e.len = 2; e.resp[0] = r[0]; e.resp[1] = r[1]; Deliver(e); return; }
    iDbgSectors++; iDbgLastLoc = iReadLba; iReadLba++; iSectorReady = true;
#ifdef NPSX_CD_TRACE
    if (gCdTrace > 0) { printf("CD sektor lba=%d hdr=%02X%02X%02X%02X sub=%02X%02X%02X%02X data24=", iDbgLastLoc, iSector[12], iSector[13], iSector[14], iSector[15], iSector[16], iSector[17], iSector[18], iSector[19]); for (int k = 24; k < 40; k++) printf("%02X", iSector[k]); printf("\n"); }
#endif
    if (iMode & 0x20) { iDataOff = 12; iDataLen = 2340; }                  // seluruh sektor setelah sync
    else { iDataOff = (iSector[15] == 1) ? 16 : 24; iDataLen = 2048; }     // hanya data pengguna
    iDataPos = iDataLen;                                                  // FIFO data kosong sampai BFRD ditulis
    TEvt e; e.delay = 0; e.intNum = 1; e.first = false; e.len = 1; e.resp[0] = Stat();
    Deliver(e);                                                           // INT1: data siap
    }

// ---------------- register ----------------
r_u32 CCdrom::ReadReg(int reg, int size)
    {
    switch (reg & 3)
        {
        case 0: return (r_u32)iIndex | (iParamCount == 0 ? 0x08u : 0) | (iParamCount < 16 ? 0x10u : 0)
                       | (iRespPos < iRespLen ? 0x20u : 0) | (iDataPos < iDataLen ? 0x40u : 0) | (iBusy ? 0x80u : 0);
        case 1: return (iRespPos < iRespLen) ? iResp[iRespPos++] : 0;
        case 2: { r_u32 v = 0; for (int i = 0; i < size && i < 4; i++) v |= (r_u32)ReadDataByte() << (8 * i); return v; }
        default: return (iIndex & 1) ? ((iIntFlag & 7) | 0xE0u) : ((iIntEnable & 0x1F) | 0xE0u);
        }
    }

void CCdrom::WriteReg(int reg, r_u32 v)
    {
    switch (reg & 3)
        {
        case 0: iIndex = v & 3; break;
        case 1: if (iIndex == 0) Command((r_u8)v); break;                 // idx 1..3: sound map / audio (diabaikan)
        case 2:
            if (iIndex == 0) { if (iParamCount < 16) iParam[iParamCount++] = (r_u8)v; }
            else if (iIndex == 1) { iIntEnable = (r_u8)(v & 0x1F); Raise(); }
            break;
        default:
            if (iIndex == 0)                                              // request: bit7 = BFRD
                {
#ifdef NPSX_CD_TRACE
                if (gCdTrace > 0) printf("CD BFRD write v=%02X sectorReady=%d dataLen=%d dataPos=%d\n", v, (int)iSectorReady, iDataLen, iDataPos);
#endif
                // BFRD=1 memuat buffer sektor ke FIFO data HANYA bila FIFO sudah kosong; bila masih ada sisa (mis. baru 12 byte header terbaca) lanjut dari posisi itu.
                // BFRD=0 mengosongkan FIFO.
                if (v & 0x80) { if (iSectorReady && iDataPos >= iDataLen) iDataPos = 0; }
                else iDataPos = iDataLen; }
            else if (iIndex == 1)                                         // ack interrupt
                { iIntFlag &= (r_u8)~(v & 0x1F); if (v & 0x40) iParamCount = 0; }
            break;
        }
    }

r_u8 CCdrom::ReadDataByte() { return (iDataPos < iDataLen) ? iSector[iDataOff + iDataPos++] : 0; }
r_u32 CCdrom::ReadDataWord() { r_u32 v = 0; for (int i = 0; i < 4; i++) v |= (r_u32)ReadDataByte() << (8 * i); return v; }

// ---------------- perintah ----------------
void CCdrom::Command(r_u8 cmd)
    {
    iBusy = true; iDbgLastCmd = cmd; if (cmd < 64) iDbgCmd[cmd]++;
#ifdef NPSX_CD_TRACE
    if (gCdTrace > 0) { gCdTrace--; printf("CD cmd %02X params:", cmd); for (int k = 0; k < iParamCount; k++) printf(" %02X", iParam[k]); printf("  mode=%02X loc=%d reading=%d\n", iMode, iLoc, (int)iReading); }
#endif
    const r_s32 kFirst = 50000;
    r_u8 st = Stat(); r_u8 r[16]; int n = 1; r[0] = st;
    const r_u8* p = iParam;
    switch (cmd)
        {
        case 0x01: Queue(kFirst, 3, r, 1, true); break;                                     // GetStat
        case 0x02:                                                                          // Setloc
            iLoc = (FromBcd(p[0]) * 60 + FromBcd(p[1])) * 75 + FromBcd(p[2]); iHaveLoc = true;
            Queue(kFirst, 3, r, 1, true); break;
        case 0x03:                                                                          // Play (audio CD)
            if (!iDisc) { r[0] = 0x11; r[1] = 0x80; Queue(kFirst, 5, r, 2, true); break; }
            if (iHaveLoc) { iPlayLba = iLoc; iHaveLoc = false; } else if (iPlayLba < 150) iPlayLba = 150;
            iReading = false; iPlaying = true; iMotor = true; iReadCountdown = (r_s32)Period(); r[0] = Stat(); Queue(kFirst, 3, r, 1, true); break;
        case 0x06: case 0x1B:                                                               // ReadN / ReadS
            if (!iDisc) { r[0] = 0x11; r[1] = 0x80; Queue(kFirst, 5, r, 2, true); break; }
            if (iHaveLoc) { iReadLba = iLoc; iHaveLoc = false; }
            iPlaying = false; iReading = true; iMotor = true; iReadCountdown = 150000 / iSpeedDiv + (r_s32)Period();
            iSectorReady = false; r[0] = Stat(); Queue(kFirst, 3, r, 1, true); break;
        case 0x08:                                                                          // Stop
            Queue(kFirst, 3, r, 1, true); iReading = false; iPlaying = false; iMotor = false; r[0] = Stat(); Queue(200000, 2, r, 1, false); break;
        case 0x09:                                                                          // Pause
            Queue(kFirst, 3, r, 1, true); iReading = false; iPlaying = false; r[0] = Stat(); Queue(100000, 2, r, 1, false); break;
        case 0x0A:                                                                          // Init
            iMode = 0x00; iReading = false; iPlaying = false; iMotor = (iDisc != 0); r[0] = Stat();
            Queue(kFirst, 3, r, 1, true); Queue(90000, 2, r, 1, false); break;
        case 0x0B: case 0x0C: Queue(kFirst, 3, r, 1, true); break;                          // Mute / Demute
        case 0x0D: iFileFilter = p[0]; iChanFilter = p[1]; Queue(kFirst, 3, r, 1, true); break;   // Setfilter
        case 0x0E: iMode = p[0]; Queue(kFirst, 3, r, 1, true); break;                       // Setmode
        case 0x0F: r[1] = iMode; r[2] = 0; r[3] = iFileFilter; r[4] = iChanFilter; Queue(kFirst, 3, r, 5, true); break;   // Getparam
        case 0x10:                                                                          // GetlocL
            if (!iSectorReady) { r[0] = (r_u8)(st | 1); r[1] = 0x80; Queue(kFirst, 5, r, 2, true); break; }
            for (int i = 0; i < 8; i++) r[i] = iSector[12 + i];
            Queue(kFirst, 3, r, 8, true); break;
        case 0x11:                                                                          // GetlocP
            { int cur = iPlaying ? iPlayLba : iReadLba; int rel = cur - 150; r[0] = 1; r[1] = 1; LbaToMsf(rel, r + 2); LbaToMsf(cur, r + 5); Queue(kFirst, 3, r, 8, true); } break;
        case 0x13: r[1] = 1; r[2] = ToBcd(iDisc ? iDisc->Tracks() : 1); Queue(kFirst, 3, r, 3, true); break;   // GetTN
        case 0x14:                                                                          // GetTD
            { int t = FromBcd(p[0]);
              if (!iDisc || t > 1) { r[0] = (r_u8)(st | 1); r[1] = 0x10; Queue(kFirst, 5, r, 2, true); break; }
              int lba = (t == 0) ? iDisc->SectorCount() + 150 : 150;
              r_u8 m[3]; LbaToMsf(lba, m); r[1] = m[0]; r[2] = m[1]; Queue(kFirst, 3, r, 3, true); } break;
        case 0x15: case 0x16:                                                               // SeekL / SeekP
            if (iHaveLoc) { iReadLba = iLoc; iHaveLoc = false; }
            iReading = false; iPlaying = false; Queue(kFirst, 3, r, 1, true); Queue(200000, 2, r, 1, false); break;
        case 0x19:                                                                          // Test
            if (p[0] == 0x20) { r[0] = 0x94; r[1] = 0x09; r[2] = 0x19; r[3] = 0xC0; Queue(kFirst, 3, r, 4, true); }   // versi BIOS CD
            else Queue(kFirst, 3, r, 1, true);
            break;
        case 0x1A:                                                                          // GetID
            Queue(kFirst, 3, r, 1, true);
            if (!iDisc) { r_u8 e[8] = { 0x08, 0x40, 0, 0, 0, 0, 0, 0 }; Queue(20000, 5, e, 8, false); }
            else { r_u8 d[8] = { 0x02, 0x00, 0x20, 0x00, (r_u8)iRegion[0], (r_u8)iRegion[1], (r_u8)iRegion[2], (r_u8)iRegion[3] }; Queue(20000, 2, d, 8, false); }
            break;
        case 0x1E: Queue(kFirst, 3, r, 1, true); Queue(150000, 2, r, 1, false); break;      // ReadTOC
        default: r[0] = (r_u8)(st | 1); r[1] = 0x40; Queue(kFirst, 5, r, 2, true); break;   // perintah tak dikenal
        }
    (void)n;
    iParamCount = 0;
    }

// ---------------- save / load state ----------------
void CCdrom::SaveState(CStateWriter& w) const { w.Section("CD00", this, (r_u32)sizeof(CCdrom)); }
bool CCdrom::LoadState(const CStateReader& r)
    {
    if (!r.Has("CD00", (r_u32)sizeof(CCdrom))) return false;
    CDisc* d = iDisc; ICdIrq* q = iIrq;
    r.Copy("CD00", this, (r_u32)sizeof(CCdrom)); iDisc = d; iIrq = q; return true;
    }
