#include "Gpu.h"

static inline int SExt11(r_u32 v) { return (int)((v & 0x7FF) << 21) >> 21; }
static inline int Clamp(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

// ---- deteksi perubahan area tampil ----
// Persegi tampil di VRAM (piksel 16-bit). Setiap gambar/transfer yang beririsan dengannya menyalakan gDirty.
static bool gDirty = true;
static int  gDirtyX0 = 0, gDirtyY0 = 0, gDirtyX1 = 1023, gDirtyY1 = 511;
static int  gDvX0 = 0, gDvY0 = 0, gDvX1 = 1023, gDvY1 = 511;
static bool gDv24 = false;
// penghitung kerja untuk diagnosis log (murah: satu penjumlahan per segitiga/span)
unsigned gDbgPix = 0, gDbgTri = 0, gDbgRect = 0, gDbgXfer = 0;

static inline void MarkFullDirty()
    { gDirty = true; gDirtyX0 = 0; gDirtyY0 = 0; gDirtyX1 = 1023; gDirtyY1 = 511; }
static inline void MarkRect(int x0, int y0, int x1, int y1)
    {
    if (gDv24) { MarkFullDirty(); return; } // mode 24-bit tetap memakai jalur aman penuh
    if (x1 < gDvX0 || x0 > gDvX1 || y1 < gDvY0 || y0 > gDvY1) return;
    const int left = x0 > gDvX0 ? x0 : gDvX0, right = x1 < gDvX1 ? x1 : gDvX1;
    const int top = y0 > gDvY0 ? y0 : gDvY0, bottom = y1 < gDvY1 ? y1 : gDvY1;
    if (left <= right && top <= bottom)
        {
        const int ax = left - gDvX0, bx = right - gDvX0, ay = top - gDvY0, by = bottom - gDvY0;
        if (!gDirty) { gDirty = true; gDirtyX0 = ax; gDirtyX1 = bx; gDirtyY0 = ay; gDirtyY1 = by; }
        else { if (ax < gDirtyX0) gDirtyX0 = ax; if (bx > gDirtyX1) gDirtyX1 = bx; if (ay < gDirtyY0) gDirtyY0 = ay; if (by > gDirtyY1) gDirtyY1 = by; }
        }
    }
static inline void MarkWrapped(int x, int y, int w, int h)
    { if (x + w > 1024 || y + h > 512) MarkFullDirty(); else MarkRect(x, y, x + w - 1, y + h - 1); }

bool CGpu::TakeDirtyRect(int& x, int& y, int& w, int& h)
    {
    if (!gDirty) { x = y = w = h = 0; return false; }
    x = gDirtyX0; y = gDirtyY0; w = gDirtyX1 - gDirtyX0 + 1; h = gDirtyY1 - gDirtyY0 + 1;
    gDirty = false; gDirtyX0 = 1023; gDirtyY0 = 511; gDirtyX1 = 0; gDirtyY1 = 0;
    return true;
    }
void CGpu::MarkDirty() { MarkFullDirty(); }
void CGpu::MarkDirtyRect(int x, int y, int w, int h)
    {
    if (w <= 0 || h <= 0) return;
    if (x < 0) { w += x; x = 0; } if (y < 0) { h += y; y = 0; }
    if (x >= 1024 || y >= 512 || w <= 0 || h <= 0) return;
    if (x + w > 1024) w = 1024 - x; if (y + h > 512) h = 512 - y;
    const int x1 = x + w - 1, y1 = y + h - 1;
    if (!gDirty) { gDirty = true; gDirtyX0 = x; gDirtyX1 = x1; gDirtyY0 = y; gDirtyY1 = y1; }
    else { if (x < gDirtyX0) gDirtyX0 = x; if (x1 > gDirtyX1) gDirtyX1 = x1; if (y < gDirtyY0) gDirtyY0 = y; if (y1 > gDirtyY1) gDirtyY1 = y1; }
    }

void CGpu::UpdateDisplayRect()
    {
    int w, h; DisplaySize(w, h);
    if (iDispMode & 0x10) w = w * 3 / 2;                                // mode 24-bit: 1 piksel = 1,5 kata 16-bit
    gDv24 = (iDispMode & 0x10) != 0;
    gDvX0 = iDispX; gDvY0 = iDispY; gDvX1 = iDispX + w - 1; gDvY1 = iDispY + h - 1;
    if (gDvX1 > 1023 || gDvY1 > 511) { gDvX0 = 0; gDvY0 = 0; gDvX1 = 1023; gDvY1 = 511; }   // melewati tepi VRAM: anggap seluruh VRAM
    MarkFullDirty();
    }

CGpu::CGpu(r_u16* aVram) : iVram(aVram) { Reset(); }

void CGpu::Reset()
    {
    iGot = iNeed = 0; iPolyline = false; iXferIn = iXferOut = false; iReadLatch = 0;
    iTexX = iTexY = iSemi = iDepth = 0; iDither = iDrawDisp = iTexOff = iFlipX = iFlipY = false;
    iWinMaskX = iWinMaskY = iWinOffX = iWinOffY = 0;
    iAreaX1 = iAreaY1 = 0; iAreaX2 = 1023; iAreaY2 = 511; iOffX = iOffY = 0;
    iSetMask = iCheckMask = false;
    iDispX = iDispY = 0; iDispMode = 0; iDispOff = true; iDmaDir = 0; iIrq = false; iOdd = 0;
    UpdateDisplayRect();
    }

// ---------------- status & display ----------------
r_u32 CGpu::Status()
    {
    r_u32 s = 0;
    s |= (r_u32)(iTexX / 64) & 15; s |= (r_u32)(iTexY / 256) << 4; s |= (r_u32)iSemi << 5; s |= (r_u32)iDepth << 7;
    if (iDither) s |= 1u << 9;
    if (iDrawDisp) s |= 1u << 10;
    if (iSetMask) s |= 1u << 11;
    if (iCheckMask) s |= 1u << 12;
    s |= 1u << 13;                                   // field
    if (iTexOff) s |= 1u << 15;
    s |= ((iDispMode >> 6) & 1) << 16;               // hres 368
    s |= (iDispMode & 3) << 17;                      // hres
    s |= ((iDispMode >> 2) & 1) << 19;               // vres
    s |= ((iDispMode >> 3) & 1) << 20;               // video mode
    s |= ((iDispMode >> 4) & 1) << 21;               // 24-bit
    s |= ((iDispMode >> 5) & 1) << 22;               // interlace
    if (iDispOff) s |= 1u << 23;
    if (iIrq) s |= 1u << 24;
    s |= (1u << 26) | (1u << 28);                    // siap menerima perintah & blok DMA
    if (iXferOut) s |= 1u << 27;                     // siap mengirim VRAM ke CPU
    s |= (r_u32)iDmaDir << 29;
    r_u32 dreq = 0;
    switch (iDmaDir) { case 1: dreq = 1; break; case 2: dreq = 1; break; case 3: dreq = iXferOut ? 1 : 0; break; default: break; }
    s |= dreq << 25;
    iOdd ^= 1; s |= iOdd << 31;                      // garis ganjil/genap berganti tiap pembacaan
    return s;
    }

void CGpu::DisplaySize(int& w, int& h) const
    {
    static const int hres[4] = { 256, 320, 512, 640 };
    w = (iDispMode & 0x40) ? 368 : hres[iDispMode & 3];
    h = (iDispMode & 4) ? 480 : 240;
    }

void CGpu::Convert(r_u16* out, int stride) const
    {
    int w, h; DisplaySize(w, h);
    ConvertRect(out, stride, 0, 0, w, h);
    }

void CGpu::ConvertRect(r_u16* out, int stride, int firstX, int firstY, int rectW, int rectH) const
    {
    int w, h; DisplaySize(w, h);
    if (firstX < 0) { rectW += firstX; firstX = 0; }
    if (firstY < 0) { rectH += firstY; firstY = 0; }
    if (firstX >= w || firstY >= h || rectW <= 0 || rectH <= 0) return;
    if (firstX + rectW > w) rectW = w - firstX;
    if (firstY + rectH > h) rectH = h - firstY;
    if (iDispOff) { for (int y = 0; y < rectH; y++) for (int x = 0; x < rectW; x++) out[y * stride + x] = 0; return; }
    const bool bpp24 = (iDispMode & 0x10) != 0;
    const int sourceX = iDispX + firstX;
    const bool pairs = !bpp24 && !(sourceX & 1) && !(rectW & 1) && sourceX + rectW <= 1024 && !(stride & 1) && ((((unsigned long)out) & 3) == 0);
    for (int y = 0; y < rectH; y++)
        {
        const r_u16* row = iVram + ((iDispY + firstY + y) & 511) * 1024;
        r_u16* o = out + y * stride;
        if (pairs)
            {
            const r_u32* s32 = (const r_u32*)(row + sourceX); r_u32* d32 = (r_u32*)o;
            for (int i = 0, n = rectW >> 1; i < n; i++)
                { const r_u32 v = s32[i], green = v & 0x03E003E0u; d32[i] = ((v & 0x001F001Fu) << 11) | (green << 1) | ((green >> 4) & 0x00200020u) | ((v >> 10) & 0x001F001Fu); }
            }
        else if (!bpp24)
            for (int x = 0; x < rectW; x++)
                { const r_u32 v = row[(sourceX + x) & 1023], red = v & 31, green = (v >> 5) & 31, blue = (v >> 10) & 31; o[x] = (r_u16)((red << 11) | (((green << 1) | (green >> 4)) << 5) | blue); }
        else
            {
            const r_u8* bytes = (const r_u8*)row; const int base = (iDispX & 1023) * 2;
            for (int x = 0; x < rectW; x++)
                { const r_u8* p = bytes + ((base + (firstX + x) * 3) & 2047); o[x] = (r_u16)(((p[0] >> 3) << 11) | ((p[1] >> 2) << 5) | (p[2] >> 3)); }
            }
        }
    }

// ---------------- GP1 ----------------
void CGpu::Gp1(r_u32 w)
    {
    switch (w >> 24)
        {
        case 0x00: Reset(); break;
        case 0x01: iGot = iNeed = 0; iPolyline = false; break;
        case 0x02: iIrq = false; break;
        case 0x03: iDispOff = (w & 1) != 0; MarkFullDirty(); break;
        case 0x04: iDmaDir = w & 3; break;
        case 0x05: iDispX = w & 0x3FF; iDispY = (w >> 10) & 0x1FF; UpdateDisplayRect(); break;
        case 0x08: iDispMode = w & 0x7F; UpdateDisplayRect(); break;
        case 0x10: case 0x11: case 0x12: case 0x13: case 0x14: case 0x15: case 0x16: case 0x17: case 0x18: case 0x19: case 0x1A: case 0x1B: case 0x1C: case 0x1D: case 0x1E: case 0x1F:
            switch (w & 15)
                {
                case 2: iReadLatch = (iWinMaskX/8) | ((iWinMaskY/8) << 5) | ((iWinOffX/8) << 10) | ((iWinOffY/8) << 15); break;
                case 3: iReadLatch = (r_u32)iAreaX1 | ((r_u32)iAreaY1 << 10); break;
                case 4: iReadLatch = (r_u32)iAreaX2 | ((r_u32)iAreaY2 << 10); break;
                case 5: iReadLatch = ((r_u32)iOffX & 0x7FF) | (((r_u32)iOffY & 0x7FF) << 11); break;
                case 7: iReadLatch = 2; break;       // versi GPU
                default: break;
                }
            break;
        default: break;                              // 06/07 (rentang tampil) & 09 diabaikan
        }
    }

// ---------------- GP0 ----------------
int CGpu::WordsFor(r_u32 cmd) const
    {
    if (cmd == 0x02) return 3;
    if (cmd >= 0x20 && cmd <= 0x3F)
        { int v = (cmd & 8) ? 4 : 3; return 1 + v + ((cmd & 4) ? v : 0) + ((cmd & 0x10) ? v - 1 : 0); }
    if (cmd >= 0x40 && cmd <= 0x5F) return (cmd & 0x10) ? 4 : 3;
    if (cmd >= 0x60 && cmd <= 0x7F) return 2 + ((cmd & 4) ? 1 : 0) + (((cmd >> 3) & 3) == 0 ? 1 : 0);
    if (cmd >= 0x80 && cmd <= 0x9F) return 4;
    if (cmd >= 0xA0 && cmd <= 0xDF) return 3;
    return 1;
    }

void CGpu::Gp0(r_u32 w)
    {
    if (iXferIn) { XferWrite(w); return; }
    if (iPolyline)
        {
        if ((w & 0xF000F000u) == 0x50005000u) { iPolyline = false; return; }
        iLineBuf[iLineGot++] = w;
        if (iLineGot == iLineWords)
            {
            int idx = 0; V n; n.r = iLinePrev.r; n.g = iLinePrev.g; n.b = iLinePrev.b; n.u = n.v = 0;
            if (iLineCmd & 0x10) { r_u32 c = iLineBuf[idx++]; n.r = c & 255; n.g = (c >> 8) & 255; n.b = (c >> 16) & 255; }
            r_u32 xy = iLineBuf[idx]; n.x = SExt11(xy) + iOffX; n.y = SExt11(xy >> 16) + iOffY;
            DrawLine(iLinePrev, n, iLineCmd); iLinePrev = n; iLineGot = 0;
            }
        return;
        }
    if (iGot == 0) { iNeed = WordsFor(w >> 24); }
    iFifo[iGot++] = w;
    if (iGot == iNeed) { Execute(); if (!iXferIn && !iPolyline) iGot = 0; else iGot = 0; }
    }

void CGpu::SetTexPage(r_u32 tp)
    {
    iTexX = (int)(tp & 15) * 64; iTexY = (int)((tp >> 4) & 1) * 256; iSemi = (tp >> 5) & 3; iDepth = (tp >> 7) & 3;
    if (iDepth == 3) iDepth = 2;
    }

void CGpu::Execute()
    {
    const r_u32 w0 = iFifo[0]; const r_u32 cmd = w0 >> 24;
    if (cmd == 0x02) { FillRect(); return; }
    if (cmd >= 0x20 && cmd <= 0x3F) { DrawPoly(cmd); return; }
    if (cmd >= 0x40 && cmd <= 0x5F)
        {
        V a, b; int idx = 1;
        a.r = w0 & 255; a.g = (w0 >> 8) & 255; a.b = (w0 >> 16) & 255; a.u = a.v = 0;
        a.x = SExt11(iFifo[idx]) + iOffX; a.y = SExt11(iFifo[idx] >> 16) + iOffY; idx++;
        b = a;
        if (cmd & 0x10) { r_u32 c = iFifo[idx++]; b.r = c & 255; b.g = (c >> 8) & 255; b.b = (c >> 16) & 255; }
        b.x = SExt11(iFifo[idx]) + iOffX; b.y = SExt11(iFifo[idx] >> 16) + iOffY;
        DrawLine(a, b, cmd);
        if (cmd & 8) { iPolyline = true; iLineCmd = cmd; iLinePrev = b; iLineWords = (cmd & 0x10) ? 2 : 1; iLineGot = 0; }
        return;
        }
    if (cmd >= 0x60 && cmd <= 0x7F) { DrawRect(cmd); return; }
    if (cmd >= 0x80 && cmd <= 0x9F) { CopyVram(); return; }
    if (cmd >= 0xA0 && cmd <= 0xBF)
        {
        iXx = iFifo[1] & 0x3FF; iXy = (iFifo[1] >> 16) & 0x1FF;
        iXw = iFifo[2] & 0x3FF; if (!iXw) iXw = 1024;
        iXh = (iFifo[2] >> 16) & 0x1FF; if (!iXh) iXh = 512;
        iXcx = 0; iXcy = 0; iXferIn = true; gDbgXfer++; MarkWrapped(iXx, iXy, iXw, iXh); return;
        }
    if (cmd >= 0xC0 && cmd <= 0xDF)
        {
        iRx = iFifo[1] & 0x3FF; iRy = (iFifo[1] >> 16) & 0x1FF;
        iRw = iFifo[2] & 0x3FF; if (!iRw) iRw = 1024;
        iRh = (iFifo[2] >> 16) & 0x1FF; if (!iRh) iRh = 512;
        iRcx = 0; iRcy = 0; iXferOut = true; return;
        }
    switch (cmd)
        {
        case 0xE1: SetTexPage(w0); iDither = (w0 >> 9) & 1; iDrawDisp = (w0 >> 10) & 1; iTexOff = (w0 >> 11) & 1; iFlipX = (w0 >> 12) & 1; iFlipY = (w0 >> 13) & 1; break;
        case 0xE2: iWinMaskX = (int)(w0 & 31) * 8; iWinMaskY = (int)((w0 >> 5) & 31) * 8; iWinOffX = (int)((w0 >> 10) & 31) * 8; iWinOffY = (int)((w0 >> 15) & 31) * 8; break;
        case 0xE3: iAreaX1 = w0 & 0x3FF; iAreaY1 = (w0 >> 10) & 0x3FF; break;
        case 0xE4: iAreaX2 = w0 & 0x3FF; iAreaY2 = (w0 >> 10) & 0x3FF; break;
        case 0xE5: iOffX = SExt11(w0); iOffY = SExt11(w0 >> 11); break;
        case 0xE6: iSetMask = w0 & 1; iCheckMask = (w0 >> 1) & 1; break;
        case 0x1F: iIrq = true; break;
        default: break;                                  // NOP / clear cache
        }
    }

// ---------------- transfer VRAM ----------------
void CGpu::XferWrite(r_u32 w)
    {
    // Jalur umum dua piksel per kata: tanpa mask, tulis pasangan sekaligus
    // bila keduanya berada pada baris VRAM yang sama dan tidak melewati tepi.
    // Kondisi sempit ini menjaga perilaku wrap dan lebar ganjil tetap identik.
    if (iXferIn && !iCheckMask && !iSetMask && iXcx + 1 < iXw)
        {
        const int x = (iXx + iXcx) & 1023, y = (iXy + iXcy) & 511;
        if (x != 1023)
            {
            r_u16* d = iVram + y * 1024 + x;
            d[0] = (r_u16)w; d[1] = (r_u16)(w >> 16);
            iXcx += 2;
            if (iXcx == iXw) { iXcx = 0; if (++iXcy == iXh) { iXferIn = false; MarkWrapped(iXx, iXy, iXw, iXh); } }
            return;
            }
        }
    for (int k = 0; k < 2 && iXferIn; k++)
        {
        r_u16 px = (r_u16)(w >> (16 * k));
        int x = (iXx + iXcx) & 1023, y = (iXy + iXcy) & 511;
        if (!(iCheckMask && (iVram[y * 1024 + x] & 0x8000))) iVram[y * 1024 + x] = (r_u16)(px | (iSetMask ? 0x8000 : 0));
        if (++iXcx == iXw) { iXcx = 0; if (++iXcy == iXh) { iXferIn = false; MarkWrapped(iXx, iXy, iXw, iXh); } }
        }
    }

r_u32 CGpu::ReadData()
    {
    if (!iXferOut) return iReadLatch;
    r_u32 out = 0;
    for (int k = 0; k < 2 && iXferOut; k++)
        {
        int x = (iRx + iRcx) & 1023, y = (iRy + iRcy) & 511;
        out |= (r_u32)iVram[y * 1024 + x] << (16 * k);
        if (++iRcx == iRw) { iRcx = 0; if (++iRcy == iRh) iXferOut = false; }
        }
    iReadLatch = out; return out;
    }

void CGpu::FillRect()
    {
    r_u32 c = iFifo[0];
    r_u16 px = (r_u16)(((c & 255) >> 3) | ((((c >> 8) & 255) >> 3) << 5) | ((((c >> 16) & 255) >> 3) << 10));
    int x = iFifo[1] & 0x3F0, y = (iFifo[1] >> 16) & 0x1FF;
    int w = (int)(((iFifo[2] & 0x3FF) + 0xF) & ~0xFu), h = (iFifo[2] >> 16) & 0x1FF;
    MarkWrapped(x, y, w, h);
    for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) iVram[((y + j) & 511) * 1024 + ((x + i) & 1023)] = px;
    }

