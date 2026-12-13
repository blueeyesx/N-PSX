// Pustaka game: daftar game, info, cover, mode tampilan (daftar / grid)
#ifndef LIBRARY_H
#define LIBRARY_H
#include "Psx.h"

struct TGameEntry
    {
    TFileName iPath;
    TBuf<48>  iName;
    TBuf<8>   iExt;
    TInt      iSizeKB;
    TTime     iDate;
    TInt      iStates;
    TUint     iCoverTex;
    TBool     iCoverTried;
    TInt     iCoverVar;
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
    void NextCoverVariant(TGameEntry& aG);
public:
    TInt iSel;
    TInt iTopRow;
    TInt iMode;
private:
    CGameLibrary(RFs& aFs) : iFs(aFs)
        {
        TLog::Write(_L8("LIB: constructor body masuk"));
        iSel = 0;
        TLog::Write(_L8("LIB: iSel siap"));
        iTopRow = 0;
        TLog::Write(_L8("LIB: iTopRow siap"));
        iMode = 0;
        TLog::Write(_L8("LIB: iMode siap"));
        TLog::Write(_L8("LIB: constructor body selesai"));
        }
    TInt  LoadVariant(const TDesC& aName);
    void  SaveVariant(const TDesC& aName, TInt aVar);
    RFs& iFs;
    RArray<TGameEntry> iGames;
    };

CFbsBitmap* LoadScaledL(RFs& aFs, const TDesC& aPath, const TSize& aSize);
#endif
