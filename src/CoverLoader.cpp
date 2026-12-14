#include <imageconversion.h>
#include <bitmaptransforms.h>
#include "Library.h"

// Menunggu satu permintaan async selesai (dipakai decoder & scaler)
class CWaitAo : public CActive
    {
public:
    CWaitAo() : CActive(EPriorityStandard) { CActiveScheduler::Add(this); }
    ~CWaitAo() { Cancel(); }
    TRequestStatus* St() { return &iStatus; }
    TInt Go() { SetActive(); iWait.Start(); return iStatus.Int(); }
private:
    void RunL() { iWait.AsyncStop(); }
    void DoCancel() {}
    CActiveSchedulerWait iWait;
    };

CFbsBitmap* LoadScaledL(RFs& aFs, const TDesC& aPath, const TSize& aSize)
    {
    CImageDecoder* dec = CImageDecoder::FileNewL(aFs, aPath);
    CleanupStack::PushL(dec);
    CFbsBitmap* bmp = new (ELeave) CFbsBitmap; CleanupStack::PushL(bmp);
    User::LeaveIfError(bmp->Create(dec->FrameInfo().iOverallSizeInPixels, EColor64K));   // RGB565
    CWaitAo* w = new (ELeave) CWaitAo; CleanupStack::PushL(w);
    dec->Convert(w->St(), *bmp);
    User::LeaveIfError(w->Go());
    if (bmp->SizeInPixels() != aSize)
        {
        CBitmapScaler* sc = CBitmapScaler::NewL(); CleanupStack::PushL(sc);
        sc->UseLowMemoryAlgorithm(ETrue);
        sc->Scale(w->St(), *bmp, aSize, EFalse);
        User::LeaveIfError(w->Go());
        CleanupStack::PopAndDestroy(sc);
        }
    CleanupStack::PopAndDestroy(w);
    CleanupStack::Pop(bmp);
    CleanupStack::PopAndDestroy(dec);
    return bmp;
    }