void CGpu::CopyVram()
    {
    int sx = iFifo[1] & 0x3FF, sy = (iFifo[1] >> 16) & 0x1FF, dx = iFifo[2] & 0x3FF, dy = (iFifo[2] >> 16) & 0x1FF;
    int w = iFifo[3] & 0x3FF; if (!w) w = 1024; int h = (iFifo[3] >> 16) & 0x1FF; if (!h) h = 512;
    MarkWrapped(dx, dy, w, h);
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++)
            {
            r_u16 v = iVram[((sy + j) & 511) * 1024 + ((sx + i) & 1023)];
            r_u16& d = iVram[((dy + j) & 511) * 1024 + ((dx + i) & 1023)];
            if (!(iCheckMask && (d & 0x8000))) d = (r_u16)(v | (iSetMask ? 0x8000 : 0));
            }
    }

// ---------------- piksel & tekstur ----------------
r_u32 CGpu::Texel(int u, int v, r_u32 clut) const
    {
    u = (u & ~iWinMaskX) | (iWinOffX & iWinMaskX); v = (v & ~iWinMaskY) | (iWinOffY & iWinMaskY);
    u &= 255; v &= 255;
    int row = (iTexY + v) & 511;
    if (iDepth == 2) return iVram[row * 1024 + ((iTexX + u) & 1023)];
    int cx = (int)(clut & 0x3F) * 16, cy = (int)((clut >> 6) & 0x1FF);
    if (iDepth == 0)
        { r_u32 word = iVram[row * 1024 + ((iTexX + u / 4) & 1023)]; r_u32 idx = (word >> ((u & 3) * 4)) & 15; return iVram[cy * 1024 + ((cx + (int)idx) & 1023)]; }
    r_u32 word = iVram[row * 1024 + ((iTexX + u / 2) & 1023)]; r_u32 idx = (word >> ((u & 1) * 8)) & 255;
    return iVram[cy * 1024 + ((cx + (int)idx) & 1023)];
    }

