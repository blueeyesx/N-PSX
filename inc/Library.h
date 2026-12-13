// Pustaka game: daftar game, info, cover, mode tampilan (daftar / grid)
#ifndef LIBRARY_H
#define LIBRARY_H
#include "Psx.h"

struct TGameEntry
    {
    TFileName iPath;        // path lengkap file (.cue/.bin/.iso/.img)
    TBuf<48>  iName;        // nama tanpa ekstensi (juga nama file cover/state/cheat)
    TBuf<8>   iExt;         // CUE / BIN / ISO / IMG
    TInt      iSizeKB;
    TTime     iDate;
    TInt      iStates;      // jumlah slot save state yang ada
    TUint     iCoverTex;    // id tekstur GL (0 = belum dimuat)
    TBool     iCoverTried;
    TInt      iCoverVar;    // varian cover terpilih (0 = <nama>.jpg, 1 = <nama>_2.jpg, ...)
    };

class CGameLibrary : public CBase
    {
public:
    static CGameLibrary* NewL(RFs& aFs);
    ~CGameLibrary();
    void ScanL();
    TInt Count() const { return iGames.Count(); }
    TGameEntry& At(TInt aIdx) { return iGames[aIdx]; }
    void Move(TInt aDelta);
    void EnsureVisible(TInt aCols, TInt aVisRows);
    void GridDims(TInt aMode, TBool aLandscape, TInt& aCols, TInt& aRows) const;
    void FormatInfo(const TGameEntry& aG, const TDesC& aStatesLbl, TDes& aL1, TDes& aL2, TDes& aL3) const;
    TBool CoverPath(const TGameEntry& aG, TInt aVar, TFileName& aOut) const;
    void  NextCoverVariant(TGameEntry& aG);     // ganti cover ke varian berikutnya & simpan pilihan
public:
    TInt iSel;
    TInt iTopRow;
    TInt iMode;                                  // TViewMode
private:
    CGameLibrary(RFs& aFs) : iSel(0), iTopRow(0), iMode(0), iFs(aFs)
        {
        TLog::Write(_L8("LIB: constructor masuk"));
        }
    TInt  LoadVariant(const TDesC& aName);
    void  SaveVariant(const TDesC& aName, TInt aVar);
    RFs& iFs;
    RArray<TGameEntry> iGames;
    };

// Decode gambar (jpg/png) lalu skala ke ukuran tertentu (RGB565). Pemanggil menghapus bitmap-nya.
CFbsBitmap* LoadScaledL(RFs& aFs, const TDesC& aPath, const TSize& aSize);
#endif
