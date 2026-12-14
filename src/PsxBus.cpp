#include "PsxBus.h"
#include "StateIO.h"
#ifdef NPSX_CD_TRACE
#include <stdio.h>
#endif

static const r_u32 kIoBase = 0x1F801000;
static const r_u32 kDmaBase = 0x80, kDpcr = 0xF0, kDicr = 0xF4;     // offset dari 0x1F801000

CPsxBus::CPsxBus() : iGpu(0), iMdecOutOn(false), iMdecOutAddr(0), iMdecOutLeft(0), iMdecOutStep(4) {
    SetBlockMode(true, false);                           // cache blok aktif (boleh melampaui sampai satu blok per Run)
    iPad[0] = iPad[1] = 0; iCd.SetIrq(this); iJoyCtrl = iJoyMode = iJoyBaud = 0; iJoyRx = 0xFF; iJoyRxFull = iJoyIrq = false; iPadStep = 0; iJoyDev = 0; iJoyTxCnt = iJoyAckCnt = iJoyAckPulse = 0; iJoyAckLvl = false; iJoyPendRx = 0xFF; iJoyPendAck = false; iDbgPad = 0; iDbgCard[0] = iDbgCard[1] = 0; iDbgNoDev = 0; iCardPresent[0] = true; iCardPresent[1] = false; for (int i = 0; i < 3; i++) { iTmr[i].cnt = iTmr[i].target = iTmr[i].mode = iTmr[i].frac = 0; iTmr[i].armed = true; iTmr[i].reached = iTmr[i].wrapped = false; } }

void CPsxBus::Reset()
    {
    CR3000::Reset();
    SetIo32(kDpcr, 0x07654321);
    iCd.Reset();
    iSpu.Reset();
    iMdec.Reset(); iMdecOutOn = false;
    iJoyCtrl = iJoyMode = iJoyBaud = 0; iJoyRx = 0xFF; iJoyRxFull = iJoyIrq = false; iPadStep = 0; iJoyDev = 0; iJoyTxCnt = iJoyAckCnt = iJoyAckPulse = 0; iJoyAckLvl = false; iJoyPendAck = false;
    iCard[0].Reset(); iCard[1].Reset();
    for (int i = 0; i < 3; i++) { iTmr[i].cnt = iTmr[i].target = iTmr[i].mode = iTmr[i].frac = 0; iTmr[i].armed = true; iTmr[i].reached = iTmr[i].wrapped = false; }
    }

// Potong menjadi irisan kecil agar waktu CD-ROM maju seiring CPU
// Profil ringan (diagnosis): jam mikrodetik diberikan oleh Core (NULL = mati). Hanya 1 dari 8 irisan diukur.
r_u32 (*gProfClock)() = 0; r_u32 gProfUs[6]; r_u32 gProfSlices = 0; bool gProfSampleActive = false;

r_u32 CPsxBus::RunTimed(r_u32 count)
    {
    static r_u32 sTick = 0;
    r_u32 done = 0;
    while (done < count)
        {
        r_u32 n = count - done; if (n > 512) n = 512;
        r_u32 ran;
        if (gProfClock && (++sTick & 7) == 0)
            {
            gProfSampleActive = true; const r_u32 t0 = gProfClock(); ran = CR3000::Run(n); const r_u32 t1 = gProfClock(); gProfSampleActive = false; iCd.Advance(ran); const r_u32 t2 = gProfClock();
            iSpu.Advance(ran); const r_u32 t3 = gProfClock(); TimersAdvance(ran); JoyAdvance(ran); const r_u32 t4 = gProfClock();
            gProfUs[0] += t1 - t0; gProfUs[1] += t2 - t1; gProfUs[2] += t3 - t2; gProfUs[3] += t4 - t3; gProfSlices++;
            }
        else { ran = CR3000::Run(n); iCd.Advance(ran); iSpu.Advance(ran); TimersAdvance(ran); JoyAdvance(ran); }
        if (iSpu.TakeIrq()) RaiseIrq(9); done += ran;
        }
    return done;
    }