void CGpu::Pixel(int x, int y, int r, int g, int b, bool textured, r_u32 texel, bool semi)
    {
    if (x < iAreaX1 || x > iAreaX2 || y < iAreaY1 || y > iAreaY2) return;
    if (x < 0 || x > 1023 || y < 0 || y > 511) return;
    PixelFast(x, y, r, g, b, textured, texel, semi);
    }

void CGpu::PixelFast(int x, int y, int r, int g, int b, bool textured, r_u32 texel, bool semi)
    {
    r_u16& dst = iVram[y * 1024 + x];
    if (iCheckMask && (dst & 0x8000)) return;
    int R = Clamp(r, 0, 255) >> 3, G = Clamp(g, 0, 255) >> 3, B = Clamp(b, 0, 255) >> 3;
    if (semi && (!textured || (texel & 0x8000)))
        {
        int br = dst & 31, bg = (dst >> 5) & 31, bb = (dst >> 10) & 31;
        switch (iSemi)
            {
            case 0: R = (br + R) / 2; G = (bg + G) / 2; B = (bb + B) / 2; break;
            case 1: R = br + R; G = bg + G; B = bb + B; break;
            case 2: R = br - R; G = bg - G; B = bb - B; break;
            default: R = br + R / 4; G = bg + G / 4; B = bb + B / 4; break;
            }
        R = Clamp(R, 0, 31); G = Clamp(G, 0, 31); B = Clamp(B, 0, 31);
        }
    dst = (r_u16)(R | (G << 5) | (B << 10) | (iSetMask ? 0x8000 : 0));
    }

