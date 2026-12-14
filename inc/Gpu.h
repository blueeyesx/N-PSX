// GPU PS1: prosesor perintah GP0/GP1 + rasterizer software ke VRAM 1024x512 (15-bit). C++ murni.
#ifndef GPU_H
#define GPU_H
#include "R3000.h"
#include "StateIO.h"

class CGpu
    {
public:
    explicit CGpu(r_u16* aVram1024x512);        // VRAM milik pemanggil
    void  Reset();
    void  Gp0(r_u32 aWord);                     // 0x1F801810 (tulis)
    void  Gp1(r_u32 aWord);                     // 0x1F801814 (tulis)
    r_u32 Status();                             // 0x1F801814 (baca)
    r_u32 ReadData();                           // 0x1F801810 (baca)
    void  DisplaySize(int& aW, int& aH) const;
    // Ubah area tampil menjadi RGB565 (stride dalam piksel). Hitam bila tampilan dimatikan.
    void  Convert(r_u16* aOut, int aStride) const;
    void  ConvertRect(r_u16* aOut, int aStride, int aFirstX, int aFirstY, int aWidth, int aHeight) const;
    // Penanda "area tampil berubah" (dipakai core agar tidak mengonversi + mengunggah layar yang sama berulang kali).
    // Sengaja disimpan di variabel statis Gpu.cpp, BUKAN anggota kelas: ukuran CGpu = format save state (GPU0) tidak berubah.
    static bool TakeDirtyRect(int& aX, int& aY, int& aWidth, int& aHeight); // persegi tampilan yang berubah
    static void MarkDirty();                    // paksa seluruh layar tampil ulang
    static void MarkDirtyRect(int aX, int aY, int aWidth, int aHeight); // pulihkan persegi setelah upload ditunda
    void  SaveState(CStateWriter& aW) const;      // keadaan internal (VRAM disimpan terpisah oleh pemilik)
    bool  LoadState(const CStateReader& aR);

private:
    struct V { int x, y, r, g, b, u, v; };
    int   WordsFor(r_u32 aCmd) const;
    void  Execute();
    void  DrawPoly(r_u32 cmd);
    void  DrawTri(const V& a, const V& b, const V& c, r_u32 cmd, r_u32 clut);
    void  DrawRect(r_u32 cmd);
    void  DrawLine(const V& a, const V& b, r_u32 cmd);
    void  FillRect();
    void  CopyVram();
    void  Pixel(int x, int y, int r, int g, int b, bool textured, r_u32 texel, bool semi);        // dengan pemeriksaan draw area
    void  PixelFast(int x, int y, int r, int g, int b, bool textured, r_u32 texel, bool semi);    // tanpa pemeriksaan draw area (sudah di-clip)
    r_u32 Texel(int u, int v, r_u32 clut) const;
    void  XferWrite(r_u32 w);
    void  SetTexPage(r_u32 tp);
    void  UpdateDisplayRect();                  // hitung ulang persegi tampil di VRAM (untuk deteksi perubahan)

    r_u16* iVram;
    // GP0 fifo
    r_u32 iFifo[16]; int iGot, iNeed;
    bool  iPolyline; r_u32 iLineCmd; V iLinePrev; int iLineWords, iLineGot; r_u32 iLineBuf[2];
    // transfer CPU->VRAM / VRAM->CPU
    bool  iXferIn;  int iXx, iXy, iXw, iXh, iXcx, iXcy;
    bool  iXferOut; int iRx, iRy, iRw, iRh, iRcx, iRcy;
    r_u32 iReadLatch;
    // draw mode
    int   iTexX, iTexY, iSemi, iDepth; bool iDither, iDrawDisp, iTexOff, iFlipX, iFlipY;
    int   iWinMaskX, iWinMaskY, iWinOffX, iWinOffY;
    int   iAreaX1, iAreaY1, iAreaX2, iAreaY2, iOffX, iOffY;
    bool  iSetMask, iCheckMask;
    // display
    int   iDispX, iDispY; r_u32 iDispMode; bool iDispOff; int iDmaDir; bool iIrq;
    mutable r_u32 iOdd;
    };
#endif
