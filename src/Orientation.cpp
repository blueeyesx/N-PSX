#include "Psx.h"

COrientation* COrientation::NewL(MOrientObserver& aObs)
    { COrientation* s = new (ELeave) COrientation(aObs); CleanupStack::PushL(s); s->ConstructL(); CleanupStack::Pop(); return s; }

COrientation::COrientation(MOrientObserver& aObs)
    : iObs(aObs), iMode(EOrientLandscape), iCurrent(EOrientLandscape),
      iHasSensor(EFalse), iStableCount(0), iCandidate(EOrientLandscape)
    {}

COrientation::~COrientation() {}

void COrientation::ConstructL()
    {
    // Sensor API belum diaktifkan pada toolchain build saat ini.
    // Setelah plug-in Sensor API S60 3rd FP1 dipasang, hubungkan callback
    // akselerometer ke OnAccel() dan set iHasSensor = ETrue.
    iHasSensor = EFalse;
    }

void COrientation::SetMode(TOrientMode aMode)
    {
    if (aMode < EOrientAuto || aMode > EOrientPortraitFlip) aMode = EOrientLandscape;
    iMode = aMode;
    if (iMode == EOrientAuto)
        {
        // Fallback aman sampai channel Sensor API berhasil dibuka.
        if (!iHasSensor) iCurrent = EOrientLandscape;
        iStableCount = 0;
        iCandidate = iCurrent;
        }
    else
        {
        iCurrent = iMode;
        iStableCount = 0;
        iCandidate = iCurrent;
        }
    iObs.OrientationChanged(iCurrent);
    }

// Callback akselerometer dalam milli-g. Histeresis mencegah layar bergetar
// ketika perangkat berada di antara dua posisi.
void COrientation::OnAccel(TInt aX, TInt aY, TInt /*aZ*/)
    {
    if (iMode != EOrientAuto || !iHasSensor) return;
    TOrientMode cand = iCurrent;
    if      (aY >  600) cand = EOrientPortrait;
    else if (aY < -600) cand = EOrientPortraitFlip;
    else if (aX >  600) cand = EOrientLandscape;
    else if (aX < -600) cand = EOrientLandscapeFlip;
    else return;
    if (cand == iCandidate) iStableCount++;
    else { iCandidate = cand; iStableCount = 0; }
    if (iStableCount >= 10 && iCandidate != iCurrent)
        {
        iCurrent = iCandidate;
        iObs.OrientationChanged(iCurrent);
        }
    }