// modulasi tekstur: warna 128 = netral
static inline void Modulate(r_u32 texel, int cr, int cg, int cb, bool raw, int& r, int& g, int& b)
    {
    int tr = (texel & 31) << 3, tg = ((texel >> 5) & 31) << 3, tb = ((texel >> 10) & 31) << 3;
    if (raw) { r = tr; g = tg; b = tb; }
    else { r = (tr * cr) >> 7; g = (tg * cg) >> 7; b = (tb * cb) >> 7; }
    }

// ---------------- poligon ----------------
void CGpu::DrawPoly(r_u32 cmd)
    {
    const bool quad = cmd & 8, tex = cmd & 4, gour = cmd & 0x10;
    const int nv = quad ? 4 : 3;
    V v[4]; r_u32 clut = 0; int idx = 1;
    for (int i = 0; i < nv; i++)
        {
        r_u32 c = (i > 0 && gour) ? iFifo[idx++] : iFifo[0];
        if (i == 0 || gour) { v[i].r = c & 255; v[i].g = (c >> 8) & 255; v[i].b = (c >> 16) & 255; }
        else { v[i].r = v[0].r; v[i].g = v[0].g; v[i].b = v[0].b; }
        r_u32 xy = iFifo[idx++];
        v[i].x = SExt11(xy) + iOffX; v[i].y = SExt11(xy >> 16) + iOffY; v[i].u = v[i].v = 0;
        if (tex)
            {
            r_u32 uv = iFifo[idx++]; v[i].u = uv & 255; v[i].v = (uv >> 8) & 255;
            if (i == 0) clut = uv >> 16;
            if (i == 1) SetTexPage(uv >> 16);
            }
        }
    DrawTri(v[0], v[1], v[2], cmd, clut);
    if (quad) DrawTri(v[1], v[2], v[3], cmd, clut);
    }

