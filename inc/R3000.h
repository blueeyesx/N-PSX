// R3000A (MIPS-I) interpreter untuk PS1. C++ murni (tanpa API Symbian, tanpa STL) agar bisa diuji di PC.
#ifndef R3000_H
#define R3000_H

typedef unsigned char      r_u8;
typedef unsigned short     r_u16;
typedef unsigned int       r_u32;
typedef signed char        r_s8;
typedef signed short       r_s16;
typedef signed int         r_s32;
typedef unsigned long long r_u64;
typedef long long          r_s64;

// Seluruh keadaan CPU + memori kecil (scratchpad, register I/O). RAM & BIOS dimiliki pemanggil.
struct TR3000State
    {
    r_u32 r[32];
    r_u32 hi, lo;
    r_u32 pc, npc;
    r_u32 cop0[32];
    r_u32 gteD[32], gteC[32];     // register data & kontrol GTE (perintah GTE belum diimplementasi)
    r_u32 ldReg, ldVal;           // load delay slot tertunda
    r_u32 inDelay;                // instruksi sebelumnya adalah branch/jump
    r_u32 istat, imask;           // I_STAT, I_MASK (0x1F801070/74)
    r_u32 gpuToggle;
    r_u8  scratch[1024];          // scratchpad 1 KB (0x1F800000)
    r_u8  io[0x2000];             // register I/O 0x1F801000-0x1F802FFF
    };

