// Inti emulasi PS1. Sudah ada: CPU R3000A (R3000.cpp), GPU software + VRAM (Gpu.cpp), bus + DMA kanal 2/6 + timer dasar (PsxBus.cpp),
// RAM 2 MB, BIOS 512 KB, VBLANK, cheat, save state.
// + SPU (Spu.cpp: 24 voice ADPCM + ADSR, DMA kanal 4) dengan keluaran audio PsxAudio.cpp.
// + CD-ROM (Cdrom.cpp: perintah dasar, baca .cue/.bin/.iso, DMA kanal 3) dan joypad digital (SIO0).
// + memory card (MemCard.cpp: protokol baca/tulis/ID, berkas .mcr). Belum ada: reverb/noise/pitch-mod SPU, audio CD/XA, MDEC, dynarec.
#include "Psx.h"
#include "PsxAudio.h"
#include "Screenshot.h"
#include <bautils.h>

static const TInt KRamBytes  = 2 * 1024 * 1024;
static const TInt KBiosBytes = 512 * 1024;
static const TInt KVramBytes = 1024 * 512 * 2;
static const TInt KInstrPerFrame = 120000;   // anggaran instruksi per frame (PS1 asli ~560.000); naikkan jika perangkat kuat

// Catat heap proses pada setiap tahap alokasi inti untuk diagnosis perangkat Symbian.
static void LogCoreHeap(const TDesC8& aStage)
    {
    TInt largest = 0;
    TInt freeBytes = User::Available(largest);
    TBuf8<128> msg;
    msg.Format(_L8("HEAP: %S free=%d largest=%d"), &aStage, freeBytes, largest);
    TLog::Write(msg);
    }

// Pembungkus RFile untuk CDisc (citra disc dibaca langsung dari kartu memori, tidak dimuat ke RAM)
class CSymFileReader : public CBase, public IFileReader
    {
public:
    static CSymFileReader* NewL(RFs& aFs, const TDesC& aPath)
        {
        CSymFileReader* s = new (ELeave) CSymFileReader; CleanupStack::PushL(s);
        User::LeaveIfError(s->iFile.Open(aFs, aPath, EFileRead | EFileShareReadersOnly));
        User::LeaveIfError(s->iFile.Size(s->iSize));
        CleanupStack::Pop(); return s;
        }
    ~CSymFileReader() { iFile.Close(); }
    bool  Read(r_u32 aOff, r_u8* aBuf, r_u32 aLen)
        { TPtr8 p(aBuf, 0, (TInt)aLen); if (iFile.Read((TInt)aOff, p) != KErrNone) return false; return (r_u32)p.Length() == aLen; }
    r_u32 Size() { return (r_u32)iSize; }
private:
    RFile iFile; TInt iSize;
    };

CPsxCore* CPsxCore::NewL(RFs& aFs, MPsxVideoSink& aSink)
    {
    CPsxCore* s = new (ELeave) CPsxCore(aFs, aSink);
    CleanupStack::PushL(s); s->ConstructL(); CleanupStack::Pop();
    return s;
    }
CPsxCore::CPsxCore(RFs& aFs, MPsxVideoSink& aSink) : iFs(aFs), iSink(aSink) {}

void CPsxCore::ConstructL()
    {
    LogCoreHeap(_L8("awal core"));
    iVram = (TUint16*)User::AllocL(KVramBytes);   Mem::FillZ(iVram, KVramBytes);
    LogCoreHeap(_L8("setelah VRAM 1MB"));
    iRam  = (TUint8*) User::AllocL(KRamBytes);    Mem::FillZ(iRam,  KRamBytes);
    LogCoreHeap(_L8("setelah RAM 2MB"));
    iBios = (TUint8*) User::AllocL(KBiosBytes);   Mem::FillZ(iBios, KBiosBytes);
    LogCoreHeap(_L8("setelah BIOS 512KB"));
    iFrame = (TUint16*)User::AllocL(1024 * 512 * 2); Mem::FillZ(iFrame, 1024 * 512 * 2);
    LogCoreHeap(_L8("setelah framebuffer 1MB"));
    iGpu  = new (ELeave) CGpu(iVram);
    LogCoreHeap(_L8("setelah objek GPU"));
    iCpu  = new (ELeave) CPsxBus;
    LogCoreHeap(_L8("setelah objek CPU bus"));
    TBuf8<160> memDetail;
    memDetail.Format(_L8("MEM: sizeof CPsxBus=%d; CPU arena=262144; SPU RAM=524288; SPU ring=65536"), (TInt)sizeof(CPsxBus));
    TLog::Write(memDetail);
    iCpu->SetMemory(iRam, iBios);
    iCpu->SetGpu(iGpu);
    iCpu->Reset();
    LoadCards();
    LogCoreHeap(_L8("setelah memory card"));
    TRAP_IGNORE(iAudio = CPsxAudio::NewL(iCpu->Spu()));   // bila gagal, emulator tetap jalan tanpa suara
    LogCoreHeap(_L8("setelah audio"));
    }