static inline int TopLeftBias(int ax, int ay, int bx, int by)
    { int dy = by - ay, dx = bx - ax; return (dy < 0 || (dy == 0 && dx > 0)) ? 0 : -1; }
static inline int FloorDiv(int n, int d) { int q = n / d; if ((n % d != 0) && (n < 0)) q--; return q; }      // d > 0
static inline int CeilDiv(int n, int d)  { int q = n / d; if ((n % d != 0) && (n > 0)) q++; return q; }      // d > 0

static const int kInterpBias = 0;                                 // hasil penyetelan: selisih terkecil terhadap interpolasi eksak
// Segitiga: edge function bertahap (32-bit), rentang x per baris dihitung langsung, atribut (warna/UV) dengan gradien 16.16
// -- tanpa pembagian 64-bit per piksel. Cakupan piksel sama dengan versi sebelumnya (aturan top-left).

// ---------------- jalur cepat rasterizer (tanpa semi-transparan, tanpa cek mask, tanpa window tekstur) ----------------
// Hasil piksel identik dengan jalur umum (Texel + Modulate + PixelFast); dipakai untuk kasus yang paling sering.
struct TFastCtx { r_u16* vram; int texX, texY, cx, cy; r_u32 setMask; bool raw; };

static inline int Fetch15(const TFastCtx& c, int row, int u) { return c.vram[row * 1024 + ((c.texX + u) & 1023)]; }

template<int DEPTH> static inline r_u32 FastTexel(const TFastCtx& c, int u, int v)
    {
    const int row = (c.texY + v) & 511;
    if (DEPTH == 2) return c.vram[row * 1024 + ((c.texX + u) & 1023)];
    if (DEPTH == 0)
        { r_u32 word = c.vram[row * 1024 + ((c.texX + (u >> 2)) & 1023)]; r_u32 idx = (word >> ((u & 3) * 4)) & 15; return c.vram[c.cy * 1024 + ((c.cx + (int)idx) & 1023)]; }
    r_u32 word = c.vram[row * 1024 + ((c.texX + (u >> 1)) & 1023)]; r_u32 idx = (word >> ((u & 1) * 8)) & 255;
    return c.vram[c.cy * 1024 + ((c.cx + (int)idx) & 1023)];
    }

static inline int Clamp255(int v) { return v < 0 ? 0 : (v > 255 ? 255 : v); }