r_u32 CPsxBus::Io32(r_u32 off) const
    { const r_u8* q = s.io + off; return q[0] | (q[1] << 8) | (q[2] << 16) | ((r_u32)q[3] << 24); }
void CPsxBus::SetIo32(r_u32 off, r_u32 v)
    { r_u8* q = s.io + off; q[0] = (r_u8)v; q[1] = (r_u8)(v >> 8); q[2] = (r_u8)(v >> 16); q[3] = (r_u8)(v >> 24); }

// ---------------- baca ----------------
r_u32 CPsxBus::IoRead(r_u32 p, int size)
    {
    if (p == 0x1F801810) return iGpu ? iGpu->ReadData() : 0;
    if (p == 0x1F801814) return iGpu ? iGpu->Status()   : 0x1C000000u;
    if (p >= 0x1F801100 && p < 0x1F801130) return TimerRead(p);                // root counter 0..2
    if (p >= 0x1F801800 && p < 0x1F801804) return iCd.ReadReg((int)(p & 3), size);   // CD-ROM
    if (p == 0x1F801820) return iMdec.ReadWord();                           // MDEC: data keluaran
    if (p == 0x1F801824) return iMdec.Status();                             // MDEC: status
    if (p >= 0x1F801040 && p < 0x1F801050) return JoyRead(p);              // SIO0: joypad / kartu memori
    if (p >= 0x1F801C00 && p < 0x1F801E00) return iSpu.Read(p - 0x1F801C00, size);   // SPU
    return CR3000::IoRead(p, size);
    }

// ---------------- tulis ----------------
void CPsxBus::IoWrite(r_u32 p, r_u32 v, int size)
    {
    if (p >= 0x1F801800 && p < 0x1F801804) { iCd.WriteReg((int)(p & 3), v); return; }   // CD-ROM
    if (p == 0x1F801820) { iMdec.WriteWord(v); ServiceMdecOut(); return; }   // MDEC: perintah / parameter
    if (p == 0x1F801824) { iMdec.WriteControl(v); return; }                  // MDEC: kontrol
    if (p >= 0x1F801C00 && p < 0x1F801E00) { iSpu.Write(p - 0x1F801C00, v, size); if (iSpu.TakeIrq()) RaiseIrq(9); return; }   // SPU
    if (p >= 0x1F801040 && p < 0x1F801050) { JoyWrite(p, v); return; }     // SIO0
    if (p >= 0x1F801100 && p < 0x1F801130) { TimerWrite(p, v); return; }   // root counter
    if (p == 0x1F801810) { if (iGpu) iGpu->Gp0(v); return; }
    if (p == 0x1F801814) { if (iGpu) iGpu->Gp1(v); return; }
    if (p == kIoBase + kDicr)                                               // DICR: bit 24-30 write-1-to-clear
        {
        r_u32 old = Io32(kDicr);
        r_u32 flags = (old >> 24) & 0x7F; flags &= ~((v >> 24) & 0x7F);
        r_u32 low = v & 0x00FF803F;
        r_u32 en = (low >> 16) & 0x7F, master = (low >> 23) & 1, force = (low >> 15) & 1;
        r_u32 mflag = (force || (master && (flags & en))) ? 1u : 0u;
        SetIo32(kDicr, low | (flags << 24) | (mflag << 31));
        if (!(old >> 31) && mflag) RaiseIrq(3);
        return;
        }
    CR3000::IoWrite(p, v, size);
    if (p >= kIoBase + kDmaBase && p < kIoBase + kDmaBase + 0x70 && (p & 0xF) == 8 && size == 4)   // CHCR kanal 0..6
        {
        const int dch = (int)((p - (kIoBase + kDmaBase)) >> 4);
        if (gProfClock && gProfSampleActive && dch == 2) { const r_u32 t0 = gProfClock(); DmaRun(dch); gProfUs[4] += gProfClock() - t0; }   // DMA GPU (rasterisasi) diukur penuh
        else DmaRun(dch);
        }
    }

