// Deklarasi bersama NPSX
#ifndef PSX_H
#define PSX_H
#include <e32base.h>
#include <e32std.h>
#include <f32file.h>
#include <es_sock.h>
#include <in_sock.h>
#include <imageconversion.h>
#include <fbs.h>
#include "R3000.h"
#include "Gpu.h"
#include "PsxBus.h"
#include <bautils.h>

_LIT(KCfgFile,   "C:\\Data\\NPSX.ini");   // lokasi tetap; menyimpan pilihan drive/folder

// Lokasi dinamis (bisa diganti dari menu "Storage" atau config.ini)
enum TDirId { EDirRoot, EDirBios, EDirGames, EDirWall, EDirCover, EDirState, EDirCheat, EDirLang, EDirShots };
void      PsxSetPaths(TInt aDrive, const TDesC& aBiosDir, const TDesC& aGameDir); // aDrive: 'C','E',... ; dir kosong = bawaan
TFileName PsxDir(TDirId aId);        // selalu diakhiri backslash
TFileName PsxBiosFile();             // <bios dir>\scph1001.bin
TFileName PsxLogFile();
TInt      PsxDrive();
void      PsxMakeDirs(RFs& aFs);
TBool     PsxNextDrive(RFs& aFs);    // pindah ke drive lokal berikutnya yang tersedia

// Urutan pilihan menu: Auto, Landscape, Portrait, Landscape terbalik, Portrait terbalik.
enum TOrientMode { EOrientAuto, EOrientLandscape, EOrientPortrait, EOrientLandscapeFlip, EOrientPortraitFlip };
enum TViewMode   { EViewList, EViewGrid2x2, EViewGrid2x3, EViewGrid3x3, EViewGrid3x4, EViewModeCount };
// Mode eksekusi CPU. ECpuDynarec = dynarec ARM EKSPERIMENTAL (jatuh kembali ke cache blok bila chunk kode tak bisa dibuat).
enum TCpuMode   { ECpuInterp, ECpuBlocks, ECpuDynarec, ECpuModeCount };
enum TNetMode    { ENetOff, ENetWifiHost, ENetWifiJoin, ENetBtHost, ENetBtJoin };

struct TPsxConfig
    {
    TOrientMode iOrient;
    TInt        iWallpaper;   // indeks file wallpaper
    TBuf<8>     iLang;        // "en", "id", ...
    TInt        iFrameSkip;   // 0..4
    TInt        iNetPort;
    TInt        iViewMode;    // TViewMode: daftar / grid 2x2 2x3 3x3 3x4
    TInt        iCpuMode;     // TCpuMode: interpreter / cache blok
    TInt        iDrive;       // huruf drive: 'C', 'E', 'F' ...
    TBuf<64>    iBiosDir;     // kosong = folder bios bawaan
    TBuf<64>    iGameDir;     // kosong = folder games bawaan
    };

// ---- Config ----
void ConfigLoad(RFs& aFs, TPsxConfig& aCfg);
void ConfigSave(RFs& aFs, const TPsxConfig& aCfg);

// ---- Log ----
class TLog
    {
public:
    static void Open(RFs& aFs);
    static void Write(const TDesC8& aMsg);
    static void SendL();     // kirim lewat Bluetooth / e-mail (SendUI)
    };

// ---- I18n ----
class CI18n : public CBase
    {
public:
    static CI18n* NewL(RFs& aFs, const TDesC& aLang);
    ~CI18n();
    const TDesC& T(const TDesC8& aKey);   // kembalikan teks, atau key jika tidak ada
private:
    void LoadL(RFs& aFs, const TDesC& aLang);
    RPointerArray<HBufC8> iKeys;
    RPointerArray<HBufC>  iVals;
    };

// ---- Core emulator (stub) ----
class MPsxVideoSink
    {
public:
    // aRgb565: bingkai RGB565 RAPAT (stride = aDispW, tinggi aDispH); aTexW x aTexH = ukuran tekstur GL yang dialokasikan (sub-gambar diunggah ke pojok kiri-atas)
    virtual void PresentFrame(const TUint16* aRgb565, TInt aTexW, TInt aTexH, TInt aDispW, TInt aDispH, TInt aX, TInt aY, TInt aWidth, TInt aHeight) = 0;
    };