template<bool GOUR, bool TEX, int DEPTH>
static void FastSpan(const TFastCtx& c, int y, int x0, int n, unsigned* cur, const int* gx, int fr, int fg, int fb)
    {
    r_u16* d = c.vram + y * 1024 + x0;
    unsigned c0 = cur[0], c1 = cur[1], c2 = cur[2], c3 = cur[3], c4 = cur[4];
    const unsigned g0 = (unsigned)gx[0], g1 = (unsigned)gx[1], g2 = (unsigned)gx[2], g3 = (unsigned)gx[3], g4 = (unsigned)gx[4];
    const r_u32 flat = (r_u32)((Clamp255(fr) >> 3) | ((Clamp255(fg) >> 3) << 5) | ((Clamp255(fb) >> 3) << 10)) | c.setMask;
    for (; n > 0; n--, d++)
        {
        int r = fr, g = fg, b = fb;
        if (GOUR) { r = (int)c0 >> 16; g = (int)c1 >> 16; b = (int)c2 >> 16; }
        if (TEX)
            {
            int u = (int)c3 >> 16, v = (int)c4 >> 16;
            u = u < 0 ? 0 : (u > 255 ? 255 : u); v = v < 0 ? 0 : (v > 255 ? 255 : v);
            r_u32 t = FastTexel<DEPTH>(c, u, v);
            if (t != 0)
                {
                int tr = (t & 31) << 3, tg = ((t >> 5) & 31) << 3, tb = ((t >> 10) & 31) << 3;
                if (!c.raw) { tr = (tr * r) >> 7; tg = (tg * g) >> 7; tb = (tb * b) >> 7; }
                *d = (r_u16)((Clamp255(tr) >> 3) | ((Clamp255(tg) >> 3) << 5) | ((Clamp255(tb) >> 3) << 10) | c.setMask);
                }
            c3 += g3; c4 += g4;
            }
        else if (GOUR) *d = (r_u16)((Clamp255(r) >> 3) | ((Clamp255(g) >> 3) << 5) | ((Clamp255(b) >> 3) << 10) | c.setMask);
        else *d = (r_u16)flat;
        if (GOUR) { c0 += g0; c1 += g1; c2 += g2; }
        }
    }

static void FastSpanDispatch(const TFastCtx& c, int depth, bool gour, bool tex, int y, int x0, int n, unsigned* cur, const int* gx, int fr, int fg, int fb)
    {
    if (!tex)
        {
        if (gour) FastSpan<true, false, 0>(c, y, x0, n, cur, gx, fr, fg, fb); else FastSpan<false, false, 0>(c, y, x0, n, cur, gx, fr, fg, fb);
        return;
        }
    if (depth == 2) { if (gour) FastSpan<true, true, 2>(c, y, x0, n, cur, gx, fr, fg, fb); else FastSpan<false, true, 2>(c, y, x0, n, cur, gx, fr, fg, fb); }
    else if (depth == 0) { if (gour) FastSpan<true, true, 0>(c, y, x0, n, cur, gx, fr, fg, fb); else FastSpan<false, true, 0>(c, y, x0, n, cur, gx, fr, fg, fb); }
    else { if (gour) FastSpan<true, true, 1>(c, y, x0, n, cur, gx, fr, fg, fb); else FastSpan<false, true, 1>(c, y, x0, n, cur, gx, fr, fg, fb); }
    }