// ---------------- DMA ----------------
void CPsxBus::DmaRun(int ch)
    {
    const r_u32 regs = kDmaBase + ch * 0x10;
    r_u32 chcr = Io32(regs + 8), madr = Io32(regs), bcr = Io32(regs + 4);
    const r_u32 sync = (chcr >> 9) & 3;
    if (!(chcr & (1u << 24))) return;                                       // belum di-start
    if (sync == 0 && !(chcr & (1u << 28))) return;                          // burst menunggu trigger manual
    if (!((Io32(kDpcr) >> (ch * 4 + 3)) & 1)) return;                       // kanal belum diaktifkan di DPCR
    const bool fromRam = chcr & 1; const int step = (chcr & 2) ? -4 : 4;

    if (ch == 2 && iGpu)                                                    // GPU
        {
        if (sync == 2)                                                      // linked list (ordering table)
            {
            r_u32 addr = madr & 0x1FFFFC;
            for (int guard = 0; guard < 0x20000; guard++)
                {
                r_u32 hdr = RamWord(addr);
                for (r_u32 i = 0, n = hdr >> 24; i < n; i++) iGpu->Gp0(RamWord(addr + 4 + 4 * i));
                if (hdr & 0x800000) break;                                  // penanda akhir (0xFFFFFF)
                addr = hdr & 0x1FFFFC;
                }
            madr = 0xFFFFFF;
            }
        else
            {
            r_u32 words = (sync == 0) ? (bcr & 0xFFFF) : (r_u32)(bcr & 0xFFFF) * (bcr >> 16);
            if (sync == 0 && words == 0) words = 0x10000;
            r_u32 addr = madr & 0x1FFFFC;
            for (r_u32 i = 0; i < words; i++, addr = (addr + step) & 0x1FFFFC)
                { if (fromRam) iGpu->Gp0(RamWord(addr)); else SetRamWord(addr, iGpu->ReadData()); }
            madr = addr;
            }
        }
    else if (ch == 0)                                                       // RAM -> MDEC (aliran run/level)
        {
        r_u32 words = (sync == 0) ? (bcr & 0xFFFF) : (r_u32)(bcr & 0xFFFF) * (bcr >> 16);
        if (sync == 0 && words == 0) words = 0x10000;
        r_u32 addr = madr & 0x1FFFFC;
        for (r_u32 i = 0; i < words; i++, addr = (addr + step) & 0x1FFFFC) { iMdec.WriteWord(RamWord(addr)); if (iMdecOutOn) ServiceMdecOut(); }
        madr = addr;
        }
    else if (ch == 1)                                                       // MDEC -> RAM (piksel); bila data belum siap, DMA menunggu
        {
        r_u32 words = (sync == 0) ? (bcr & 0xFFFF) : (r_u32)(bcr & 0xFFFF) * (bcr >> 16);
        if (sync == 0 && words == 0) words = 0x10000;
        iMdecOutOn = true; iMdecOutAddr = madr & 0x1FFFFC; iMdecOutLeft = (r_s32)words; iMdecOutStep = step;
        ServiceMdecOut();                                                   // menyelesaikan sendiri (CHCR, IRQ) saat semua kata sudah tersalin
        return;
        }
    else if (ch == 4)                                                       // SPU <-> RAM
        {
        r_u32 words = (sync == 0) ? (bcr & 0xFFFF) : (r_u32)(bcr & 0xFFFF) * (bcr >> 16);
        if (sync == 0 && words == 0) words = 0x10000;
        r_u32 addr = madr & 0x1FFFFC;
        for (r_u32 i = 0; i < words; i++, addr = (addr + step) & 0x1FFFFC)
            { if (fromRam) iSpu.DmaWrite(RamWord(addr)); else SetRamWord(addr, iSpu.DmaRead()); }
        madr = addr;
        if (iSpu.TakeIrq()) RaiseIrq(9);
        }
    else if (ch == 3)                                                       // CD-ROM -> RAM
        {
#ifdef NPSX_CD_TRACE
        { extern int gCdTrace; if (gCdTrace > 0) printf("DMA3 start madr=%08X bcr=%08X chcr=%08X sync=%d\n", madr, bcr, chcr, (int)sync); }
#endif
        r_u32 words = (sync == 0) ? (bcr & 0xFFFF) : (r_u32)(bcr & 0xFFFF) * (bcr >> 16);
        if (sync == 0 && words == 0) words = 0x10000;
        r_u32 addr = madr & 0x1FFFFC;
        for (r_u32 i = 0; i < words; i++, addr = (addr + step) & 0x1FFFFC) SetRamWord(addr, iCd.ReadDataWord());
        madr = addr;
        }
    else if (ch == 6)                                                       // OTC: tabel urutan terbalik
        {
        r_u32 n = bcr & 0xFFFF; if (!n) n = 0x10000;
        r_u32 addr = madr & 0x1FFFFC;
        for (r_u32 i = 0; i < n; i++, addr = (addr - 4) & 0x1FFFFC)
            SetRamWord(addr, (i == n - 1) ? 0x00FFFFFFu : ((addr - 4) & 0x1FFFFF));
        }
    // kanal lain (MDEC, CD-ROM, SPU, PIO): belum diemulasi -> langsung dianggap selesai
    SetIo32(regs, madr);
    SetIo32(regs + 8, chcr & ~((1u << 24) | (1u << 28)));
    DmaDone(ch);
    }

