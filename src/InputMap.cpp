#include "InputMap.h"

struct TName { int btn; const char* name; };
static const TName kNames[] = {
    { EBtnUp, "UP" }, { EBtnDown, "DOWN" }, { EBtnLeft, "LEFT" }, { EBtnRight, "RIGHT" },
    { EBtnCross, "CROSS" }, { EBtnCircle, "CIRCLE" }, { EBtnSquare, "SQUARE" }, { EBtnTriangle, "TRIANGLE" },
    { EBtnL1, "L1" }, { EBtnL2, "L2" }, { EBtnR1, "R1" }, { EBtnR2, "R2" },
    { EBtnStart, "START" }, { EBtnSelect, "SELECT" }, { EActMenu, "MENU" }, { EActShot, "SHOT" } };
static const int kNameCount = (int)(sizeof(kNames) / sizeof(kNames[0]));

CInputMap::CInputMap() : iCount(0), iHeldCount(0), iRot(0), iOrientRot(0) {}
void CInputMap::Clear() { iCount = 0; iHeldCount = 0; }

const char* CInputMap::ButtonName(int b) { for (int i = 0; i < kNameCount; i++) if (kNames[i].btn == b) return kNames[i].name; return 0; }
int CInputMap::ButtonOrder(int i) { return (i >= 0 && i < KButtons) ? kNames[i].btn : -1; }

static bool NameEq(const char* a, int alen, const char* b)
    { int i = 0; for (; i < alen && b[i]; i++) { char c = a[i]; if (c >= 'a' && c <= 'z') c = (char)(c - 32); if (c != b[i]) return false; } return i == alen && b[i] == 0; }

int CInputMap::ButtonFromName(const char* n, int len)
    { for (int i = 0; i < kNameCount; i++) if (NameEq(n, len, kNames[i].name)) return kNames[i].btn; return -1; }

void CInputMap::Bind(int scan, int btn)
    {
    for (int i = 0; i < iCount; i++) if (iBind[i].scan == scan) { iBind[i].btn = btn; return; }
    if (iCount < KMaxBinds) { iBind[iCount].scan = scan; iBind[iCount].btn = btn; iCount++; }
    }

void CInputMap::Unbind(int scan)
    { for (int i = 0; i < iCount; i++) if (iBind[i].scan == scan) { iBind[i] = iBind[iCount - 1]; iCount--; return; } }

void CInputMap::Rebind(int btn, int scan)
    {
    for (int i = 0; i < iCount;) { if (iBind[i].btn == btn) { iBind[i] = iBind[iCount - 1]; iCount--; } else i++; }
    Bind(scan, btn);
    }

int CInputMap::Lookup(int scan) const { for (int i = 0; i < iCount; i++) if (iBind[i].scan == scan) return iBind[i].btn; return -1; }
int CInputMap::FirstKeyFor(int btn) const { for (int i = 0; i < iCount; i++) if (iBind[i].btn == btn) return iBind[i].scan; return -1; }
int CInputMap::KeysFor(int btn, int* out, int max) const { int n = 0; for (int i = 0; i < iCount && n < max; i++) if (iBind[i].btn == btn) out[n++] = iBind[i].scan; return n; }

int CInputMap::KeyDown(int scan)
    {
    const int b = Lookup(scan);
    if (b < 0) return -1;
    if (b >= 100) return b;                                                  // aksi emulator: tidak ikut "ditahan"
    for (int i = 0; i < iHeldCount; i++) if (iHeld[i] == scan) return -1;    // pengulangan otomatis: abaikan
    if (iHeldCount < KMaxHeld) iHeld[iHeldCount++] = scan;
    return -1;
    }

void CInputMap::KeyUp(int scan)
    { for (int i = 0; i < iHeldCount; i++) if (iHeld[i] == scan) { iHeld[i] = iHeld[iHeldCount - 1]; iHeldCount--; return; } }

void CInputMap::ClearHeld() { iHeldCount = 0; }

// Putar searah jarum jam dalam kelompoknya: D-pad (atas, kanan, bawah, kiri) dan tombol wajah (segitiga, lingkaran, silang, kotak)
int CInputMap::Rotate(int b) const
    {
    if (iRot == 0 && iOrientRot == 0) return b;
    static const int dpad[4] = { EBtnUp, EBtnRight, EBtnDown, EBtnLeft };
    static const int face[4] = { EBtnTriangle, EBtnCircle, EBtnCross, EBtnSquare };
    for (int i = 0; i < 4; i++)
        {
        if (dpad[i] == b) return dpad[(i + iRot + iOrientRot) & 3];
        if (face[i] == b) return face[(i + iRot) & 3];
        }
    return b;
    }

r_u16 CInputMap::Mask() const
    {
    r_u16 m = 0;
    for (int i = 0; i < iHeldCount; i++) { int b = Lookup(iHeld[i]); if (b >= 0 && b < 16) m |= (r_u16)(1u << Rotate(b)); }
    return m;
    }

// ---------------- teks ----------------
static int PutInt(char* o, int cap, int pos, int v)
    {
    char tmp[12]; int n = 0; bool neg = v < 0; unsigned u = neg ? (unsigned)(-v) : (unsigned)v;
    do { tmp[n++] = (char)('0' + u % 10); u /= 10; } while (u && n < 11);
    if (neg && pos < cap) o[pos++] = '-';
    while (n && pos < cap) o[pos++] = tmp[--n];
    return pos;
    }

int CInputMap::Serialize(char* o, int cap) const
    {
    int p = 0;
    for (int i = 0; i < iCount; i++)
        {
        const char* nm = ButtonName(iBind[i].btn); if (!nm) continue;
        if (p + 24 >= cap) break;
        p = PutInt(o, cap, p, iBind[i].scan); o[p++] = '=';
        for (int k = 0; nm[k]; k++) o[p++] = nm[k];
        o[p++] = '\n';
        }
    if (p + 8 < cap) { o[p++] = 'R'; o[p++] = 'O'; o[p++] = 'T'; o[p++] = '='; p = PutInt(o, cap, p, iRot); o[p++] = '\n'; }
    return p;
    }

bool CInputMap::Parse(const char* t, int len)
    {
    CInputMap fresh; int rot = 0;
    for (int i = 0; i < len;)
        {
        int j = i; while (j < len && t[j] != '\n' && t[j] != '\r') j++;
        int eq = i; while (eq < j && t[eq] != '=') eq++;
        if (eq > i && eq < j)
            {
            if (NameEq(t + i, eq - i, "ROT")) { int v = 0; for (int k = eq + 1; k < j; k++) if (t[k] >= '0' && t[k] <= '9') v = v * 10 + (t[k] - '0'); rot = v; }
            else
                {
                bool neg = false; int v = 0, k = i; if (t[k] == '-') { neg = true; k++; }
                bool ok = k < eq; for (; k < eq; k++) { if (t[k] < '0' || t[k] > '9') { ok = false; break; } v = v * 10 + (t[k] - '0'); }
                int b = ButtonFromName(t + eq + 1, j - eq - 1);
                if (ok && b >= 0) fresh.Bind(neg ? -v : v, b);
                }
            }
        i = j; while (i < len && (t[i] == '\n' || t[i] == '\r')) i++;
        }
    if (fresh.iCount == 0) return false;
    *this = fresh; iRot = rot & 3; iHeldCount = 0;
    return true;
    }
