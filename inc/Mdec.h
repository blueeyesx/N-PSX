// MDEC PS1: dekoder makroblok video (dekuantisasi + IDCT + YUV->RGB). C++ murni.
// Game sendiri yang menjalankan dekode VLC (DecDCTvlc) di CPU lalu mengirim aliran run/level ke MDEC lewat DMA kanal 0;
// hasil piksel dibaca lewat DMA kanal 1. Format keluaran: 15 bit, 24 bit, atau monokrom 4/8 bit.
#ifndef MDEC_H
#define MDEC_H
#include "R3000.h"
#include "StateIO.h"

class CMdec
    {
public:
    CMdec();
    void  Reset();
    void  WriteWord(r_u32 aWord);       // 0x1F801820 tulis: kata perintah atau parameter
    r_u32 ReadWord();                   // 0x1F801820 baca: kata keluaran (0 bila kosong)
    r_u32 Status() const;               // 0x1F801824 baca
    void  WriteControl(r_u32 aVal);     // 0x1F801824 tulis: bit31 reset, bit30 aktifkan DMA masuk, bit29 aktifkan DMA keluar
    int   iDbgCmds, iDbgMacroblocks;    // statistik diagnosis
    int   OutWords() const { return (iHead - iTail + KFifo) % KFifo; }
    void  SaveState(CStateWriter& aW) const;
    bool  LoadState(const CStateReader& aR);
    enum { KFifo = 32768 };             // kapasitas FIFO keluaran (kata)
private:
    void  Halfword(r_u32 aHw);          // satu halfword aliran run/level
    void  FinishBlock();
    void  Idct(const int* aCoef, int* aOut);
    void  OutputMacroblock();
    void  PushWord(r_u32 aW);
    // status perintah
    int   iState;                       // 0 menunggu perintah, 1 decode, 2 tabel kuantisasi, 3 tabel skala
    r_u32 iCmd; int iRemaining;         // kata parameter tersisa
    int   iDepth; bool iSigned, iBit15;
    r_u32 iCtrl;
    // tabel
    r_u8  iQuant[2][64];                // [0] luminans, [1] krominans (urutan raster)
    r_s16 iScale[64];
    int   iTabWords;                    // indeks kata saat memuat tabel
    // dekoder streaming
    int   iBlk, iPos, iQScale; int iCoef[64];
    int   iPix[6][64];                  // hasil IDCT: Cr, Cb, Y1..Y4
    // FIFO keluaran
    r_u32* iFifo; int iHead, iTail;
    bool  iHaveHalf; r_u32 iHalfWord;   // untuk menggabungkan halfword saat penulisan 24-bit berurutan
    public: ~CMdec();
    };
#endif