CPsxCore::~CPsxCore()
    {
    SaveCards(); delete iAudio; CloseDisc(); delete iCpu; delete iGpu; User::Free(iFrame); User::Free(iBios); User::Free(iRam); User::Free(iVram);
    iCheatAddr.Close(); iCheatVal.Close();
    }

TInt CPsxCore::LoadBios(const TDesC& aPath)
    {
    iBiosOk = EFalse;
    RFile f; TInt err = f.Open(iFs, aPath, EFileRead);
    if (err) { TLog::Write(_L8("BIOS tidak ditemukan")); return err; }
    TInt size = 0; f.Size(size);
    if (size != KBiosBytes) { f.Close(); TLog::Write(_L8("BIOS harus 512 KB")); return KErrCorrupt; }
    TPtr8 p(iBios, 0, KBiosBytes);
    err = f.Read(p); f.Close();
    if (err || p.Length() != KBiosBytes) return err ? err : KErrCorrupt;
    iBiosOk = ETrue; iGpu->Reset(); iCpu->Reset();
    TLog::Write(_L8("BIOS dimuat, CPU reset"));
    return KErrNone;
    }

// Memory card: berkas mentah 131.072 byte (.mcr), kompatibel dengan emulator lain. Slot 2 aktif hanya bila berkasnya ada.
static void CardPath(TFileName& aOut, TInt aSlot) { aOut = PsxDir(EDirRoot); aOut.AppendFormat(_L("memcard%d.mcr"), aSlot + 1); }

void CPsxCore::LoadCards()
    {
    for (TInt slot = 0; slot < 2; slot++)
        {
        TFileName path; CardPath(path, slot);
        RFile f; TInt err = f.Open(iFs, path, EFileRead | EFileShareReadersOnly);
        if (err == KErrNone)
            {
            TInt size = 0; f.Size(size);
            if (size == CMemCard::KSize)
                {
                TUint8* buf = (TUint8*)User::Alloc(size);
                if (buf)
                    {
                    TPtr8 p(buf, 0, size);
                    if (f.Read(p) == KErrNone && iCpu->Card(slot).Load(buf, (r_u32)size)) TLog::Write(_L8("Memory card dimuat"));
                    User::Free(buf);
                    }
                }
            else TLog::Write(_L8("Berkas memory card berukuran salah (harus 131072 byte)"));
            f.Close();
            iCpu->SetCardPresent(slot, ETrue);
            }
        else iCpu->SetCardPresent(slot, slot == 0);       // slot 1 selalu ada (kosong bila belum ada berkas); slot 2 hanya bila berkas ada
        }
    }

void CPsxCore::SaveCards()
    {
    for (TInt slot = 0; slot < 2; slot++)
        {
        CMemCard& c = iCpu->Card(slot);
        if (!c.Dirty()) continue;
        TFileName path; CardPath(path, slot);
        RFile f;
        if (f.Replace(iFs, path, EFileWrite) == KErrNone)
            {
            TInt err = f.Write(TPtrC8(c.Data(), CMemCard::KSize)); f.Close();
            if (err == KErrNone) { c.ClearDirty(); TLog::Write(_L8("Memory card disimpan")); } else TLog::Write(_L8("Gagal menyimpan memory card"));
            }
        }
    }

// Penulisan PNG langsung ke RFile (tanpa buffer sebesar gambar)
class CSymFileSink : public IByteSink
    {
public:
    explicit CSymFileSink(RFile& aF) : iF(aF) {}
    bool Write(const r_u8* aData, r_u32 aLen) { return iF.Write(TPtrC8((const TUint8*)aData, (TInt)aLen)) == KErrNone; }
private:
    RFile& iF;
    };

