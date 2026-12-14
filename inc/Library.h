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
    TInt Count() const { return iCount; }
    TGameEntry& At(TInt aIdx) { return iItems[aIdx]; }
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
    explicit CGameLibrary(RFs& aFs) : iSel(0), iTopRow(0), iMode(0), iFs(aFs), iItems(NULL), iCount(0), iCap(0) {}
    void AppendL(const TGameEntry& aE);
    TInt  LoadVariant(const TDesC& aName);
    void  SaveVariant(const TDesC& aName, TInt aVar);
    RFs& iFs;
    TGameEntry* iItems; TInt iCount; TInt iCap;
    };

CFbsBitmap* LoadScaledL(RFs& aFs, const TDesC& aPath, const TSize& aSize);
#endif
