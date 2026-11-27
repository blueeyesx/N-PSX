// g++ -O2 -I../inc test_input.cpp ../src/InputMap.cpp -o test_input && ./test_input
#include <stdio.h>
#include <string.h>
#include "InputMap.h"
static int fails = 0;
#define CHECK(cond, msg) do { if (!(cond)) { printf("GAGAL: %s (baris %d)\n", msg, __LINE__); fails++; } else printf("ok    : %s\n", msg); } while (0)
static const r_u16 B(int b) { return (r_u16)(1u << b); }
int main()
    {
    CInputMap m;
    m.Bind(100, EBtnCross); m.Bind(101, EBtnLeft); m.Bind(102, EBtnStart); m.Bind(200, EActMenu);
    CHECK(m.Mask() == 0, "awal: tidak ada tombol");
    m.KeyDown(100); CHECK(m.Mask() == B(EBtnCross), "tahan satu tombol -> Silang");
    m.KeyDown(101); CHECK(m.Mask() == (B(EBtnCross) | B(EBtnLeft)), "dua tombol sekaligus (Silang + Kiri)");
    m.KeyDown(100); m.KeyDown(100); m.KeyUp(100); CHECK(m.Mask() == B(EBtnLeft), "auto-repeat tidak menggandakan; lepas satu tombol");
    m.KeyUp(101); CHECK(m.Mask() == 0, "lepas semua -> kosong");
    CHECK(m.KeyDown(200) == EActMenu && m.Mask() == 0, "tombol aksi MENU: dikembalikan sebagai aksi, bukan tombol PS1");
    CHECK(m.KeyDown(999) == -1 && m.Mask() == 0, "tombol tak terikat: diabaikan");
    m.Bind(201, EActShot); CHECK(m.KeyDown(201) == EActShot && m.Mask() == 0 && CInputMap::ButtonFromName("shot", 4) == EActShot, "tombol aksi SHOT: kode aksi dikembalikan, tidak memengaruhi pad");

    m.Bind(103, EBtnCross); m.KeyDown(100); m.KeyDown(103); m.KeyUp(100); CHECK(m.Mask() == B(EBtnCross), "dua tombol ke satu tombol PS1: tetap ditekan selama salah satu ditahan");
    m.KeyUp(103); m.ClearHeld();
    m.Rebind(EBtnCross, 300); CHECK(m.Lookup(100) == -1 && m.Lookup(103) == -1 && m.Lookup(300) == EBtnCross, "Rebind: hanya kode baru yang tersisa untuk tombol itu");
    int ks[8]; m.Bind(301, EBtnCross); CHECK(m.KeysFor(EBtnCross, ks, 8) == 2 && m.FirstKeyFor(EBtnCross) == 300, "KeysFor/FirstKeyFor");
    m.Unbind(301); CHECK(m.Lookup(301) == -1, "Unbind");

    { CInputMap r; r.Bind(1, EBtnUp); r.Bind(2, EBtnLeft); r.Bind(3, EBtnCross); r.Bind(4, EBtnL1);
      r.SetRotation(1); r.KeyDown(1); CHECK(r.Mask() == B(EBtnRight), "rotasi 90: Atas -> Kanan");
      r.KeyUp(1); r.KeyDown(2); CHECK(r.Mask() == B(EBtnUp), "rotasi 90: Kiri -> Atas");
      r.KeyUp(2); r.KeyDown(3); CHECK(r.Mask() == B(EBtnSquare), "rotasi 90: Silang -> Kotak (tombol wajah ikut berputar)");
      r.KeyUp(3); r.KeyDown(4); CHECK(r.Mask() == B(EBtnL1), "rotasi tidak memengaruhi L1");
      r.SetRotation(2); r.KeyUp(4); r.KeyDown(1); CHECK(r.Mask() == B(EBtnDown), "rotasi 180: Atas -> Bawah");
      r.SetRotation(4); CHECK(r.Rotation() == 0, "rotasi 360 kembali ke 0"); }

    { char buf[1024]; m.SetRotation(3); int n = m.Serialize(buf, sizeof(buf)); CInputMap p; bool ok = p.Parse(buf, n);
      CHECK(ok && p.Lookup(300) == EBtnCross && p.Lookup(101) == EBtnLeft && p.Lookup(200) == EActMenu && p.Rotation() == 3, "serialisasi lalu parse: isi dan rotasi kembali sama");
      CHECK(strstr(buf, "101=LEFT") != 0 && strstr(buf, "ROT=3") != 0, "format teks: KODE=NAMA dan ROT=n"); }
    { const char* t = "# komentar\n 10=cross\n11=Triangle\nsampah\n12=TIDAKADA\nROT=1\n"; CInputMap p; bool ok = p.Parse(t, (int)strlen(t));
      CHECK(ok && p.Lookup(11) == EBtnTriangle && p.Lookup(12) == -1 && p.Rotation() == 1, "parse toleran: huruf kecil, baris salah diabaikan"); }
    { CInputMap p; CHECK(!p.Parse("tidak ada ikatan\n", 17), "parse tanpa ikatan valid -> false"); }
    { int nm = 0; for (int i = 0; i < CInputMap::KButtons; i++) { const char* s = CInputMap::ButtonName(CInputMap::ButtonOrder(i)); if (s) nm++; }
      CHECK(nm == CInputMap::KButtons && CInputMap::ButtonFromName("start", 5) == EBtnStart, "daftar 14 tombol punya nama; nama->tombol"); }
    printf("\n%s (%d gagal)\n", fails ? "ADA YANG GAGAL" : "SEMUA UJI LULUS", fails);
    return fails ? 1 : 0;
    }
