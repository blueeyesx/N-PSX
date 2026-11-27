#include <RRSensorApi.h>   // Sensor API plugin Forum Nokia untuk S60 3rd FP1 (cocokkan nama dengan SDK Anda)
#include "Psx.h"

COrientation* COrientation::NewL(MOrientObserver& aObs)
    { COrientation* s = new (ELeave) COrientation(aObs); CleanupStack::PushL(s); s->ConstructL(); CleanupStack::Pop(); return s; }
COrientation::COrientation(MOrientObserver& aObs) : iObs(aObs), iMode(EOrientAuto), iCurrent(EOrientPortrait), iCandidate(EOrientPortrait) {}
COrientation::~COrientation() { /* TODO: tutup channel sensor (RRSensorApi) */ }

void COrientation::ConstructL()
    {
    // N95 & N95 8GB punya akselerometer; N82 TIDAK punya.
    // TODO: RRSensorApi::FindSensorsL(...) lalu buka channel akselerometer; set iHasSensor = ETrue bila ketemu.
    iHasSensor = EFalse;
    }

void COrientation::SetMode(TOrientMode aMode)
    {
    iMode = (aMode == EOrientAuto && !iHasSensor) ? EOrientLandscape : aMode;  // N82: Auto -> landscape
    if (iMode != EOrientAuto) { iCurrent = iMode; iObs.OrientationChanged(iMode); }
    }

// aXmg/aYmg/aZmg dalam milli-g. Hysteresis: butuh >600 mg dan stabil ~10 sampel (~300 ms @ 30 Hz)
void COrientation::OnAccel(TInt aX, TInt aY, TInt /*aZ*/)
    {
    if (iMode != EOrientAuto) return;
    TOrientMode cand = iCurrent;
    if      (aY >  600 || aY < -600) cand = EOrientPortrait;           // ponsel tegak
    else if (aX >  600)              cand = EOrientLandscape;
    else if (aX < -600)              cand = EOrientLandscapeFlip;
    if (cand == iCandidate) iStableCount++; else { iCandidate = cand; iStableCount = 0; }
    if (iStableCount >= 10 && iCandidate != iCurrent)
        { iCurrent = iCandidate; iObs.OrientationChanged(iCurrent); }
    }
