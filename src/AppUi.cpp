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
    ApplyOrientation(iCfg.iOrient);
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
    // Kunci orientasi native sesuai sumbu; mode terbalik diputar 180 derajat oleh renderer.
    const TBool portrait = (aEff == EOrientPortrait || aEff == EOrientPortraitFlip);
    TRAPD(err, SetOrientationL(portrait
        ? CAknAppUiBase::EAppUiOrientationPortrait
        : CAknAppUiBase::EAppUiOrientationLandscape));
    if (err)
        {
        TBuf8<96> msg;
        msg.Format(_L8("ORIENT: native gagal err=%d mode=%d"), err, (TInt)aEff);
        TLog::Write(msg);
        }
    if (iView)
        {
        iView->SetExtentToWholeScreen();
        iView->SetOrientation(aEff);
        TSize screen = iView->Size();
        TBuf8<96> dims;
        dims.Format(_L8("ORIENT: view size=%dx%d mode=%d"), screen.iWidth, screen.iHeight, (TInt)aEff);
        TLog::Write(dims);
        }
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
    if (aCmd >= ECmdOrientBase && aCmd < ECmdOrientBase + 5)
        {
        iCfg.iOrient = (TOrientMode)(aCmd - ECmdOrientBase);
        iOrient->SetMode(iCfg.iOrient);
        ApplyOrientation(iCfg.iOrient);
        }
    }

// Kehilangan fokus (panggilan masuk, dsb.): lepas semua tombol agar tidak ada tombol yang "menempel" di game
void CPsxAppUi::HandleForegroundEventL(TBool aForeground)
    {
    if (!aForeground && iView) iView->ReleaseKeys();
    if (aForeground && iView) iView->ForcePresent();             // kembali ke depan: permukaan EGL mungkin kosong, gambar ulang game
    CAknAppUi::HandleForegroundEventL(aForeground);
    }
