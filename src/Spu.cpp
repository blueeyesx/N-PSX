#include "Spu.h"

static const int kRingFrames = 16384;
static const r_u32 kCyclesPerSample = 768;             // 33.868.800 / 44.100

CSpu::CSpu() : iRam(new r_u8[0x80000]), iRing(new r_s16[kRingFrames * 2]) { Reset(); }
CSpu::~CSpu() { delete[] iRam; delete[] iRing; }

void CSpu::Reset()
    {
    for (int i = 0; i < 0x80000; i++) iRam[i] = 0;
    for (int i = 0; i < 0x100; i++) iReg[i] = 0;
    for (int i = 0; i < 24; i++) { TVoice& v = iVoice[i]; v.on = false; v.phase = 0; v.level = 0; v.counter = 0; v.s0 = v.s1 = 0; v.idx = 28; v.old = v.older = 0; v.envCnt = 0; v.addr = v.repeat = v.nextAddr = 0; v.stopAfter = false; }
    iEndx = 0; iXferAddr = 0; iIrqPending = iIrqFlag = false; iAcc = 0; iHead = iTail = 0;
    }

// ---------------- ADPCM ----------------
void CSpu::DecodeBlock(const r_u8* b, r_s32& old, r_s32& older, r_s16* out)
    {
    static const int pos[5] = { 0, 60, 115, 98, 122 }, neg[5] = { 0, 0, -52, -55, -60 };
    int shift = b[0] & 15; int filter = (b[0] >> 4) & 7; if (filter > 4) filter = 4;
    if (shift > 12) shift = 9;
    for (int i = 0; i < 28; i++)
        {
        int nib = (b[2 + i / 2] >> ((i & 1) * 4)) & 15;
        r_s32 s = (r_s32)(r_s16)(nib << 12) >> shift;
        s += (old * pos[filter] + 32) >> 6;
        s += (older * neg[filter] + 32) >> 6;
        if (s > 32767) s = 32767;
        if (s < -32768) s = -32768;
        older = old; old = s; out[i] = (r_s16)s;
        }
    }

void CSpu::CheckIrq(r_u32 addr, r_u32 len)
    {
    if (!(iReg[0x1AA >> 1] & 0x40)) return;
    r_u32 irq = ((r_u32)iReg[0x1A4 >> 1] * 8) & 0x7FFFF;
    if (irq >= addr && irq < addr + len) { if (!iIrqFlag) iIrqPending = true; iIrqFlag = true; }
    }

void CSpu::FetchBlock(TVoice& v)
    {
    v.addr &= 0x7FFF0;
    const r_u8* b = iRam + v.addr;
    CheckIrq(v.addr, 16);
    DecodeBlock(b, v.old, v.older, v.blk);
    r_u8 fl = b[1]; v.idx = 0;
    if (fl & 4) v.repeat = v.addr;                                       // loop start
    if (fl & 1)                                                          // loop end
        {
        if (fl & 2) v.nextAddr = v.repeat; else v.stopAfter = true;
        }
    else v.nextAddr = v.addr + 16;
    }

void CSpu::KeyOn(int n)
    {
    TVoice& v = iVoice[n];
    v.addr = ((r_u32)iReg[(n * 16 + 6) >> 1] * 8) & 0x7FFF0; v.repeat = v.addr;
    v.stopAfter = false; v.old = v.older = 0; v.counter = 0; v.s0 = 0; v.level = 0; v.envCnt = 0;
    v.on = true; v.phase = 1; iEndx &= ~(1u << n);
    FetchBlock(v);
    v.s1 = v.blk[0]; v.idx = 1;
    }

void CSpu::KeyOff(int n) { TVoice& v = iVoice[n]; if (v.on && v.phase != 4) { v.phase = 4; v.envCnt = 0; } }