class CGte;
class CDynarec;
class CStateWriter; class CStateReader;
class CR3000
    {
public:
    CR3000();
    virtual ~CR3000();
    void SetMemory(r_u8* aRam2MB, r_u8* aBios512KB);   // buffer milik pemanggil
    void Reset();                                      // pc = 0xBFC00000
    void SetPc(r_u32 aPc) { s.pc = aPc; s.npc = aPc + 4; }
    r_u32 Run(r_u32 aInstrCount);                      // jalankan N instruksi, kembalikan jumlah yang dieksekusi
    r_u32 Read32(r_u32 aVirt) { return MemRead(aVirt, 4); }
    void  Write32(r_u32 aVirt, r_u32 aVal) { MemWrite(aVirt, aVal, 4); }
    r_u32 Read16(r_u32 aVirt) { return MemRead(aVirt, 2); }
    void  Write16(r_u32 aVirt, r_u32 aVal) { MemWrite(aVirt, aVal, 2); }
    void  RaiseIrq(r_u32 aBit) { s.istat |= (1u << aBit); iIrqCheck = true; }   // 0 = VBLANK, 2 = CDROM, 3 = DMA, 4..6 = timer, ...
    static r_u32 StateBytes() { return (r_u32)sizeof(TR3000State); }
    // Cache blok instruksi (terdekode). Bawaan MATI agar Run(n) tepat n instruksi; CPsxBus menyalakannya.
    // aExact=true: tidak pernah melampaui n instruksi (dipakai uji ekivalensi); false: boleh melampaui sampai satu blok (lebih cepat).
    void  SetBlockMode(bool aOn, bool aExact = false) { iUseBlocks = aOn; iBlockExact = aExact; FlushBlocks(); }
    void  SaveState(CStateWriter& aW) const;
    bool  LoadState(const CStateReader& aR);
    void  FlushBlocks();                                // buang semua blok (mis. setelah memuat state / mengganti RAM)
    void  InvalidateRam(r_u32 aOff, r_u32 aLen);        // wajib dipanggil bila RAM berubah di luar CPU (DMA, cheat)

    TR3000State s;
    r_u64 iInstrTotal;
    r_u32 iDbgBlocks, iDbgBlockInstr, iDbgFault, iDbgInval, iDbgStepFallback, iDbgFlush, iDbgLinkHits;   // statistik cache blok (diagnosis)

protected:
    // Register I/O (GPU, SPU, DMA, timer, CD-ROM...). Ganti di kelas turunan saat perangkat keras sungguhan ditambahkan.
    virtual r_u32 IoRead(r_u32 aPhys, int aSize);
    virtual void  IoWrite(r_u32 aPhys, r_u32 aVal, int aSize);

protected:
public:   // tipe blok dibuka agar Decode() di R3000Blocks.cpp bisa memakainya
    static const r_u32 KRamMask = 0x1FFFFF;
    struct TOp { r_u8 id, rs, rt, rd; r_u32 imm; };                     // satu instruksi terdekode
    struct TBlock { r_u32 pc; r_u16 len; r_u16 page; TBlock* nextInPage; const r_u32* native; r_u32 linkPc, linkEpoch; TBlock* linkTarget; r_u8 hasBranch; r_u8 idleOk; r_u8 hot; r_u8 natState; };   // native: kode ARM dari dynarec; natState 0 = belum dicoba, 1 = ada, 2 = tidak didukung   // diikuti len buah TOp. idleOk: blok murni (tanpa store/COP) yang lompat ke dirinya sendiri (kandidat loop tunggu)
    enum { KMaxOps = 64, KTable = 32768, KPages = 512, KArenaBytes = 1024 * 1024 };
protected:
    r_u32 RunInterp(r_u32 aCount);
    r_u32 RunBlocks(r_u32 aCount);
    bool  IdleCheck(TBlock* aBlk);                       // true = loop tunggu terbukti tidak mengubah apa pun: sisa irisan boleh dilewati
    void  IdleReset() { iIdleBlk = 0; iSpinCnt = 0; iSpinState = 0; }
    void  StepInterp();                                  // satu instruksi, persis semantik interpreter
    TBlock* Lookup(r_u32 aPc);
    TBlock* Compile(r_u32 aPc);
    r_u32 ExecBlock(TBlock* aBlk);
    void  InvalidatePage(r_u32 aPage);
    r_u32 MemRead(r_u32 aVirt, int aSize);
    void  MemWrite(r_u32 aVirt, r_u32 aVal, int aSize);
    r_u32 Fetch(r_u32 aPc);
    // jalur cepat RAM (selain itu jatuh ke MemRead/MemWrite penuh)
    r_u32 Ld32(r_u32 aVirt); r_u32 Ld16(r_u32 aVirt); r_u32 Ld8(r_u32 aVirt);
    void  St32(r_u32 aVirt, r_u32 aVal); void St16(r_u32 aVirt, r_u32 aVal); void St8(r_u32 aVirt, r_u32 aVal);
    void  Exception(r_u32 aCode);
    void  Execute(r_u32 aOp);
    void  W(r_u32 aIdx, r_u32 aVal);            // tulis register biasa (membatalkan load tertunda ke register yang sama)
    void  Load(r_u32 aIdx, r_u32 aVal);         // load dengan delay slot

    r_u8* iRam;
    r_u8* iBios;
    r_u32 iCurPc;
    r_u32 iCurBd;                               // instruksi ini berada di delay slot
    r_u32 iLr, iLv;                             // load tertunda dari instruksi sebelumnya
    CGte* iGte;                                 // koprosesor GTE (COP2)
    bool  iIrqCheck;                            // true = status interrupt perlu dievaluasi ulang (SR/CAUSE/I_STAT/I_MASK berubah)
    bool  iUseBlocks, iBlockExact, iSmc, iFaulted;      // iSmc: halaman blok yang sedang jalan tertulis; iFaulted: eksepsi terjadi
    r_u32 iCurPage;
    TBlock* iTable[KTable]; TBlock* iPageHead[KPages];
    r_u32 iPageLo[KPages], iPageHi[KPages];      // rentang byte kode yang sudah dikompilasi per halaman (tulis data di luar rentang tidak membatalkan blok)
    inline bool CodeHit(r_u32 aOff, r_u32 aLen) const { r_u32 pg = aOff >> 12; return iPageHead[pg] && aOff + aLen > iPageLo[pg] && aOff < iPageHi[pg]; }
    r_u8* iArena; r_u32 iArenaUsed;
    // Cache MRU kecil untuk target blok yang sering berulang; epoch membatalkan semua entri saat SMC/flush.
    TBlock* iHotBlocks[4]; r_u32 iLinkEpoch;
    // Deteksi loop tunggu (busy-wait, mis. menunggu VBLANK): loop pendek tanpa store yang satu iterasinya tidak mengubah register apa pun.
    // Perangkat hanya maju di antara irisan RunTimed, jadi sisa irisan itu akan menghasilkan keadaan yang persis sama -> dilewati (waktu tetap maju).
    TBlock* iIdleBlk; r_u32 iSpinCnt; r_u32 iSpinState; r_u32 iSpinSnap[36];   // state: 0 menghitung, 1 snapshot diambil, 2 terbukti idle
    public: r_u32 iDbgIdleSkips, iDbgIdleInstr; bool iIdleSkip;
    // ---- dynarec ARM (opsional; NULL = hanya cache blok) ----
    void  SetDynarec(CDynarec* aDyn) { iDyn = aDyn; FlushBlocks(); }
    CDynarec* iDyn; r_u32 (*iNativeHook)(const r_u32* aCode, CR3000* aCpu);   // hook uji (emulator ARM); NULL = panggil langsung
    r_u32 iDbgNativeBlocks, iDbgNativeInstr;
    r_u32 RunNative(const r_u32* aCode);
    bool  PageHasCode(r_u32 aIdx) const { return iPageHead[aIdx] != 0; }   // untuk emulator uji
    // fungsi pembantu yang dipanggil dari kode native (argumen & hasil lewat register ARM)
    static r_u32 HRead(CR3000* c, r_u32 a, r_u32 size)            { return c->MemRead(a, (int)size); }
    static r_u32 HWrite(CR3000* c, r_u32 a, r_u32 v, r_u32 size)  { c->MemWrite(a, v, (int)size); return (c->iIrqCheck || c->iSmc) ? 1u : 0u; }
    static void  HFault(CR3000* c, r_u32 pc, r_u32 delay, r_u32 code) { c->iDbgFault++; c->iCurPc = pc; c->iCurBd = delay; c->Exception(code); }
    static void  HDiv(CR3000* c, r_u32 n, r_u32 d, r_u32 sgn)
        {
        if (sgn)
            {
            r_s32 a = (r_s32)n, b = (r_s32)d;
            if (b == 0) { c->s.lo = (a < 0) ? 1u : 0xFFFFFFFFu; c->s.hi = (r_u32)a; }
            else if (n == 0x80000000u && b == -1) { c->s.lo = 0x80000000u; c->s.hi = 0; }
            else { c->s.lo = (r_u32)(a / b); c->s.hi = (r_u32)(a % b); }
            }
        else { if (d == 0) { c->s.lo = 0xFFFFFFFFu; c->s.hi = n; } else { c->s.lo = n / d; c->s.hi = n % d; } }
        }
                 // statistik + saklar (uji ekivalensi mematikannya)
    protected:
    };

