// Dynarec MIPS R3000 -> ARM (ARMv5T, mode ARM) untuk blok yang sudah didekode oleh cache blok (R3000Blocks.cpp).
// C++ murni: hanya MENULIS kata-kata instruksi ARM ke buffer; pemilik (Symbian: RChunk kode) yang menyediakan memori dapat-eksekusi.
// Semantik sama persis dengan CR3000::ExecBlock (diuji dengan emulator ARM kecil di tests/test_dynarec.cpp).
// Blok yang berisi OP_FB (COP2/GTE, LWL/LWR/SWL/SWR, MFC0) TIDAK diterjemahkan: tetap lewat ExecBlock.
#ifndef R3000DYNAREC_H
#define R3000DYNAREC_H
#include "R3000.h"

class CDynarec
    {
public:
    struct THelpers { r_u32 read, write, fault, div; };            // alamat fungsi pembantu (di perangkat: alamat nyata; di uji: ID palsu)
    CDynarec(r_u32* aBuf, r_u32 aWords, const THelpers& aH, void (*aFlush)(const r_u32* aFrom, const r_u32* aTo));
    void  Reset() { iUsed = 0; iFull = false; }
    // Hasil: alamat awal fungsi native, atau NULL (tidak didukung / buffer penuh -> iFull)
    const r_u32* Compile(const CR3000::TBlock* aBlk, const CR3000::TOp* aOps, int aN);
    static bool Supported(const CR3000::TOp* aOps, int aN);
    bool  iFull; r_u32 iCompiled, iWordsEmitted;
private:
    struct TStub { int cond; int at; int kind; int idx; int code; bool addr; int pend; bool delay; r_u32 pc; };   // kind 0 = fault, 1 = keluar setelah store
    r_u32* iBuf; r_u32 iWords, iUsed; THelpers iH; void (*iFlush)(const r_u32*, const r_u32*);
    r_u32* iP; r_u32* iEnd; bool iOver;
    TStub iStubs[256]; int iNStub;
    int iCache0, iCache1, iCache2;                             // MIPS reg cached in ARM r10/r11/r12, -1 = disabled
    void  E(r_u32 w) { if (iP < iEnd) *iP++ = w; else iOver = true; }
    int   Pos() const { return (int)(iP - iBase); }
    r_u32* iBase;
    void  MovC(int rd, r_u32 v, int cond = 14);
    void  DPI(int op, int rd, int rn, r_u32 v, int cond = 14, int s = 0);        // operand2 = konstanta (dimuat lewat r12 bila tak bisa dienkode)
    void  DPR(int op, int rd, int rn, int rm, int type, int sh, int cond = 14, int s = 0);
    void  DPRS(int op, int rd, int rn, int rm, int type, int rs);
    int   Br(int cond);                                            // cabang kosong, kembalikan indeks untuk di-patch
    void  Patch(int at, int to);
    void  Call(r_u32 addr);
    void  LdR(int rd, int n);                                      // rd = reg MIPS n (0 -> 0)
    void  StR(int rs, int n);                                      // reg MIPS n = rs (n=0: dilewati)
    void  Stub(int cond, int kind, int idx, int code, bool addr, int pend, bool delay, r_u32 pc);
    };
#endif
