// Pemetaan tombol ponsel -> tombol PlayStation. C++ murni (kode scan dipakai sebagai bilangan bulat), jadi bisa diuji di PC.
#ifndef INPUTMAP_H
#define INPUTMAP_H
#include "R3000.h"

// Nomor bit tombol PS1 (sama dengan CPsxBus::SetPad)
enum TPadBtn
    {
    EBtnSelect = 0, EBtnStart = 3, EBtnUp = 4, EBtnRight = 5, EBtnDown = 6, EBtnLeft = 7,
    EBtnL2 = 8, EBtnR2 = 9, EBtnL1 = 10, EBtnR1 = 11, EBtnTriangle = 12, EBtnCircle = 13, EBtnCross = 14, EBtnSquare = 15,
    EActMenu = 100,                                  // aksi emulator: kembali ke menu (bukan tombol PS1)
    EActShot = 101                                   // aksi emulator: ambil screenshot
    };

class CInputMap
    {
public:
    enum { KMaxBinds = 64, KMaxHeld = 16, KButtons = 16 };      // 14 tombol PS1 + aksi MENU + aksi SHOT
    CInputMap();
    void  Clear();                                   // hapus semua ikatan
    void  Bind(int aScan, int aBtn);                 // aScan -> aBtn (menggantikan ikatan lama aScan)
    void  Rebind(int aBtn, int aScan);               // jadikan aScan satu-satunya tombol untuk aBtn
    void  Unbind(int aScan);
    int   Lookup(int aScan) const;                   // -1 bila tidak terikat
    int   FirstKeyFor(int aBtn) const;               // kode scan pertama untuk aBtn, atau -1
    int   KeysFor(int aBtn, int* aOut, int aMax) const;
    // status tombol yang sedang ditahan
    int   KeyDown(int aScan);                        // kembalikan kode aksi (EActMenu/EActShot) bila tombol itu aksi; selain itu -1
    void  KeyUp(int aScan);
    void  ClearHeld();                               // mis. saat aplikasi kehilangan fokus
    r_u16 Mask() const;                              // gabungan tombol PS1 yang sedang ditekan (1 = ditekan)
    void  SetRotation(int aQuarterTurns) { iRot = aQuarterTurns & 3; }   // rotasi manual D-pad & tombol wajah
    int   Rotation() const { return iRot; }
    int   OrientationRotation() const { return iOrientRot; }
    void  SetOrientationRotation(int aQuarterTurns) { iOrientRot = aQuarterTurns & 3; } // koreksi D-pad mengikuti orientasi layar
    // teks: baris "KODE=NAMA" (KODE desimal) + "ROT=n"
    int   Serialize(char* aOut, int aCap) const;     // mengembalikan panjang
    bool  Parse(const char* aText, int aLen);        // mengganti seluruh isi; false bila tak ada ikatan valid
    static const char* ButtonName(int aBtn);         // "CROSS", "L1", ...; 0 bila tidak dikenal
    static int  ButtonFromName(const char* aName, int aLen);
    static int  ButtonOrder(int aIdx);               // aIdx 0..15 -> nomor bit / aksi (urutan tampil di layar pemetaan)
private:
    struct TBind { int scan; int btn; };
    int   Rotate(int aBtn) const;
    TBind iBind[KMaxBinds]; int iCount;
    int   iHeld[KMaxHeld]; int iHeldCount;
    int   iRot;
    int   iOrientRot;
    };
#endif
