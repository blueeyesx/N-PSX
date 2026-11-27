// Bagian Symbian dari pemetaan tombol: layout bawaan keypad N95/N82, nama tombol untuk layar, baca/tulis keymap.ini.
// Konstanta kode scan memakai nama dari <e32keys.h>. EStdKeyNkpAsterisk dan EStdKeyHash perlu dicocokkan dengan SDK Anda.
#include <e32keys.h>
#include "Psx.h"
#include "InputMap.h"

void InputDefaults(CInputMap& m)
    {
    m.Clear();
    // D-pad = arah; tombol tengah = Silang
    m.Bind(EStdKeyUpArrow, EBtnUp);   m.Bind(EStdKeyDownArrow, EBtnDown);
    m.Bind(EStdKeyLeftArrow, EBtnLeft); m.Bind(EStdKeyRightArrow, EBtnRight);
    m.Bind(EStdKeyDevice3, EBtnCross);
    // keypad: 2/4/6/8 membentuk wajik tombol (atas = Segitiga, kiri = Kotak, kanan = Lingkaran, bawah = Silang)
    m.Bind('2', EBtnTriangle); m.Bind('4', EBtnSquare); m.Bind('6', EBtnCircle); m.Bind('8', EBtnCross); m.Bind('5', EBtnCross);
    // bahu: sudut keypad
    m.Bind('1', EBtnL1); m.Bind('3', EBtnR1); m.Bind('7', EBtnL2); m.Bind('9', EBtnR2);
    // Select / Start
    m.Bind(EStdKeyNkpAsterisk, EBtnSelect); m.Bind(EStdKeyHash, EBtnStart); m.Bind(EStdKeyYes, EBtnStart);
    // soft key = kembali ke menu emulator
    m.Bind(EStdKeyDevice0, EActMenu); m.Bind(EStdKeyDevice1, EActMenu);
    // tombol 0 = ambil screenshot
    m.Bind('0', EActShot);
    m.SetRotation(0);
    }

void KeyName(TInt aScan, TDes& aOut)
    {
    if (aScan >= '0' && aScan <= '9') { aOut.Zero(); aOut.Append((TChar)aScan); return; }
    switch (aScan)
        {
        case EStdKeyUpArrow:    aOut = _L("Atas"); break;
        case EStdKeyDownArrow:  aOut = _L("Bawah"); break;
        case EStdKeyLeftArrow:  aOut = _L("Kiri"); break;
        case EStdKeyRightArrow: aOut = _L("Kanan"); break;
        case EStdKeyDevice3:    aOut = _L("OK"); break;
        case EStdKeyDevice0:    aOut = _L("Soft kiri"); break;
        case EStdKeyDevice1:    aOut = _L("Soft kanan"); break;
        case EStdKeyYes:        aOut = _L("Kirim"); break;
        case EStdKeyNo:         aOut = _L("Akhiri"); break;
        case EStdKeyBackspace:  aOut = _L("C"); break;
        case EStdKeyEnter:      aOut = _L("Enter"); break;
        case EStdKeyNkpAsterisk: aOut = _L("*"); break;
        case EStdKeyHash:       aOut = _L("#"); break;
        default:                aOut.Format(_L("Tombol %d"), aScan); break;
        }
    }

static void KeymapPath(TFileName& aOut) { aOut = PsxDir(EDirRoot); aOut.Append(_L("keymap.ini")); }

// Muat keymap.ini; bila tidak ada / rusak pakai layout bawaan
void InputLoad(RFs& aFs, CInputMap& aMap)
    {
    InputDefaults(aMap);
    TFileName path; KeymapPath(path);
    RFile f; if (f.Open(aFs, path, EFileRead | EFileShareReadersOnly) != KErrNone) return;
    TBuf8<2048> buf; TInt err = f.Read(buf); f.Close();
    if (err == KErrNone) aMap.Parse((const char*)buf.Ptr(), buf.Length());      // gagal parse: isi bawaan tetap
    }

void InputSave(RFs& aFs, const CInputMap& aMap)
    {
    char text[1536]; TInt n = aMap.Serialize(text, sizeof(text));
    TFileName path; KeymapPath(path);
    RFile f; if (f.Replace(aFs, path, EFileWrite) != KErrNone) return;
    f.Write(TPtrC8((const TUint8*)text, n)); f.Close();
    }
