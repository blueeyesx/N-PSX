#include "Psx.h"
CI18n* CI18n::NewL(RFs& aFs, const TDesC& aLang)
    { CI18n* s = new (ELeave) CI18n; CleanupStack::PushL(s); s->LoadL(aFs, aLang); CleanupStack::Pop(); return s; }
CI18n::~CI18n() { iKeys.ResetAndDestroy(); iVals.ResetAndDestroy(); }
void CI18n::LoadL(RFs& aFs, const TDesC& aLang)
    {
    TFileName path(PsxDir(EDirLang)); path.Append(aLang); path.Append(_L(".txt"));
    RFile f;
    if (f.Open(aFs, path, EFileRead) != KErrNone)
        {
        // Installer menaruh paket bahasa di E:\\PSX\\lang; tetap temukan bila drive ROM dipindah.
        path = _L("E:\\PSX\\lang\\"); path.Append(aLang); path.Append(_L(".txt"));
        if (f.Open(aFs, path, EFileRead) != KErrNone) return;
        }
    CleanupClosePushL(f);
    TInt size; f.Size(size);
    HBufC8* buf = HBufC8::NewLC(size); TPtr8 p = buf->Des(); f.Read(p);
    TInt start = 0;
    for (TInt i = 0; i <= p.Length(); i++)
        {
        if (i == p.Length() || p[i] == '\n')
            {
            TPtrC8 line = p.Mid(start, i - start); start = i + 1;
            TInt eq = line.Locate('=');
            if (eq > 0)
                {
                TPtrC8 key = line.Left(eq); TPtrC8 val = line.Mid(eq + 1);
                while (val.Length() && (val[val.Length()-1] == '\r')) val.Set(val.Left(val.Length()-1));
                HBufC8* k = key.AllocLC(); HBufC* v = HBufC::NewLC(val.Length());
                v->Des().Copy(val);                       // TODO: dekode UTF-8 untuk bahasa non-Latin
                iKeys.AppendL(k); CleanupStack::Pop(); iVals.AppendL(v); CleanupStack::Pop(); // v, lalu k
                }
            }
        }
    CleanupStack::PopAndDestroy(2);
    }
const TDesC& CI18n::T(const TDesC8& aKey)
    {
    for (TInt i = 0; i < iKeys.Count(); i++) if (*iKeys[i] == aKey) return *iVals[i];
    static TBuf<32> fallback; fallback.Copy(aKey); return fallback;
    }