// ---------------- envelope ADSR ----------------
void CSpu::Envelope(int n, TVoice& v)
    {
    const r_u32 a1 = iReg[(n * 16 + 8) >> 1], a2 = iReg[(n * 16 + 10) >> 1];
    int shift, step; bool exp, inc;
    switch (v.phase)
        {
        case 1: shift = (a1 >> 10) & 0x1F; step = 7 - ((a1 >> 8) & 3); exp = (a1 >> 15) & 1; inc = true; break;
        case 2: shift = (a1 >> 4) & 0xF;   step = -8;                   exp = true;           inc = false; break;
        case 3: shift = (a2 >> 8) & 0x1F;  inc = !((a2 >> 14) & 1); step = inc ? 7 - ((a2 >> 6) & 3) : -8 + ((a2 >> 6) & 3); exp = (a2 >> 15) & 1; break;
        default: shift = a2 & 0x1F;        step = -8;                   exp = (a2 >> 5) & 1;  inc = false; break;
        }
    if (--v.envCnt > 0) return;
    r_s32 cycles = 1 << (shift > 11 ? shift - 11 : 0);
    r_s32 st = step << (shift < 11 ? 11 - shift : 0);
    if (exp && inc && v.level > 0x6000) cycles *= 4;
    if (exp && !inc) st = st * v.level / 0x8000;
    v.envCnt = cycles;
    v.level += st; if (v.level < 0) v.level = 0; if (v.level > 0x7FFF) v.level = 0x7FFF;
    switch (v.phase)
        {
        case 1: if (v.level >= 0x7FFF) { v.phase = 2; v.envCnt = 0; } break;
        case 2: if (v.level <= (r_s32)(((a1 & 0xF) + 1) * 0x800)) { v.phase = 3; v.envCnt = 0; } break;
        case 4: if (v.level <= 0) { v.on = false; v.phase = 0; } break;
        default: break;
        }
    }

// ---------------- mixing ----------------
void CSpu::Mix(r_s16& outL, r_s16& outR)
    {
    r_s32 sl = 0, sr = 0;
    for (int n = 0; n < 24; n++)
        {
        TVoice& v = iVoice[n];
        if (!v.on) continue;
        const r_u32 pitch = iReg[(n * 16 + 4) >> 1] > 0x3FFF ? 0x3FFF : iReg[(n * 16 + 4) >> 1];
        r_s32 smp = v.s0 + (((r_s32)v.s1 - v.s0) * (r_s32)(v.counter & 0xFFF) >> 12);       // interpolasi linear
        smp = (smp * v.level) >> 15;
        sl += (smp * Vol(iReg[(n * 16) >> 1])) >> 15;
        sr += (smp * Vol(iReg[(n * 16 + 2) >> 1])) >> 15;
        v.counter += pitch;
        while (v.counter >= 0x1000 && v.on)
            {
            v.counter -= 0x1000; v.s0 = v.s1;
            if (v.idx >= 28)
                {
                const r_u8* b = iRam + (v.addr & 0x7FFF0);
                if (b[1] & 1) iEndx |= (1u << n);                                           // blok loop-end selesai dimainkan
                if (v.stopAfter) { v.on = false; v.phase = 0; v.level = 0; break; }
                v.addr = v.nextAddr; FetchBlock(v);
                }
            v.s1 = v.blk[v.idx++];
            }
        if (v.on) Envelope(n, v);
        }
    const r_u32 cnt = iReg[0x1AA >> 1];
    if (!(cnt & 0x8000) || !(cnt & 0x4000)) { outL = outR = 0; return; }                   // SPU mati atau mute
    sl = (sl * Vol(iReg[0x180 >> 1])) >> 15; sr = (sr * Vol(iReg[0x182 >> 1])) >> 15;
    if (sl > 32767) sl = 32767;
    if (sl < -32768) sl = -32768;
    if (sr > 32767) sr = 32767;
    if (sr < -32768) sr = -32768;
    outL = (r_s16)sl; outR = (r_s16)sr;
    }

void CSpu::Push(r_s16 l, r_s16 r)
    {
    iRing[iHead * 2] = l; iRing[iHead * 2 + 1] = r;
    iHead = (iHead + 1) % kRingFrames;
    if (iHead == iTail) iTail = (iTail + 1) % kRingFrames;                                  // penuh: buang sampel tertua
    }

int CSpu::Buffered() const { return (iHead - iTail + kRingFrames) % kRingFrames; }

int CSpu::ReadSamples(r_s16* out, int frames)
    {
    int n = 0;
    while (n < frames && iTail != iHead) { out[n * 2] = iRing[iTail * 2]; out[n * 2 + 1] = iRing[iTail * 2 + 1]; iTail = (iTail + 1) % kRingFrames; n++; }
    return n;
    }

void CSpu::Advance(r_u32 cycles)
    {
    iAcc += cycles;
    while (iAcc >= kCyclesPerSample)
        { iAcc -= kCyclesPerSample; r_s16 l, r; Mix(l, r); Push(l, r); }
    }

