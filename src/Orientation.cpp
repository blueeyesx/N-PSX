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
    // Urutan menu: Landscape -> Portrait -> Landscape terbalik -> Portrait terbalik.
    // Orientasi dipilih manual; tidak bergantung pada sensor akselerometer.
    iHasSensor = EFalse;
    }

void COrientation::SetMode(TOrientMode aMode)
    {
    if (aMode < EOrientPortrait || aMode > EOrientPortraitFlip) aMode = EOrientLandscape;
    iMode = aMode;
    iCurrent = aMode;
    iObs.OrientationChanged(iCurrent);
    }

// Callback sensor dipertahankan untuk kompatibilitas; mode orientasi kini dikunci manual.
void COrientation::OnAccel(TInt /*aX*/, TInt /*aY*/, TInt /*aZ*/)
    {
    }