// ---- jalur cepat akses RAM (inline) ----
inline r_u32 CR3000::Ld32(r_u32 a) { r_u32 p = a & 0x1FFFFFFF; if (p < 0x00800000) return *(const r_u32*)(iRam + (p & KRamMask)); return MemRead(a, 4); }
inline r_u32 CR3000::Ld16(r_u32 a) { r_u32 p = a & 0x1FFFFFFF; if (p < 0x00800000) return *(const r_u16*)(iRam + (p & KRamMask)); return MemRead(a, 2); }
inline r_u32 CR3000::Ld8(r_u32 a)  { r_u32 p = a & 0x1FFFFFFF; if (p < 0x00800000) return iRam[p & KRamMask]; return MemRead(a, 1); }
inline void  CR3000::St32(r_u32 a, r_u32 v) { r_u32 p = a & 0x1FFFFFFF; if (p < 0x00800000 && !(s.cop0[12] & 0x10000)) { r_u32 o = p & KRamMask; *(r_u32*)(iRam + o) = v; if (CodeHit(o, 4)) InvalidatePage(o >> 12); return; } MemWrite(a, v, 4); }
inline void  CR3000::St16(r_u32 a, r_u32 v) { r_u32 p = a & 0x1FFFFFFF; if (p < 0x00800000 && !(s.cop0[12] & 0x10000)) { r_u32 o = p & KRamMask; *(r_u16*)(iRam + o) = (r_u16)v; if (CodeHit(o, 2)) InvalidatePage(o >> 12); return; } MemWrite(a, v, 2); }
inline void  CR3000::St8(r_u32 a, r_u32 v)  { r_u32 p = a & 0x1FFFFFFF; if (p < 0x00800000 && !(s.cop0[12] & 0x10000)) { r_u32 o = p & KRamMask; iRam[o] = (r_u8)v; if (CodeHit(o, 1)) InvalidatePage(o >> 12); return; } MemWrite(a, v, 1); }
inline void  CR3000::InvalidateRam(r_u32 aOff, r_u32 aLen)
    {
    if (aLen == 0) return;
    r_u32 a = (aOff & KRamMask) >> 12, b = ((aOff + aLen - 1) & KRamMask) >> 12;
    for (r_u32 pg = a;; pg = (pg + 1) & (KPages - 1)) { if (iPageHead[pg]) InvalidatePage(pg); if (pg == b) break; }
    }
#endif