class CSymFileReader;
class CDynarec;
class CPsxAudio;
class CPsxCore : public CBase
    {
public:
    static CPsxCore* NewL(RFs& aFs, MPsxVideoSink& aSink);
    ~CPsxCore();
    TInt LoadBios(const TDesC& aPath);       // BIOS 512 KB (scph1001.bin), lalu CPU di-reset
    TInt LoadDisc(const TDesC& aPath);       // .cue/.bin/.iso/.img (dibaca langsung dari kartu memori)
    void SetInput(TInt aPad, TUint16 aMask); // bit tombol PS1
    void RunFrame();                         // jalankan 1 frame (CPU R3000A + VBLANK)
    TInt SaveState(RBuf8& aOut);
    TInt LoadState(const TDesC8& aIn);
    void SetCheats(const RArray<TUint32>& aAddr, const RArray<TUint16>& aVal);
    const TDesC& GameName() const { return iGame; }
    TInt  TakeScreenshot(TDes& aOutName);   // simpan layar saat ini sebagai PNG di <drive>:\PSX\screenshots\ ; aOutName = nama berkas
    CPsxBus* Cpu() { return iCpu; }
    TBool EnableDynarec();                  // buat chunk kode + CDynarec bila belum ada; EFalse bila gagal
    void SetCpuMode(TInt aMode);            // ECpuInterp = interpreter murni; ECpuBlocks (dan ECpuDynarec sementara) = cache blok. Aman diganti kapan saja
    void ForcePresent() { iForcePresent = ETrue; }   // wajib tampil ulang pada langkah berikutnya (ganti layar, pesan toast selesai, dst.)
    void SetFrameSkip(TInt aSkip) { iFrameSkip = aSkip < 0 ? 0 : aSkip; }   // tampilkan 1 dari (aSkip+1) langkah; emulasi tetap jalan penuh
private:
    CPsxCore(RFs& aFs, MPsxVideoSink& aSink);
    void ConstructL();
    void CloseDisc();
    void ComposeState(CStateWriter& aW);
    void LoadCards();            // memcard1.mcr / memcard2.mcr dari folder PSX (gambar mentah 128 KB)
    void SaveCards();            // tulis kartu yang berubah
    RFs& iFs;
    MPsxVideoSink& iSink;
    TFileName iGame;
    TUint16* iVram;  // 1024x512 RGB565 (PS1 VRAM)
    TUint8*  iRam;   // 2 MB RAM utama
    TUint8*  iBios;  // 512 KB BIOS
    CPsxBus* iCpu;
    CGpu*    iGpu;
    TUint16* iFrame;  // hasil konversi layar (RGB565) untuk tekstur GL
    TBool    iBiosOk;
    CPsxAudio* iAudio;
    CSymFileReader* iDiscReader;
    CDisc*   iDisc;
    TInt     iVblankAcc;      // siklus sejak VBLANK terakhir
    TInt     iFrameSkip, iFrameCount;
    TInt     iBudget, iLogTick;   // iBudget: instruksi yang benar-benar dijalankan pada langkah terakhir; iLogTick: penghitung log
    TTime    iLastStep, iLastPresent; TBool iHaveLast; TInt64 iCredit;   // pacing waktu nyata: kredit instruksi = waktu berlalu x 33,87 MHz
    RChunk   iCodeChunk; TBool iChunkOpen; CDynarec* iDyn; TUint iStatNat0;   // dynarec: chunk kode dapat-eksekusi + penerjemah
    TBool    iForcePresent;       // paksa unggah layar walau tidak ada perubahan
    // statistik diagnosis (dirata-ratakan lalu ditulis ke log tiap 150 langkah)
    TInt     iStatInstr, iStatPresents, iStatPresentUs;
    TInt64   iStatRunUs;
    TUint    iStatPix0, iStatTri0, iStatRect0, iStatXfer0, iStatBlk0, iStatBlkInstr0, iStatFb0, iStatIdle0, iStatSec0, iStatReads0, iStatLink0;
    TInt64   iStatReadUs0;
    TInt     iCardTimer;      // tunda penyimpanan beberapa langkah setelah tulis terakhir
    TUint16  iPad[2];
    RArray<TUint32> iCheatAddr;
    RArray<TUint16> iCheatVal;
    };

// ---- Cheat ----
// Format E:\PSX\cheats\<game>.cht : satu baris per cheat "AAAAAAAA VVVV" (heks, gaya GameShark 80-type)
TInt CheatsLoad(RFs& aFs, const TDesC& aGame, RArray<TUint32>& aAddr, RArray<TUint16>& aVal);

// ---- Save state ----
TInt StateSave(RFs& aFs, CPsxCore& aCore, TInt aSlot);
TInt StateLoad(RFs& aFs, CPsxCore& aCore, TInt aSlot);

// ---- Pemetaan tombol (KeyDefaults.cpp) ----
class CInputMap;
void InputDefaults(CInputMap& aMap);
void InputLoad(RFs& aFs, CInputMap& aMap);
void InputSave(RFs& aFs, const CInputMap& aMap);
void KeyName(TInt aScan, TDes& aOut);

// ---- Orientasi ----
class MOrientObserver
    {
public:
    virtual void OrientationChanged(TOrientMode aEffective) = 0;
    };

class COrientation : public CBase
    {
public:
    static COrientation* NewL(MOrientObserver& aObs);
    ~COrientation();
    void SetMode(TOrientMode aMode);
    TOrientMode Mode() const { return iMode; }
    TBool HasSensor() const { return iHasSensor; }
    void OnAccel(TInt aXmg, TInt aYmg, TInt aZmg); // dipanggil dari callback sensor (milli-g)
private:
    COrientation(MOrientObserver& aObs);
    void ConstructL();
    MOrientObserver& iObs;
    TOrientMode iMode;
    TOrientMode iCurrent;
    TBool iHasSensor;
    TInt iStableCount;
    TOrientMode iCandidate;
    };

// ---- Netplay ----
class CNetplay : public CBase
    {
public:
    static CNetplay* NewL();
    ~CNetplay();
    TInt Start(TNetMode aMode, const TDesC& aAddrOrName, TInt aPort);
    void Stop();
    TBool Active() const { return iMode != ENetOff; }
    // lockstep: kirim input lokal, tunggu input remote (timeout ms)
    TInt Exchange(TUint16 aLocal, TUint16& aRemote, TInt aTimeoutMs);
private:
    CNetplay();
    TNetMode iMode;
    RSocketServ iServ;
    RSocket iListen;
    RSocket iSock;
    TBool iConnected;
    };
#endif
