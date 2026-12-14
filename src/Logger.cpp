#include <sendui.h>
#include <cmessagedata.h>
#include <senduiconsts.h>
#include "Psx.h"
static RFs* gFs = NULL;
void TLog::Open(RFs& aFs) { gFs = &aFs; }
void TLog::Write(const TDesC8& aMsg)
    {
    if (!gFs) return;
    RFile f;
    if (f.Open(*gFs, PsxLogFile(), EFileWrite) != KErrNone) { if (f.Create(*gFs, PsxLogFile(), EFileWrite) != KErrNone) return; }
    TInt pos = 0; f.Seek(ESeekEnd, pos);
    TTime now; now.HomeTime();
    TDateTime d = now.DateTime();
    TBuf8<32> ts; ts.Format(_L8("[%02d:%02d:%02d] "), d.Hour(), d.Minute(), d.Second());
    f.Write(ts); f.Write(aMsg); f.Write(_L8("\r\n")); f.Close();
    }
// Kirim log via Bluetooth (atau pilih e-mail di dialog SendUI)
void TLog::SendL()
    {
    CSendUi* send = CSendUi::NewL();
    CleanupStack::PushL(send);
    CMessageData* msg = CMessageData::NewLC();
    msg->AppendAttachmentL(PsxLogFile());
    send->ShowQueryAndSendL(msg, TSendingCapabilities(0, 0, TSendingCapabilities::ESupportsAttachments));
    CleanupStack::PopAndDestroy(2);
    }
