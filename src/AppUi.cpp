#include <aknnotewrappers.h>
#include "AppUi.h"
#include "GlView.h"

void CPsxAppUi::ConstructL()
    {
    BaseConstructL(EAknEnableSkin);
    User::LeaveIfError(iFs.Connect());
    ConfigLoad(iFs, iCfg);
    PsxMakeDirs(iFs);
    TLog::Open(iFs);
    iI18n   = CI18n::NewL(iFs, iCfg.iLang);
    iOrient = COrientation::NewL(*this);
    iOrient->SetMode(iCfg.iOrient);
    iView   = CGlView::NewL(ClientRect(), *this);
    AddToStackL(iView);
    ApplyOrientation(iCfg.iOrient == EOrientAuto ? EOrientPortrait : iCfg.iOrient);
    TLog::Write(_L8("N-PSX started"));
    }

CPsxAppUi::~CPsxAppUi()
    {
    if (iView) { RemoveFromStack(iView); delete iView; }
    delete iOrient;
    delete iI18n;
    ConfigSave(iFs, iCfg);
    iFs.Close();
    }

void CPsxAppUi::ApplyOrientation(TOrientMode aEff)
    {
    // Portrait: orientasi native. Landscape & flip: kunci landscape lalu putar 180 di GL.
    TRAPD(err, SetOrientationL(aEff == EOrientPortrait
        ? CAknAppUiBase::EAppUiOrientationPortrait
        : CAknAppUiBase::EAppUiOrientationLandscape));
    if (err) TLog::Write(_L8("SetOrientationL failed"));
    if (iView) { iView->SetExtentToWholeScreen(); iView->SetOrientation(aEff); }
    }

// Menu "Language/Bahasa": bergilir English <-> Indonesia, disimpan di config, teks dimuat ulang dari lang\<kode>.txt
void CPsxAppUi::CycleLanguage()
    {
    if (iCfg.iLang == _L("id")) iCfg.iLang = _L("en"); else iCfg.iLang = _L("id");
    ConfigSave(iFs, iCfg);
    delete iI18n; iI18n = NULL; iI18n = CI18n::NewL(iFs, iCfg.iLang);
    if (iView) iView->ReloadLanguage();
    TLog::Write(iCfg.iLang == _L("id") ? _L8("Bahasa: Indonesia") : _L8("Bahasa: English"));
    }

// Menu "Storage": pindah drive (C/E/F...) untuk BIOS, ISO, state, cover, dll.
void CPsxAppUi::CycleDrive()
    {
    if (!PsxNextDrive(iFs)) return;
    iCfg.iDrive = PsxDrive();
    PsxSetPaths(iCfg.iDrive, iCfg.iBiosDir, iCfg.iGameDir);
    PsxMakeDirs(iFs);
    ConfigSave(iFs, iCfg);
    delete iI18n; iI18n = NULL; iI18n = CI18n::NewL(iFs, iCfg.iLang);
    if (iView) iView->ReloadStorage();
    TLog::Write(_L8("Drive penyimpanan diganti"));
    }

void CPsxAppUi::OrientationChanged(TOrientMode aEff) { ApplyOrientation(aEff); }

void CPsxAppUi::HandleCommandL(TInt aCmd)
    {
    if (aCmd == EEikCmdExit || aCmd == EAknSoftkeyExit || aCmd == ECmdExit) { Exit(); return; }
    if (aCmd >= ECmdOrientBase && aCmd < ECmdOrientBase + 4)
        {
        iCfg.iOrient = (TOrientMode)(aCmd - ECmdOrientBase);
        iOrient->SetMode(iCfg.iOrient);
        if (iCfg.iOrient != EOrientAuto) ApplyOrientation(iCfg.iOrient);
        }
    }

// Kehilangan fokus (panggilan masuk, dsb.): lepas semua tombol agar tidak ada tombol yang "menempel" di game
void CPsxAppUi::HandleForegroundEventL(TBool aForeground)
    {
    if (!aForeground && iView) iView->ReleaseKeys();
    if (aForeground && iView) iView->ForcePresent();             // kembali ke depan: permukaan EGL mungkin kosong, gambar ulang game
    CAknAppUi::HandleForegroundEventL(aForeground);
    }