// Screenshot: area tampil GPU saat ini (resolusi asli game) -> PNG 8-bit RGB. Nama: <game>_0001.png, _0002.png, ...
TInt CPsxCore::TakeScreenshot(TDes& aOutName)
    {
    TInt w, h; iGpu->DisplaySize(w, h);
    if (w <= 0 || h <= 0) return KErrNotReady;
    iGpu->Convert(iFrame, 1024);                                      // RGB565, stride 1024
    TFileName dir = PsxDir(EDirShots); iFs.MkDirAll(dir);
    TBuf<40> base;
    if (iGame.Length()) { TParse p; p.Set(iGame, NULL, NULL); base.Copy(p.Name().Left(Min(p.Name().Length(), 40))); } else base = _L("N-PSX");
    for (TInt i = 0; i < base.Length(); i++) { TChar c = base[i]; if (!(c.IsAlphaDigit() || c == '-' || c == '_')) base[i] = '_'; }
    TFileName path;
    for (TInt n = 1; n < 10000; n++)
        { path = dir; path.Append(base); path.AppendFormat(_L("_%04d.png"), n); if (!BaflUtils::FileExists(iFs, path)) break; }
    RFile f; TInt err = f.Create(iFs, path, EFileWrite); if (err) return err;
    CSymFileSink sink(f);
    const TBool ok = WritePngRgb565(sink, (const r_u16*)iFrame, (int)w, (int)h, 1024);
    f.Close();
    if (!ok) { iFs.Delete(path); return KErrGeneral; }
    TParse q; q.Set(path, NULL, NULL); aOutName = q.NameAndExt();
    TLog::Write(_L8("Screenshot disimpan"));
    return KErrNone;
    }

// Mode CPU: interpreter murni, atau cache blok instruksi (hasil identik; lebih cepat). Dynarec ARM belum ada -> memakai cache blok.
void CPsxCore::SetCpuMode(TInt aMode)
    {
    iCpu->SetBlockMode(aMode != ECpuInterp, EFalse);
    TLog::Write(aMode == ECpuInterp ? _L8("Mode CPU: interpreter") : _L8("Mode CPU: cache blok"));
    }

void CPsxCore::CloseDisc()
    {
    if (iCpu) iCpu->Cd().InsertDisc(NULL);
    delete iDisc; iDisc = NULL; delete iDiscReader; iDiscReader = NULL;
    }

// .cue -> baca nama .bin dari FILE di dalamnya; .iso = 2048 byte/sektor; .bin/.img = 2352 byte/sektor
TInt CPsxCore::LoadDisc(const TDesC& aPath)
    {
    CloseDisc(); iGame.Copy(aPath);
    TParse p; p.Set(aPath, NULL, NULL); TPtrC ext(p.Ext());
    TFileName binPath(aPath); TInt secSize = 2352, tracks = 1;
    if (ext.CompareF(_L(".cue")) == 0)
        {
        RFile cf; TInt err = cf.Open(iFs, aPath, EFileRead | EFileShareReadersOnly); if (err) return err;
        TBuf8<4096> txt; err = cf.Read(txt); cf.Close(); if (err) return err;
        TCueInfo info;
        if (!ParseCue((const char*)txt.Ptr(), txt.Length(), info)) { TLog::Write(_L8("File .cue tidak valid")); return KErrCorrupt; }
        TFileName name; name.Copy(TPtrC8((const TUint8*)info.file));
        binPath = p.DriveAndPath(); binPath.Append(name);
        secSize = info.sectorSize; tracks = info.tracks;
        }
    else if (ext.CompareF(_L(".iso")) == 0) secSize = 2048;
    TRAPD(err, iDiscReader = CSymFileReader::NewL(iFs, binPath));
    if (err) { TLog::Write(_L8("Gagal membuka citra disc")); return err; }
    iDisc = new CDisc(iDiscReader, secSize, tracks);
    if (!iDisc) { delete iDiscReader; iDiscReader = NULL; return KErrNoMemory; }
    iCpu->Cd().InsertDisc(iDisc);
    if (iBiosOk) { iGpu->Reset(); iCpu->Reset(); }    // boot ulang lewat BIOS dengan disc terpasang
    LogCoreHeap(_L8("setelah disc dimuat"));
    TLog::Write(_L8("Disc dipasang"));
    return KErrNone;
    }

void CPsxCore::SetInput(TInt aPad, TUint16 aMask) { if (aPad >= 0 && aPad < 2) { iPad[aPad] = aMask; iCpu->SetPad(aPad, aMask); } }

void CPsxCore::SetCheats(const RArray<TUint32>& a, const RArray<TUint16>& v)
    { iCheatAddr.Reset(); iCheatVal.Reset(); for (TInt i = 0; i < a.Count(); i++) { iCheatAddr.Append(a[i]); iCheatVal.Append(v[i]); } }

