#include "Psx.h"
// File .cht: tiap baris "AAAAAAAA VVVV" (heks). Baris diawali '#' = komentar.
TInt CheatsLoad(RFs& aFs, const TDesC& aGame, RArray<TUint32>& aAddr, RArray<TUint16>& aVal)
    {
    TParse p; p.Set(aGame, NULL, NULL);
    TFileName path(PsxDir(EDirCheat)); path.Append(p.Name()); path.Append(_L(".cht"));
    RFile f; TInt err = f.Open(aFs, path, EFileRead); if (err) return err;
    TInt size; f.Size(size); HBufC8* b = HBufC8::New(size); if (!b) { f.Close(); return KErrNoMemory; }
    TPtr8 d = b->Des(); f.Read(d); f.Close();
    TLex8 lex(d);
    while (!lex.Eos())
        {
        lex.SkipSpace();
        if (lex.Peek() == '#') { while (!lex.Eos() && lex.Peek() != '\n') lex.Inc(); continue; }
        TUint32 a; TUint32 v;
        if (lex.Val(a, EHex) != KErrNone) break;
        lex.SkipSpace();
        if (lex.Val(v, EHex) != KErrNone) break;
        aAddr.Append(a); aVal.Append((TUint16)v);
        }
    delete b; return KErrNone;
    }