void CGpu::DrawTri(const V& a0, const V& b0, const V& c0, r_u32 cmd, r_u32 clut)
    {
    const bool tex = cmd & 4, gour = cmd & 0x10, semi = cmd & 2, raw = cmd & 1;
    const V* A = &a0; const V* B = &b0; const V* C = &c0;
    int area = (B->x - A->x) * (C->y - A->y) - (B->y - A->y) * (C->x - A->x);
    if (area == 0) return;
    if (area < 0) { const V* t = B; B = C; C = t; area = -area; }
    int minx = A->x, maxx = A->x, miny = A->y, maxy = A->y;
    const V* P[3] = { A, B, C };
    for (int i = 1; i < 3; i++) { if (P[i]->x < minx) minx = P[i]->x; if (P[i]->x > maxx) maxx = P[i]->x; if (P[i]->y < miny) miny = P[i]->y; if (P[i]->y > maxy) maxy = P[i]->y; }
    if (maxx - minx > 1023 || maxy - miny > 511) return;                 // PS1 membuang poligon terlalu besar
    minx = Clamp(minx, iAreaX1, iAreaX2); maxx = Clamp(maxx, iAreaX1, iAreaX2);
    { const int ay2 = iAreaY2 > 511 ? 511 : iAreaY2;                       // VRAM hanya 512 baris
      miny = Clamp(miny, iAreaY1, ay2); maxy = Clamp(maxy, iAreaY1, ay2); }
    if (minx > maxx || miny > maxy) return;
    MarkRect(minx, miny, maxx, maxy); gDbgTri++; gDbgPix += (unsigned)((maxx - minx + 1) * (maxy - miny + 1) / 2);   // piksel ~ setengah kotak pembatas

    // edge: wA = E(B,C,p), wB = E(C,A,p), wC = E(A,B,p);  E(p0,p1,p) = (p1.x-p0.x)*(p.y-p0.y) - (p1.y-p0.y)*(p.x-p0.x)
    const int dxA = -(C->y - B->y), dyA = (C->x - B->x);
    const int dxB = -(A->y - C->y), dyB = (A->x - C->x);
    const int dxC = -(B->y - A->y), dyC = (B->x - A->x);
    const int bA = TopLeftBias(B->x, B->y, C->x, C->y), bB = TopLeftBias(C->x, C->y, A->x, A->y), bC = TopLeftBias(A->x, A->y, B->x, B->y);
    int wA = dyA * (miny - B->y) + dxA * (minx - B->x) + bA;
    int wB = dyB * (miny - C->y) + dxB * (minx - C->x) + bB;
    int wC = dyC * (miny - A->y) + dxC * (minx - A->x) + bC;

    // gradien atribut (16.16): nilai(x,y) = nilai(minx,miny) + gx*(x-minx) + gy*(y-miny)
    const int nAttr = tex ? 5 : 3;
    long long base[5] = {0,0,0,0,0}; int gx[5] = {0,0,0,0,0}, gy[5] = {0,0,0,0,0};
    int flat[3] = { A->r, A->g, A->b };
    if (gour || tex)
        {
        const int va[5] = { A->r, A->g, A->b, A->u, A->v }, vb[5] = { B->r, B->g, B->b, B->u, B->v }, vc[5] = { C->r, C->g, C->b, C->u, C->v };
        const int wa0 = wA - bA, wb0 = wB - bB, wc0 = wC - bC;
        for (int k = 0; k < nAttr; k++)
            {
            if (k < 3 && !gour) continue;
            gx[k] = (int)((((long long)dxA * va[k] + (long long)dxB * vb[k] + (long long)dxC * vc[k]) * 65536LL) / area);
            gy[k] = (int)((((long long)dyA * va[k] + (long long)dyB * vb[k] + (long long)dyC * vc[k]) * 65536LL) / area);
            base[k] = (((long long)wa0 * va[k] + (long long)wb0 * vb[k] + (long long)wc0 * vc[k]) * 65536LL) / area + kInterpBias;
            }
        }

    const bool fast = !iCheckMask && !semi && iWinMaskX == 0 && iWinMaskY == 0;
    TFastCtx fctx; fctx.vram = iVram; fctx.texX = iTexX; fctx.texY = iTexY; fctx.cx = (int)(clut & 0x3F) * 16; fctx.cy = (int)((clut >> 6) & 0x1FF);
    fctx.setMask = iSetMask ? 0x8000 : 0; fctx.raw = raw;
    for (int y = miny; y <= maxy; y++, wA += dyA, wB += dyB, wC += dyC)
        {
        // rentang x dalam baris: w_i + dx_i * t >= 0, t = x - minx
        int lo = 0, hi = maxx - minx; bool empty = false;
        if (dxA > 0) lo = lo > CeilDiv(-wA, dxA) ? lo : CeilDiv(-wA, dxA); else if (dxA < 0) { int t = FloorDiv(wA, -dxA); if (t < hi) hi = t; } else if (wA < 0) empty = true;
        if (dxB > 0) lo = lo > CeilDiv(-wB, dxB) ? lo : CeilDiv(-wB, dxB); else if (dxB < 0) { int t = FloorDiv(wB, -dxB); if (t < hi) hi = t; } else if (wB < 0) empty = true;
        if (dxC > 0) lo = lo > CeilDiv(-wC, dxC) ? lo : CeilDiv(-wC, dxC); else if (dxC < 0) { int t = FloorDiv(wC, -dxC); if (t < hi) hi = t; } else if (wC < 0) empty = true;
        if (empty || lo > hi) { for (int k = 0; k < nAttr; k++) base[k] += gy[k]; continue; }

        if (fast)
            {
            unsigned cu[5] = { 0, 0, 0, 0, 0 };
            for (int k = 0; k < nAttr; k++) cu[k] = (unsigned)(base[k] + (long long)gx[k] * lo);
            FastSpanDispatch(fctx, iDepth, gour, tex, y, minx + lo, hi - lo + 1, cu, gx, flat[0], flat[1], flat[2]);
            for (int k = 0; k < nAttr; k++) base[k] += gy[k];
            continue;
            }
        long long cur[5]; for (int k = 0; k < nAttr; k++) cur[k] = base[k] + (long long)gx[k] * lo;
        for (int x = minx + lo; x <= minx + hi; x++)
            {
            int r = flat[0], g = flat[1], b = flat[2];
            if (gour) { r = (int)(cur[0] >> 16); g = (int)(cur[1] >> 16); b = (int)(cur[2] >> 16); }
            if (tex)
                {
                int u = Clamp((int)(cur[3] >> 16), 0, 255), v = Clamp((int)(cur[4] >> 16), 0, 255);
                r_u32 t = Texel(u, v, clut);
                if (t != 0)                                                  // texel 0 = transparan
                    { int rr, gg, bb; Modulate(t, r, g, b, raw, rr, gg, bb); PixelFast(x, y, rr, gg, bb, true, t, semi); }
                }
            else PixelFast(x, y, r, g, b, false, 0, semi);
            if (gour || tex) for (int k = 0; k < nAttr; k++) cur[k] += gx[k];
            }
        for (int k = 0; k < nAttr; k++) base[k] += gy[k];
        }
    }

// ---------------- persegi ----------------

template<int DEPTH>
static void FastRectTex(const TFastCtx& c, int x, int y, int xa, int xb, int ya, int yb, int u0, int v0, bool flipX, bool flipY, int cr, int cg, int cb)
    {
    for (int j = ya; j <= yb; j++)
        {
        const int jj = j - y; int v = (flipY ? (v0 - jj) : (v0 + jj)) & 255;
        r_u16* d = c.vram + j * 1024 + xa;
        for (int i = xa; i <= xb; i++, d++)
            {
            const int ii = i - x; int u = (flipX ? (u0 - ii) : (u0 + ii)) & 255;
            r_u32 t = FastTexel<DEPTH>(c, u, v);
            if (t == 0) continue;
            int tr = (t & 31) << 3, tg = ((t >> 5) & 31) << 3, tb = ((t >> 10) & 31) << 3;
            if (!c.raw) { tr = (tr * cr) >> 7; tg = (tg * cg) >> 7; tb = (tb * cb) >> 7; }
            *d = (r_u16)((Clamp255(tr) >> 3) | ((Clamp255(tg) >> 3) << 5) | ((Clamp255(tb) >> 3) << 10) | c.setMask);
            }
        }
    }