// ---------------- register ----------------
r_u32 CSpu::Read(r_u32 off, int size)
    {
    off &= 0x1FF;
    if (size == 4) return Read(off, 2) | (Read(off + 2, 2) << 16);
    r_u32 v;
    const r_u32 h = off >> 1;
    if (off < 0x180 && (off & 0xF) == 0xC) v = (r_u32)iVoice[off >> 4].level;               // volume ADSR saat ini
    else if (off == 0x19C) v = iEndx & 0xFFFF;
    else if (off == 0x19E) v = (iEndx >> 16) & 0xFF;
    else if (off == 0x1AE)                                                                  // SPUSTAT
        { r_u32 cnt = iReg[0x1AA >> 1]; v = (cnt & 0x3F) | (iIrqFlag ? 0x40u : 0u) | (((cnt >> 4) & 3) >= 2 ? 0x80u : 0u); }
    else if (off == 0x1A8) v = 0;
    else v = iReg[h];
    if (size == 1) return (off & 1) ? (v >> 8) & 0xFF : v & 0xFF;
    return v & 0xFFFF;
    }

void CSpu::Write(r_u32 off, r_u32 val, int size)
    {
    off &= 0x1FF;
    if (size == 4) { Write(off, val & 0xFFFF, 2); Write(off + 2, val >> 16, 2); return; }
    const r_u32 h = off >> 1;
    if (size == 1) { r_u32 cur = iReg[h]; val = (off & 1) ? ((cur & 0xFF) | ((val & 0xFF) << 8)) : ((cur & 0xFF00) | (val & 0xFF)); }
    val &= 0xFFFF;
    if (off == 0x19C || off == 0x19E || off == 0x1AE) return;                              // baca-saja
    iReg[h] = (r_u16)val;
    switch (off)
        {
        case 0x188: for (int i = 0; i < 16; i++) if (val & (1u << i)) KeyOn(i); break;
        case 0x18A: for (int i = 0; i < 8; i++)  if (val & (1u << i)) KeyOn(16 + i); break;
        case 0x18C: for (int i = 0; i < 16; i++) if (val & (1u << i)) KeyOff(i); break;
        case 0x18E: for (int i = 0; i < 8; i++)  if (val & (1u << i)) KeyOff(16 + i); break;
        case 0x1A6: iXferAddr = (val * 8) & 0x7FFFF; break;
        case 0x1A8: iRam[iXferAddr & 0x7FFFF] = (r_u8)val; iRam[(iXferAddr + 1) & 0x7FFFF] = (r_u8)(val >> 8); CheckIrq(iXferAddr, 2); iXferAddr = (iXferAddr + 2) & 0x7FFFF; break;
        case 0x1AA: if (!(val & 0x40)) iIrqFlag = false; break;                              // mematikan IRQ9 menghapus flag
        default:
            if (off < 0x180 && (off & 0xF) == 0xE) iVoice[off >> 4].repeat = (val * 8) & 0x7FFF0;   // alamat repeat
            break;
        }
    }

void CSpu::DmaWrite(r_u32 w)
    {
    for (int k = 0; k < 4; k++) iRam[(iXferAddr + k) & 0x7FFFF] = (r_u8)(w >> (8 * k));
    CheckIrq(iXferAddr, 4); iXferAddr = (iXferAddr + 4) & 0x7FFFF;
    }

r_u32 CSpu::DmaRead()
    {
    r_u32 w = 0; for (int k = 0; k < 4; k++) w |= (r_u32)iRam[(iXferAddr + k) & 0x7FFFF] << (8 * k);
    iXferAddr = (iXferAddr + 4) & 0x7FFFF; return w;
    }

// ---------------- save / load state ----------------
void CSpu::SaveState(CStateWriter& w) const
    {
    r_u32 misc[8] = { iEndx, iXferAddr, iIrqPending ? 1u : 0u, iIrqFlag ? 1u : 0u, iAcc, 0, 0, 0 };
    w.Section("SREG", iReg, (r_u32)sizeof(iReg)); w.Section("SVOC", iVoice, (r_u32)sizeof(iVoice)); w.Section("SMSC", misc, (r_u32)sizeof(misc));
    w.Section("SPUR", iRam, 0x80000);
    }
bool CSpu::LoadState(const CStateReader& r)
    {
    if (!r.Has("SREG", (r_u32)sizeof(iReg)) || !r.Has("SVOC", (r_u32)sizeof(iVoice)) || !r.Has("SMSC", 8 * 4) || !r.Has("SPUR", 0x80000)) return false;
    r_u32 misc[8]; r.Copy("SMSC", misc, sizeof(misc));
    r.Copy("SREG", iReg, (r_u32)sizeof(iReg)); r.Copy("SVOC", iVoice, (r_u32)sizeof(iVoice)); r.Copy("SPUR", iRam, 0x80000);
    iEndx = misc[0]; iXferAddr = misc[1]; iIrqPending = misc[2] != 0; iIrqFlag = misc[3] != 0; iAcc = misc[4];
    iHead = iTail = 0;                                   // buffer audio keluaran dikosongkan
    return true;
    }
