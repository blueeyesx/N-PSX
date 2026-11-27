#include <aknapp.h>
#include <akndoc.h>
#include <eikstart.h>
#include "AppUi.h"

const TUid KAppUid = { 0xE0A1B2C3 };

class CPsxDocument : public CAknDocument
    {
public:
    CPsxDocument(CEikApplication& aApp) : CAknDocument(aApp) {}
    CEikAppUi* CreateAppUiL() { return new (ELeave) CPsxAppUi; }
    };

class CPsxApplication : public CAknApplication
    {
    CApaDocument* CreateDocumentL() { return new (ELeave) CPsxDocument(*this); }
    TUid AppDllUid() const { return KAppUid; }
    };

LOCAL_C CApaApplication* NewApplication() { return new CPsxApplication; }

GLDEF_C TInt E32Main() { return EikStart::RunApplication(NewApplication); }