void CPsxBus::DmaDone(int ch)
    {
    r_u32 dicr = Io32(kDicr);
    r_u32 en = (dicr >> 16) & 0x7F, master = (dicr >> 23) & 1, force = (dicr >> 15) & 1, flags = (dicr >> 24) & 0x7F;
    if (en & (1u << ch)) flags |= (1u << ch);
    r_u32 mflag = (force || (master && (flags & en))) ? 1u : 0u;
    SetIo32(kDicr, (dicr & 0x00FFFFFFu) | (flags << 24) | (mflag << 31));
    if (!(dicr >> 31) && mflag) RaiseIrq(3);
    }

// ---------------- SIO0: joypad digital (slot 1) + kartu memori kosong ----------------
r_u32 CPsxBus::JoyRead(r_u32 p)
    {
    switch (p & 0xE)
        {
        case 0x0: { r_u32 v = iJoyRx; iJoyRxFull = false; return v; }                         // JOY_DATA (membaca mengosongkan FIFO)
        case 0x4: return 0x5u | (iJoyRxFull ? 2u : 0u) | (iJoyAckLvl ? 0x80u : 0u) | (iJoyIrq ? 0x200u : 0u);   // JOY_STAT: TX siap, RX terisi, bit7 = level /ACK (denyut), bit9 = flag IRQ
        case 0x8: return iJoyMode;
        case 0xA: return iJoyCtrl;
        case 0xE: return iJoyBaud;
        default:  return 0;
        }
    }

void CPsxBus::JoyWrite(r_u32 p, r_u32 v)
    {
    switch (p & 0xE)
        {
        case 0x0: if (iJoyCtrl & 1) JoyTransfer((r_u8)v); break;                              // JOY_DATA: kirim byte bila TXEN
        case 0x8: iJoyMode = (r_u16)v; break;
        case 0xA:
            if (v & 0x40) { iJoyCtrl = 0; iJoyRxFull = false; iJoyIrq = false; iPadStep = 0; iJoyDev = 0; iJoyTxCnt = iJoyAckCnt = iJoyAckPulse = 0; iJoyAckLvl = false; iJoyMode = 0x0D; break; }   // reset
            if (v & 0x10) iJoyIrq = false;                                                    // ack IRQ
            if (!(v & 2)) { iPadStep = 0; iJoyDev = 0; iCard[0].Reset(); iCard[1].Reset(); }  // /JOY dilepas: protokol mulai dari awal
            iJoyCtrl = (r_u16)(v & ~0x10u);
            break;
        case 0xE: iJoyBaud = (r_u16)v; break;
        default: break;
        }
    }

