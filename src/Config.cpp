#include "Psx.h"
static TInt gDrive = 'E';
static TBuf<64> gBiosDir, gGameDir;

void PsxSetPaths(TInt aDrive, const TDesC& aBios, const TDesC& aGame)
    { gDrive = aDrive; gBiosDir.Copy(aBios); gGameDir.Copy(aGame); }
TInt PsxDrive() { return gDrive; }

static void Slash(TFileName& p) { if (p.Length() && p[p.Length()-1] != '\\') p.Append('\\'); }

TFileName PsxDir(TDirId aId)
    {
    TFileName p;
    if (aId == EDirBios  && gBiosDir.Length()) { p = gBiosDir; Slash(p); return p; }
    if (aId == EDirGames && gGameDir.Length()) { p = gGameDir; Slash(p); return p; }
    p.Append((TChar)gDrive); p.Append(_L(":\\PSX\\"));
    switch (aId)
        {
        case EDirBios:  p.Append(_L("bios\\"));       break;
        case EDirGames: p.Append(_L("games\\"));      break;
        case EDirWall:  p.Append(_L("wallpapers\\")); break;
        case EDirCover: p.Append(_L("covers\\"));     break;
        case EDirState: p.Append(_L("states\\"));     break;
        case EDirCheat: p.Append(_L("cheats\\"));     break;
        case EDirLang:  p.Append(_L("lang\\"));       break;
        case EDirShots: p.Append(_L("screenshots\\")); break;
        default: break;
        }
    return p;
    }
TFileName PsxBiosFile() { TFileName p = PsxDir(EDirBios); p.Append(_L("scph1001.bin")); return p; }
TFileName PsxLogFile()  { TFileName p = PsxDir(EDirRoot); p.Append(_L("log.txt")); return p; }

void PsxMakeDirs(RFs& aFs)
    {
    for (TInt i = EDirRoot; i <= EDirShots; i++) aFs.MkDirAll(PsxDir((TDirId)i));
    }

// Putar ke drive lokal berikutnya (C -> E -> F ...) yang tidak ROM / remote
TBool PsxNextDrive(RFs& aFs)
    {
    TDriveList dl; if (aFs.DriveList(dl) != KErrNone) return EFalse;
    for (TInt step = 1; step <= 26; step++)
        {
        TInt idx = ((gDrive - 'A') + step) % 26;
        if (!dl[idx]) continue;
        TDriveInfo info; if (aFs.Drive(info, idx) != KErrNone) continue;
        if (info.iType == EMediaNotPresent || info.iType == EMediaRom || info.iType == EMediaRemote) continue;
        if (idx == EDriveZ) continue;
        gDrive = 'A' + idx; return ETrue;
        }
    return EFalse;
    }

void ConfigLoad(RFs& aFs, TPsxConfig& c)
    {
    c.iOrient = EOrientLandscape; c.iWallpaper = 0; c.iLang = _L("en"); c.iFrameSkip = 2; c.iNetPort = 7777;
    c.iViewMode = EViewGrid3x3; c.iCpuMode = ECpuBlocks; c.iDrive = 'E'; c.iBiosDir.Zero(); c.iGameDir.Zero();
    RFile f;
    if (f.Open(aFs, KCfgFile, EFileRead) == KErrNone)
        {
        // Versi 1: Auto bernilai 3; versi 2: empat mode manual; versi 3: Auto menjadi nilai 0.
        TBuf8<256> b; f.Read(b); f.Close();
        TLex8 lex(b); TInt o = EOrientLandscape, w, fs, port, version = 1;
        lex.SkipSpace(); lex.Val(o);
        lex.SkipSpace(); if (lex.Val(w) == KErrNone) c.iWallpaper = w;
        lex.SkipSpace(); { TPtrC8 t = lex.NextToken(); if (t.Length()) c.iLang.Copy(t); }
        lex.SkipSpace(); if (lex.Val(fs) == KErrNone) c.iFrameSkip = fs;
        lex.SkipSpace(); if (lex.Val(port) == KErrNone) c.iNetPort = port;
        lex.SkipSpace(); { TPtrC8 t = lex.NextToken(); if (t.Length() == 1) c.iDrive = t[0]; }
        lex.SkipSpace(); { TPtrC8 t = lex.NextToken(); if (t != _L8("-") && t.Length()) c.iBiosDir.Copy(t); }
        lex.SkipSpace(); { TPtrC8 t = lex.NextToken(); if (t != _L8("-") && t.Length()) c.iGameDir.Copy(t); }
        lex.SkipSpace(); { TInt vm; if (lex.Val(vm) == KErrNone && vm >= 0 && vm < EViewModeCount) c.iViewMode = vm; }
        lex.SkipSpace(); { TInt cm; if (lex.Val(cm) == KErrNone && cm >= 0 && cm < ECpuModeCount) c.iCpuMode = cm; }
        lex.SkipSpace(); if (lex.Val(version) != KErrNone) version = 1;

        if (version < 2)
            {
            // Konfigurasi lama dari main: Portrait=0, Landscape=1, LandscapeFlip=2, Auto=3.
            if (o == 0) c.iOrient = EOrientPortrait;
            else if (o == 1) c.iOrient = EOrientLandscape;
            else if (o == 2) c.iOrient = EOrientLandscapeFlip;
            else if (o == 3) c.iOrient = EOrientAuto;
            }
        else if (version == 2)
            {
            // Format cabang empat mode manual sebelumnya.
            if (o == 0) c.iOrient = EOrientPortrait;
            else if (o == 1) c.iOrient = EOrientLandscape;
            else if (o == 2) c.iOrient = EOrientLandscapeFlip;
            else if (o == 3) c.iOrient = EOrientPortraitFlip;
            }
        else if (o >= EOrientAuto && o <= EOrientPortraitFlip)
            c.iOrient = (TOrientMode)o;
        }
    else
        {   // pertama kali: pakai E: bila ada, kalau tidak C:
        TDriveList dl; if (aFs.DriveList(dl) == KErrNone && !dl[EDriveE]) c.iDrive = 'C';
        }
    PsxSetPaths(c.iDrive, c.iBiosDir, c.iGameDir);
    }

void ConfigSave(RFs& aFs, const TPsxConfig& c)
    {
    RFile f;
    if (f.Replace(aFs, KCfgFile, EFileWrite) != KErrNone) return;
    TBuf8<256> b, lang, bios, game, drv;
    lang.Copy(c.iLang); drv.Append((TChar)PsxDrive());
    if (c.iBiosDir.Length()) bios.Copy(c.iBiosDir);
    else bios.Copy(_L("-"));
    if (c.iGameDir.Length()) game.Copy(c.iGameDir);
    else game.Copy(_L("-"));
    b.Format(_L8("%d %d %S %d %d %S %S %S %d %d 3"), (TInt)c.iOrient, c.iWallpaper, &lang, c.iFrameSkip, c.iNetPort, &drv, &bios, &game, c.iViewMode, c.iCpuMode);
    f.Write(b); f.Close();
    }
