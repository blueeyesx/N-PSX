#include "Psx.h"
static void StatePath(TFileName& aPath, const TDesC& aGame, TInt aSlot)
    {
    TParse p; p.Set(aGame, NULL, NULL);
    aPath = PsxDir(EDirState); aPath.Append(p.Name()); aPath.AppendFormat(_L(".s%d"), aSlot);
    }
TInt StateSave(RFs& aFs, CPsxCore& aCore, TInt aSlot)
    {
    TFileName path; StatePath(path, aCore.GameName(), aSlot);
    RBuf8 buf; TInt err = aCore.SaveState(buf); if (err) return err;
    RFile f; err = f.Replace(aFs, path, EFileWrite);
    if (!err) { err = f.Write(buf); f.Close(); }
    buf.Close(); TLog::Write(err ? _L8("Save state gagal") : _L8("Save state OK")); return err;
    }
TInt StateLoad(RFs& aFs, CPsxCore& aCore, TInt aSlot)
    {
    TFileName path; StatePath(path, aCore.GameName(), aSlot);
    RFile f; TInt err = f.Open(aFs, path, EFileRead); if (err) return err;
    TInt size; f.Size(size); RBuf8 buf; err = buf.Create(size);
    if (!err) { err = f.Read(buf); if (!err) err = aCore.LoadState(buf); }
    f.Close(); buf.Close(); TLog::Write(err ? _L8("Load state gagal") : _L8("Load state OK")); return err;
    }