// Satu byte SIO0. Byte pertama transaksi memilih perangkat: 0x01 = pad (slot 1), 0x81 = memory card (slot terpilih di JOY_CTRL bit 13).
// Pad digital: 01 -> FF, 42 -> 41, 00 -> 5A, 00 -> tombol rendah, 00 -> tombol tinggi (aktif-rendah)
void CPsxBus::JoyTransfer(r_u8 tx)
    {
    const int slot = (iJoyCtrl >> 13) & 1;
    r_u8 rx = 0xFF; bool ack = false;
    if (iJoyDev == 0 && iPadStep == 0)                                                       // byte pertama: pilih perangkat
        {
        if (tx == 0x01 && slot == 0) { iJoyDev = 1; iDbgPad++; }
        else if (tx == 0x81 && iCardPresent[slot]) { iJoyDev = 2; iDbgCard[slot]++; }
        else iDbgNoDev++;
        }
    if (iJoyDev == 2) { rx = iCard[slot].Transfer(tx, ack); iPadStep = 1; }
    else if (iJoyDev == 1)
        {
        switch (iPadStep)
            {
            case 0: rx = 0xFF; ack = true; iPadStep = 1; break;                              // alamat pad
            case 1: if (tx == 0x42) { rx = 0x41; ack = true; iPadStep = 2; } else iPadStep = 0; break;   // perintah baca; ID 0x41 = pad digital
            case 2: rx = 0x5A; ack = true; iPadStep = 3; break;
            case 3: rx = (r_u8)(~iPad[0] & 0xFF); ack = true; iPadStep = 4; break;
            case 4: rx = (r_u8)(~(iPad[0] >> 8) & 0xFF); ack = false; iPadStep = 0; iJoyDev = 0; break;   // byte terakhir tanpa ACK
            default: iPadStep = 0; break;
            }
        }
    // perangkat tidak ada: 0xFF tanpa ACK. Byte butuh waktu (8 x BAUD siklus); ACK (IRQ7) datang sesudah byte selesai.
    iJoyPendRx = rx; iJoyPendAck = ack; iJoyRxFull = false;
    iJoyTxCnt = (r_s32)(8u * (iJoyBaud ? iJoyBaud : 0x88)); if (iJoyTxCnt < 200) iJoyTxCnt = 200;
    iJoyAckCnt = 0;
    }

// ---------------- root counter 0..2 ----------------
// mode: bit3 reset di target (0 = di 0xFFFF), bit4 IRQ di target, bit5 IRQ di 0xFFFF, bit6 IRQ berulang, bit8-9 sumber clock.
// Sumber clock (pendekatan): timer0 sysclk / dotclock(~sysclk/6), timer1 sysclk / hblank(~2154 siklus), timer2 sysclk / sysclk/8. Mode sinkronisasi (gate) belum ada, kecuali timer2 berhenti pada mode 0/3.
r_u32 CPsxBus::TimerRead(r_u32 p)
    {
    TTimer& t = iTmr[(p - 0x1F801100) >> 4];
    switch (p & 0xF)
        {
        case 0x0: return t.cnt & 0xFFFF;
        case 0x4: { r_u32 m = (t.mode & 0x3FF) | 0x400 | (t.reached ? 0x800u : 0) | (t.wrapped ? 0x1000u : 0); t.reached = t.wrapped = false; return m; }
        case 0x8: return t.target & 0xFFFF;
        default:  return 0;
        }
    }

void CPsxBus::TimerWrite(r_u32 p, r_u32 v)
    {
    TTimer& t = iTmr[(p - 0x1F801100) >> 4];
    switch (p & 0xF)
        {
        case 0x0: t.cnt = v & 0xFFFF; t.frac = 0; break;
        case 0x4: t.mode = v & 0x3FF; t.cnt = 0; t.frac = 0; t.armed = true; t.reached = t.wrapped = false; break;
        case 0x8: t.target = v & 0xFFFF; break;
        default: break;
        }
    }

