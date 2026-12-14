#ifndef APPUI_H
#define APPUI_H
#include <aknappui.h>
#include "Psx.h"
class CGlView;
class CPsxAppUi : public CAknAppUi, public MOrientObserver
    {
public:
    void ConstructL();
    ~CPsxAppUi();
    void HandleCommandL(TInt aCommand);
    void OrientationChanged(TOrientMode aEffective);   // dari sensor / pengguna
    void ApplyOrientation(TOrientMode aEffective);
    void CycleDrive();
    void CycleLanguage();                    // menu Bahasa: en <-> id (muat ulang teks + cache font)
    void HandleForegroundEventL(TBool aForeground);
    TPsxConfig& Cfg() { return iCfg; }
    CI18n& I18n() { return *iI18n; }
    RFs& Fs() { return iFs; }
    COrientation* Orient() { return iOrient; }
private:
    RFs iFs;
    TPsxConfig iCfg;
    CI18n* iI18n;
    COrientation* iOrient;
    CGlView* iView;
    };
enum TCmd { ECmdExit = 1, ECmdOrientBase = 100, ECmdLangBase = 200 };
#endif