void CGpu::DrawRect(r_u32 cmd)
    {
    const bool tex = cmd & 4, semi = cmd & 2, raw = cmd & 1; const int size = (cmd >> 3) & 3;
    r_u32 c = iFifo[0]; int idx = 1;
    int cr = c & 255, cg = (c >> 8) & 255, cb = (c >> 16) & 255;
    int x = SExt11(iFifo[idx]) + iOffX, y = SExt11(iFifo[idx] >> 16) + iOffY; idx++;
    int u0 = 0, v0 = 0; r_u32 clut = 0;
    if (tex) { r_u32 uv = iFifo[idx++]; u0 = uv & 255; v0 = (uv >> 8) & 255; clut = uv >> 16; }
    int w, h;
    if (size == 0) { w = iFifo[idx] & 0x3FF; h = (iFifo[idx] >> 16) & 0x1FF; }
    else if (size == 1) { w = h = 1; } else if (size == 2) { w = h = 8; } else { w = h = 16; }
    if (!iCheckMask && !semi && iWinMaskX == 0 && iWinMaskY == 0)
        {
        int xa = x > iAreaX1 ? x : iAreaX1, xb = (x + w - 1) < iAreaX2 ? (x + w - 1) : iAreaX2;
        int ya = y > iAreaY1 ? y : iAreaY1, yb = (y + h - 1) < iAreaY2 ? (y + h - 1) : iAreaY2;
        if (xa < 0) xa = 0; if (xb > 1023) xb = 1023; if (ya < 0) ya = 0; if (yb > 511) yb = 511;
        if (xa > xb || ya > yb) return;
        MarkRect(xa, ya, xb, yb); gDbgRect++; gDbgPix += (unsigned)((xb - xa + 1) * (yb - ya + 1));
        TFastCtx fc; fc.vram = iVram; fc.texX = iTexX; fc.texY = iTexY; fc.cx = (int)(clut & 0x3F) * 16; fc.cy = (int)((clut >> 6) & 0x1FF);
        fc.setMask = iSetMask ? 0x8000 : 0; fc.raw = raw;
        if (!tex)
            {
            const r_u16 col = (r_u16)((Clamp255(cr) >> 3) | ((Clamp255(cg) >> 3) << 5) | ((Clamp255(cb) >> 3) << 10) | fc.setMask);
            for (int j = ya; j <= yb; j++) { r_u16* d = iVram + j * 1024 + xa; for (int i = xa; i <= xb; i++) *d++ = col; }
            }
        else if (iDepth == 2) FastRectTex<2>(fc, x, y, xa, xb, ya, yb, u0, v0, iFlipX, iFlipY, cr, cg, cb);
        else if (iDepth == 0) FastRectTex<0>(fc, x, y, xa, xb, ya, yb, u0, v0, iFlipX, iFlipY, cr, cg, cb);
        else FastRectTex<1>(fc, x, y, xa, xb, ya, yb, u0, v0, iFlipX, iFlipY, cr, cg, cb);
        return;
        }
    MarkRect(x, y, x + w - 1, y + h - 1);
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++)
            {
            if (tex)
                {
                int u = iFlipX ? (u0 - i) : (u0 + i), v = iFlipY ? (v0 - j) : (v0 + j);
                r_u32 t = Texel(u, v, clut); if (t == 0) continue;
                int rr, gg, bb; Modulate(t, cr, cg, cb, raw, rr, gg, bb);
                Pixel(x + i, y + j, rr, gg, bb, true, t, semi);
                }
            else Pixel(x + i, y + j, cr, cg, cb, false, 0, semi);
            }
    }

// ---------------- garis ----------------
void CGpu::DrawLine(const V& a, const V& b, r_u32 cmd)
    {
    const bool gour = cmd & 0x10, semi = cmd & 2;
    int dx = b.x - a.x, dy = b.y - a.y; int n = (dx < 0 ? -dx : dx); int ady = (dy < 0 ? -dy : dy); if (ady > n) n = ady;
    if (n > 1023) return;
    MarkRect(a.x < b.x ? a.x : b.x, a.y < b.y ? a.y : b.y, a.x > b.x ? a.x : b.x, a.y > b.y ? a.y : b.y);
    for (int i = 0; i <= n; i++)
        {
        int x = n ? a.x + dx * i / n : a.x, y = n ? a.y + dy * i / n : a.y;
        int r = a.r, g = a.g, bl = a.b;
        if (gour && n) { r = a.r + (b.r - a.r) * i / n; g = a.g + (b.g - a.g) * i / n; bl = a.b + (b.b - a.b) * i / n; }
        Pixel(x, y, r, g, bl, false, 0, semi);
        }
    }

// ---------------- save / load state ----------------
void CGpu::SaveState(CStateWriter& w) const { w.Section("GPU0", this, (r_u32)sizeof(CGpu)); }
bool CGpu::LoadState(const CStateReader& r)
    {
    if (!r.Has("GPU0", (r_u32)sizeof(CGpu))) return false;
    r_u16* keep = iVram;                                 // pointer VRAM milik pemanggil tidak ikut ditimpa
    r.Copy("GPU0", this, (r_u32)sizeof(CGpu)); iVram = keep; UpdateDisplayRect(); return true;
    }