void CPsxBus::TimersAdvance(r_u32 cycles)
    {
    for (int ch = 0; ch < 3; ch++)
        {
        TTimer& t = iTmr[ch];
        const int src = (t.mode >> 8) & 3;
        r_u32 div = 1;
        if (ch == 0) div = (src & 1) ? 6 : 1; else if (ch == 1) div = (src & 1) ? 2154 : 1; else div = (src & 2) ? 8 : 1;
        if (ch == 2 && (t.mode & 1) && (((t.mode >> 1) & 3) == 0 || ((t.mode >> 1) & 3) == 3)) continue;   // sinkron: berhenti
        t.frac += cycles; r_u32 ticks = t.frac / div; t.frac -= ticks * div;
        while (ticks)
            {
            r_u32 limit = (t.mode & 8) ? t.target : 0xFFFF; if (t.cnt > limit) limit = 0xFFFF;
            const r_u32 dl = limit - t.cnt, old = t.cnt; bool tEvt, fEvt = false;
            if (ticks <= dl) { t.cnt += ticks; tEvt = (t.target > old && t.target <= t.cnt); fEvt = (t.cnt == 0xFFFF); ticks = 0; }
            else { tEvt = (t.target > old && t.target <= limit); fEvt = (limit == 0xFFFF); ticks -= dl + 1; t.cnt = 0; }
            if (tEvt) { t.reached = true; if ((t.mode & 0x10) && (t.armed || (t.mode & 0x40))) { RaiseIrq(4 + ch); t.armed = false; } }
            if (fEvt) { t.wrapped = true; if ((t.mode & 0x20) && (t.armed || (t.mode & 0x40))) { RaiseIrq(4 + ch); t.armed = false; } }
            }
        }
    }

// Selesaikan transfer SIO0 yang tertunda: RX terisi setelah byte selesai, lalu ACK (STAT bit7/9 + IRQ7) sesudah ~100 siklus.
void CPsxBus::JoyAdvance(r_u32 cycles)
    {
    if (iJoyAckPulse > 0) { iJoyAckPulse -= (r_s32)cycles; if (iJoyAckPulse <= 0) { iJoyAckPulse = 0; iJoyAckLvl = false; } }   // /ACK hanya denyut singkat
    if (iJoyTxCnt > 0)
        {
        iJoyTxCnt -= (r_s32)cycles;
        if (iJoyTxCnt <= 0) { iJoyTxCnt = 0; iJoyRx = iJoyPendRx; iJoyRxFull = true; if (iJoyPendAck) iJoyAckCnt = 100; }
        return;
        }
    if (iJoyAckCnt > 0)
        {
        iJoyAckCnt -= (r_s32)cycles;
        if (iJoyAckCnt <= 0) { iJoyAckCnt = 0; iJoyIrq = true; iJoyAckLvl = true; iJoyAckPulse = 300; if (iJoyCtrl & 0x1000) RaiseIrq(7); }
        }
    }

// Salin kata keluaran MDEC ke RAM selama DMA kanal 1 aktif; selesai bila jumlah kata terpenuhi.
void CPsxBus::ServiceMdecOut()
    {
    if (!iMdecOutOn) return;
    while (iMdecOutLeft > 0 && iMdec.OutWords() > 0)
        { SetRamWord(iMdecOutAddr, iMdec.ReadWord()); iMdecOutAddr = (iMdecOutAddr + (r_u32)iMdecOutStep) & 0x1FFFFC; iMdecOutLeft--; }
    if (iMdecOutLeft <= 0)
        {
        iMdecOutOn = false;
        const r_u32 regs = kDmaBase + 1 * 0x10;
        SetIo32(regs, iMdecOutAddr); SetIo32(regs + 8, Io32(regs + 8) & ~((1u << 24) | (1u << 28)));
        DmaDone(1);
        }
    }

