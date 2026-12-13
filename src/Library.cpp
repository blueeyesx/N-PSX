#include <bautils.h>
#include "Library.h"

CGameLibrary* CGameLibrary::NewL(RFs& aFs)
    {
    TLog::Write(_L8("LIB: sebelum alokasi objek"));
    TInt freeHeap = 0;
    TInt heapErr = User::Available(freeHeap);
    TBuf8<96> mem;
    mem.Format(_L8("LIB: heap err %d, tersedia %d, ukuran objek %d"), heapErr, freeHeap, (TInt)sizeof(CGameLibrary));
    TLog::Write(mem);
    CGameLibrary* lib = new (ELeave) CGameLibrary(aFs);
    TLog::Write(_L8("LIB: objek berhasil dialokasikan"));
    return lib;
    }
CGameLibrary::~CGameLibrary() { iGames.Close(); }

static TBool HasCue(CDir* aDir, const TDesC& aBase)
    {
    TFileName c(aBase); c.Append(_L(".cue"));
    for (TInt i = 0; i < aDir->Count(); i++) if ((*aDir)[i].iName.CompareF(c) == 0) return ETrue;
    return EFalse;
    }

TInt CGameLibrary::LoadVariant(const TDesC& aName)
    {
    TFileName p = PsxDir(EDirCover); p.Append(aName); p.Append(_L(".cov"));
    RFile f; if (f.Open(iFs, p, EFileRead) != KErrNone) return 0;
    TBuf8<4> b; f.Read(b); f.Close();
    return (b.Length() && b[0] >= '0' && b[0] <= '9') ? b[0] - '0' : 0;
    }
void CGameLibrary::SaveVariant(const TDesC& aName, TInt aVar)
    {
    TFileName p = PsxDir(EDirCover); p.Append(aName); p.Append(_L(".cov"));
    RFile f; if (f.Replace(iFs, p, EFileWrite) != KErrNone) return;
    TBuf8<2> b; b.Append((TChar)('0' + aVar)); f.Write(b); f.Close();
    }

void CGameLibrary::ScanL()
    {
    iGames.Reset(); iSel = 0; iTopRow = 0;
    CDir* dir = NULL;
    if (iFs.GetDir(PsxDir(EDirGames), KEntryAttNormal, ESortByName, dir) != KErrNone || !dir) return;
    CleanupStack::PushL(dir);
    for (TInt i = 0; i < dir->Count(); i++)
        {
        const TEntry& e = (*dir)[i];
        TParse p; p.Set(e.iName, NULL, NULL);
        TPtrC ext = p.Ext();
        TBool cue = ext.CompareF(_L(".cue")) == 0, bin = ext.CompareF(_L(".bin")) == 0;
        if (!(cue || bin || ext.CompareF(_L(".iso")) == 0 || ext.CompareF(_L(".img")) == 0)) continue;
        if (bin && HasCue(dir, p.Name())) continue;            // .bin yang punya .cue dilewati
        TGameEntry g;
        g.iPath = PsxDir(EDirGames); g.iPath.Append(e.iName);
        g.iName.Copy(p.Name().Left(Min(p.Name().Length(), 48)));
        g.iExt.Copy(ext.Mid(1).Left(Min(ext.Length() - 1, 8))); g.iExt.UpperCase();
        g.iSizeKB = e.iSize / 1024;
        if (cue)                                                // ukuran sebenarnya ada di .bin
            {
            TFileName b = PsxDir(EDirGames); b.Append(p.Name()); b.Append(_L(".bin"));
            TEntry be; if (iFs.Entry(b, be) == KErrNone) g.iSizeKB = be.iSize / 1024;
            }
        g.iDate = e.iModified;
        g.iStates = 0;
        for (TInt s = 0; s < 4; s++)
            {
            TFileName sp = PsxDir(EDirState); sp.Append(g.iName); sp.AppendFormat(_L(".s%d"), s);
            if (BaflUtils::FileExists(iFs, sp)) g.iStates++;
            }
        g.iCoverTex = 0; g.iCoverTried = EFalse; g.iCoverVar = LoadVariant(g.iName);
        iGames.AppendL(g);
        }
    CleanupStack::PopAndDestroy(dir);
    }

void CGameLibrary::Move(TInt aDelta)
    {
    if (!iGames.Count()) return;
    iSel = Max(0, Min(iGames.Count() - 1, iSel + aDelta));
    }

void CGameLibrary::EnsureVisible(TInt aCols, TInt aVisRows)
    {
    TInt row = iSel / aCols;
    if (row < iTopRow) iTopRow = row;
    if (row >= iTopRow + aVisRows) iTopRow = row - aVisRows + 1;
    if (iTopRow < 0) iTopRow = 0;
    }

// aMode: 0 daftar, 1 = 2x2, 2 = 2x3, 3 = 3x3, 4 = 3x4 (kolom x baris saat potret; saat landscape dibalik)
void CGameLibrary::GridDims(TInt aMode, TBool aLandscape, TInt& aCols, TInt& aRows) const
    {
    switch (aMode)
        {
        case 1: aCols = 2; aRows = 2; break;
        case 2: aCols = 2; aRows = 3; break;
        case 3: aCols = 3; aRows = 3; break;
        case 4: aCols = 3; aRows = 4; break;
        default: aCols = 1; aRows = 1; return;
        }
    if (aLandscape) { TInt t = aCols; aCols = aRows; aRows = t; }
    }

void CGameLibrary::FormatInfo(const TGameEntry& g, const TDesC& aStatesLbl, TDes& l1, TDes& l2, TDes& l3) const
    {
    l1.Copy(g.iName.Left(Min(g.iName.Length(), l1.MaxLength())));
    if (g.iSizeKB >= 1024) l2.Format(_L("%S  -  %d MB"), &g.iExt, g.iSizeKB / 1024);
    else                   l2.Format(_L("%S  -  %d KB"), &g.iExt, g.iSizeKB);
    TDateTime d = g.iDate.DateTime();
    l3.Format(_L("%02d/%02d/%04d  -  %S: %d"), d.Day() + 1, d.Month() + 1, d.Year(), &aStatesLbl, g.iStates);
    }

// Cover: <nama>.jpg|png (varian 0) atau <nama>_2.jpg|png, <nama>_3 ... (varian 1, 2, ...)
TBool CGameLibrary::CoverPath(const TGameEntry& g, TInt aVar, TFileName& aOut) const
    {
    TFileName base = PsxDir(EDirCover); base.Append(g.iName);
    if (aVar > 0) base.AppendFormat(_L("_%d"), aVar + 1);
    aOut = base; aOut.Append(_L(".jpg")); if (BaflUtils::FileExists(iFs, aOut)) return ETrue;
    aOut = base; aOut.Append(_L(".png")); return BaflUtils::FileExists(iFs, aOut);
    }

void CGameLibrary::NextCoverVariant(TGameEntry& g)
    {
    TFileName tmp;
    for (TInt step = 1; step <= 9; step++)
        {
        TInt v = (g.iCoverVar + step) % 10;
        if (CoverPath(g, v, tmp)) { g.iCoverVar = v; break; }
        }
    SaveVariant(g.iName, g.iCoverVar);
    }