void CPsxCore::RunFrame()
    {
    if (iBiosOk)
        {
        if (iBudget <= 0) iBudget = KInstrPerFrame;
        TTime t0; t0.UniversalTime();
        iCpu->RunTimed(iBudget);                      // CPU + waktu CD-ROM
        iVblankAcc += iBudget;                        // VBLANK mengikuti waktu emulasi (564.480 siklus @60 Hz), bukan waktu nyata
        while (iVblankAcc >= 564480) { iVblankAcc -= 564480; iCpu->RaiseIrq(0); }
        // Anggaran adaptif: sesuaikan jumlah instruksi per langkah agar waktu CPU ~27 ms dari 33 ms (sisanya untuk gambar/GL)
        TTime t1; t1.UniversalTime();
        TInt us = I64INT(t1.MicroSecondsFrom(t0).Int64());
        if (us < 1000) us = 1000;
        TInt target = (TInt)(((TInt64)iBudget * 27000) / us);
        iBudget += (target - iBudget) / 4;
        if (iBudget < 40000) iBudget = 40000;
        if (iBudget > 1128960) iBudget = 1128960;      // 1.128.960 = kecepatan penuh PS1 pada 30 langkah/detik
        if (++iLogTick >= 150)
            {
            iLogTick = 0;
            TBuf8<192> m; m.Format(_L8("SPEED: %d instr/langkah, %d ms, ~%d%% inv=%d flush=%d"), iBudget, us / 1000, iBudget * 100 / 1128960, (TInt)iCpu->iDbgInval, (TInt)iCpu->iDbgFlush);
            TLog::Write(m);
            LogCoreHeap(_L8("game berjalan"));
            }
        }
    for (TInt i = 0; i < iCheatAddr.Count(); i++)     // cheat gaya GameShark 16-bit, ditulis ulang tiap frame
        { *(TUint16*)(iRam + (iCheatAddr[i] & 0x1FFFFE)) = iCheatVal[i]; iCpu->InvalidateRam(iCheatAddr[i] & 0x1FFFFE, 2); }
    if (iCpu->Card(0).Dirty() || iCpu->Card(1).Dirty()) { if (++iCardTimer >= 20) { iCardTimer = 0; SaveCards(); } } else iCardTimer = 0;   // simpan bila tidak ada tulis baru ~20 langkah
    if (iFrameSkip > 0 && (iFrameCount++ % (iFrameSkip + 1)) != 0) return;     // lewati konversi + unggah tekstur (mahal di ARM11)
    TInt w, h; iGpu->DisplaySize(w, h);
    const TInt texW = (w > 512) ? 1024 : 512, texH = (h > 256) ? 512 : 256;
    iGpu->Convert(iFrame, texW);                      // area tampil VRAM -> RGB565
    iSink.PresentFrame(iFrame, texW, texH, w, h);
    }

// State lengkap (format v3): "PSXS" + versi (4 byte) + bagian bersekat (StateIO.h):
// CPU, bus (joypad, timer, DMA MDEC), CD-ROM, SPU (+RAM suara), MDEC, RAM utama, GPU, VRAM, waktu VBLANK.
// TIDAK ikut: disc yang terpasang, isi memory card (.mcr), buffer audio keluaran.
void CPsxCore::ComposeState(CStateWriter& w)
    {
    iCpu->SaveState(w); iGpu->SaveState(w);
    w.Section("VRAM", iVram, KVramBytes);
    r_u32 core[2] = { (r_u32)iVblankAcc, 0 }; w.Section("CORE", core, 8);
    }

TInt CPsxCore::SaveState(RBuf8& aOut)
    {
    CStateWriter probe(NULL); ComposeState(probe);                                       // tahap 1: ukur
    const TInt total = 8 + (TInt)probe.Size();
    TInt err = aOut.Create(total); if (err) return err;
    aOut.SetLength(total); TUint8* p = (TUint8*)aOut.Ptr();
    p[0] = 'P'; p[1] = 'S'; p[2] = 'X'; p[3] = 'S'; p[4] = 3; p[5] = p[6] = p[7] = 0;
    CStateWriter w(p + 8); ComposeState(w);                                              // tahap 2: tulis
    return KErrNone;
    }

TInt CPsxCore::LoadState(const TDesC8& aIn)
    {
    if (aIn.Length() < 8 || aIn[0] != 'P' || aIn[1] != 'S' || aIn[2] != 'X' || aIn[3] != 'S') return KErrCorrupt;
    if (aIn[4] != 3) return KErrNotSupported;                                            // state format lama (v2) tidak lengkap: tidak dimuat
    CStateReader r(aIn.Ptr() + 8, (r_u32)(aIn.Length() - 8));
    if (!iCpu->ValidateState(r) || !r.Has("GPU0", (r_u32)sizeof(CGpu)) || !r.Has("VRAM", (r_u32)KVramBytes) || !r.Has("CORE", 8)) return KErrCorrupt;   // periksa semua bagian dulu
    iCpu->LoadState(r); iGpu->LoadState(r); r.Copy("VRAM", iVram, (r_u32)KVramBytes);
    r_u32 core[2]; r.Copy("CORE", core, 8); iVblankAcc = (TInt)core[0];
    return KErrNone;
    }