// ---------------- save / load state ----------------
void CPsxBus::SaveState(CStateWriter& w) const
    {
    CR3000::SaveState(w);
    r_u32 b[64]; for (int i = 0; i < 64; i++) b[i] = 0;
    b[0] = iPad[0]; b[1] = iPad[1]; b[2] = iJoyCtrl; b[3] = iJoyMode; b[4] = iJoyBaud; b[5] = iJoyRx; b[6] = iJoyRxFull; b[7] = iJoyIrq; b[8] = (r_u32)iPadStep;
    b[9] = (r_u32)iJoyTxCnt; b[10] = (r_u32)iJoyAckCnt; b[11] = (r_u32)iJoyAckPulse; b[12] = iJoyPendRx; b[13] = iJoyPendAck; b[14] = iJoyAckLvl; b[15] = (r_u32)iJoyDev;
    b[16] = iMdecOutOn; b[17] = iMdecOutAddr; b[18] = (r_u32)iMdecOutLeft; b[19] = (r_u32)iMdecOutStep;
    for (int i = 0; i < 3; i++) { r_u32* t = b + 20 + i * 7; t[0] = iTmr[i].cnt; t[1] = iTmr[i].target; t[2] = iTmr[i].mode; t[3] = iTmr[i].frac; t[4] = iTmr[i].armed; t[5] = iTmr[i].reached; t[6] = iTmr[i].wrapped; }
    w.Section("BUS0", b, sizeof(b));
    iCd.SaveState(w); iSpu.SaveState(w); iMdec.SaveState(w);
    w.Section("RAM0", iRam, 0x200000);
    }

bool CPsxBus::ValidateState(const CStateReader& r) const
    {
    return r.Has("CPU0", (r_u32)sizeof(TR3000State)) && r.Has("CPUI", 8) && r.Has("BUS0", 64 * 4) && r.Has("CD00", (r_u32)sizeof(CCdrom))
        && r.Has("SREG", 0x200) && r.Has("SMSC", 32) && r.Has("SPUR", 0x80000) && r.Has("MDEC", (r_u32)sizeof(CMdec)) && r.Has("RAM0", 0x200000);
    }

bool CPsxBus::LoadState(const CStateReader& r)
    {
    if (!ValidateState(r)) return false;
    if (!CR3000::LoadState(r)) return false;
    r_u32 b[64]; r.Copy("BUS0", b, sizeof(b));
    iPad[0] = (r_u16)b[0]; iPad[1] = (r_u16)b[1]; iJoyCtrl = (r_u16)b[2]; iJoyMode = (r_u16)b[3]; iJoyBaud = (r_u16)b[4]; iJoyRx = (r_u8)b[5]; iJoyRxFull = b[6] != 0; iJoyIrq = b[7] != 0; iPadStep = (int)b[8];
    iJoyTxCnt = (r_s32)b[9]; iJoyAckCnt = (r_s32)b[10]; iJoyAckPulse = (r_s32)b[11]; iJoyPendRx = (r_u8)b[12]; iJoyPendAck = b[13] != 0; iJoyAckLvl = b[14] != 0; iJoyDev = (int)b[15];
    iMdecOutOn = b[16] != 0; iMdecOutAddr = b[17]; iMdecOutLeft = (r_s32)b[18]; iMdecOutStep = (r_s32)b[19];
    for (int i = 0; i < 3; i++) { const r_u32* t = b + 20 + i * 7; iTmr[i].cnt = t[0]; iTmr[i].target = t[1]; iTmr[i].mode = t[2]; iTmr[i].frac = t[3]; iTmr[i].armed = t[4] != 0; iTmr[i].reached = t[5] != 0; iTmr[i].wrapped = t[6] != 0; }
    iCd.LoadState(r); iSpu.LoadState(r); iMdec.LoadState(r);
    r.Copy("RAM0", iRam, 0x200000);
    FlushBlocks();
    return true;
    }
