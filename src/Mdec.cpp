#include "Mdec.h"

static const r_u8 kZigzag[64] = {
     0,  1,  8, 16,  9,  2,  3, 10, 17, 24, 32, 25, 18, 11,  4,  5,
    12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13,  6,  7, 14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
    58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63 };

// matriks skala IDCT bawaan (basis DCT x 2^16 / sqrt(2) pada baris 0) -- game biasanya memuat ulang lewat perintah 3
static const r_s16 kDefaultScale[64] = {
    0x5A82, 0x5A82, 0x5A82, 0x5A82, 0x5A82, 0x5A82, 0x5A82, 0x5A82,
    0x7D8A, 0x6A6D, 0x471C, 0x18F8, (r_s16)0xE707, (r_s16)0xB8E3, (r_s16)0x9592, (r_s16)0x8276,
    0x7641, 0x30FB, (r_s16)0xCF04, (r_s16)0x89BE, (r_s16)0x89BE, (r_s16)0xCF04, 0x30FB, 0x7641,
    0x6A6D, (r_s16)0xE707, (r_s16)0x8276, (r_s16)0xB8E3, 0x471C, 0x7D8A, 0x18F8, (r_s16)0x9592,
    0x5A82, (r_s16)0xA57E, (r_s16)0xA57E, 0x5A82, 0x5A82, (r_s16)0xA57E, (r_s16)0xA57E, 0x5A82,
    0x471C, (r_s16)0x8276, 0x18F8, 0x6A6D, (r_s16)0x9592, (r_s16)0xE707, 0x7D8A, (r_s16)0xB8E3,
    0x30FB, (r_s16)0x89BE, 0x7641, (r_s16)0xCF04, (r_s16)0xCF04, 0x7641, (r_s16)0x89BE, 0x30FB,
    0x18F8, (r_s16)0xB8E3, 0x6A6D, (r_s16)0x8276, 0x7D8A, (r_s16)0x9592, 0x471C, (r_s16)0xE707 };

static inline int S10(r_u32 v) { return (int)((v & 0x3FF) << 22) >> 22; }       // 10 bit bertanda
static inline int Clamp(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

CMdec::CMdec() : iDbgCmds(0), iDbgMacroblocks(0), iFifo(new r_u32[KFifo])
    {
    for (int i = 0; i < 64; i++) { iScale[i] = kDefaultScale[i]; iQuant[0][i] = iQuant[1][i] = 16; }
    Reset();
    }
CMdec::~CMdec() { delete[] iFifo; }

void CMdec::Reset()
    {
    iState = 0; iCmd = 0; iRemaining = 0; iDepth = 3; iSigned = false; iBit15 = false; iCtrl = 0; iTabWords = 0;
    iBlk = 0; iPos = -1; iQScale = 0; iHead = iTail = 0; iHaveHalf = false; iHalfWord = 0;
    }

void CMdec::WriteControl(r_u32 v) { if (v & 0x80000000u) { r_u32 keep = 0; (void)keep; Reset(); } iCtrl = v & 0x60000000u; }

r_u32 CMdec::Status() const
    {
    r_u32 s = 0;
    if (OutWords() == 0) s |= 1u << 31;                                     // FIFO keluaran kosong
    if (iState != 0) s |= 1u << 29;                                         // perintah sedang menerima parameter
    if ((iCtrl & 0x40000000u) && iState == 0) s |= 1u << 28;                // permintaan data masuk
    if ((iCtrl & 0x20000000u) && OutWords() > 0) s |= 1u << 27;             // permintaan data keluar
    s |= (r_u32)(iDepth & 3) << 25; if (iSigned) s |= 1u << 24; if (iBit15) s |= 1u << 23;
    s |= (r_u32)((iBlk + 4) % 6) << 16;                                     // blok berjalan
    s |= (r_u32)(iRemaining > 0 ? iRemaining - 1 : 0xFFFF) & 0xFFFF;
    return s;
    }

void CMdec::PushWord(r_u32 w)
    {
    iFifo[iHead] = w; iHead = (iHead + 1) % KFifo;
    if (iHead == iTail) iTail = (iTail + 1) % KFifo;                         // penuh: buang yang tertua
    }

r_u32 CMdec::ReadWord()
    {
    if (iHead == iTail) return 0;
    r_u32 w = iFifo[iTail]; iTail = (iTail + 1) % KFifo; return w;
    }

void CMdec::WriteWord(r_u32 w)
    {
    if (iState == 0)                                                        // kata perintah
        {
        iCmd = w >> 29; iDbgCmds++;
        switch (iCmd)
            {
            case 1: iState = 1; iRemaining = (int)(w & 0xFFFF); iDepth = (int)((w >> 27) & 3); iSigned = (w >> 26) & 1; iBit15 = (w >> 25) & 1;
                    iBlk = 0; iPos = -1; if (iRemaining == 0) iState = 0; break;
            case 2: iState = 2; iRemaining = (w & 1) ? 32 : 16; iTabWords = 0; break;                // tabel kuantisasi
            case 3: iState = 3; iRemaining = 32; iTabWords = 0; break;                              // tabel skala IDCT
            default: break;                                                                          // perintah lain: tak ada parameter
            }
        return;
        }
    if (iState == 1) { Halfword(w & 0xFFFF); Halfword(w >> 16); if (--iRemaining <= 0) { iState = 0; iBlk = 0; iPos = -1; } return; }
    if (iState == 2)
        {
        const int tab = iTabWords / 16, idx = (iTabWords % 16) * 4;
        if (tab < 2) for (int k = 0; k < 4; k++) iQuant[tab][idx + k] = (r_u8)(w >> (8 * k));
        iTabWords++; if (--iRemaining <= 0) iState = 0; return;
        }
    if (iState == 3)
        {
        const int idx = iTabWords * 2; iScale[idx] = (r_s16)(w & 0xFFFF); iScale[idx + 1] = (r_s16)(w >> 16);
        iTabWords++; if (--iRemaining <= 0) iState = 0; return;
        }
    }

// ---------------- dekode aliran run/level ----------------
void CMdec::Halfword(r_u32 h)
    {
    const bool chroma = (iBlk < 2);                                         // blok 0,1 = Cr,Cb ; 2..5 = Y
    const r_u8* q = iQuant[chroma ? 1 : 0];
    if (iPos < 0)                                                           // koefisien DC: 6 bit skala kuantisasi + 10 bit DC
        {
        if (h == 0xFE00) return;                                            // pengisi
        iQScale = (int)((h >> 10) & 0x3F);
        for (int i = 0; i < 64; i++) iCoef[i] = 0;
        int dc = S10(h);
        iCoef[0] = (iQScale == 0) ? dc * 2 : dc * (int)q[0];
        iCoef[0] = Clamp(iCoef[0], -1024, 1023);
        iPos = 0;
        return;
        }
    if (h == 0xFE00) { FinishBlock(); return; }                             // akhir blok
    iPos += (int)(h >> 10) + 1;
    if (iPos > 63) { FinishBlock(); return; }
    const int p = kZigzag[iPos], level = S10(h);
    int v = (iQScale == 0) ? level * 2 : (level * iQScale * (int)q[p] + 4) / 8;
    iCoef[p] = Clamp(v, -1024, 1023);
    if (iPos == 63) FinishBlock();
    }

void CMdec::FinishBlock()
    {
    Idct(iCoef, iPix[iBlk]);
    iBlk++; iPos = -1;
    const int blocks = (iDepth >= 2) ? 6 : 1;                               // monokrom: hanya satu blok Y per makroblok
    if (iBlk >= blocks) { OutputMacroblock(); iBlk = 0; }
    }

// IDCT 2D terpisah dengan matriks skala (sum >> 32 total), keluaran dijepit -128..127
void CMdec::Idct(const int* c, int* out)
    {
    long long t[64];
    for (int v = 0; v < 8; v++)
        for (int x = 0; x < 8; x++)
            { long long sum = 0; for (int u = 0; u < 8; u++) sum += (long long)c[v * 8 + u] * iScale[u * 8 + x]; t[v * 8 + x] = sum; }
    for (int y = 0; y < 8; y++)
        for (int x = 0; x < 8; x++)
            { long long sum = 0; for (int v = 0; v < 8; v++) sum += (long long)iScale[v * 8 + y] * (t[v * 8 + x] >> 8);     // >>8 di pass pertama, >>24 di pass kedua (jumlah 32)
              out[y * 8 + x] = Clamp((int)((sum + (1LL << 23)) >> 24), -128, 127); }
    }

void CMdec::OutputMacroblock()
    {
    iDbgMacroblocks++;
    if (iDepth < 2)                                                         // 4 / 8 bit monokrom: blok Y saja
        {
        const int* y = iPix[0]; const int add = iSigned ? 0 : 128;
        if (iDepth == 1) for (int i = 0; i < 64; i += 4) PushWord((r_u32)(y[i] + add) & 0xFF | ((r_u32)(y[i + 1] + add) & 0xFF) << 8 | ((r_u32)(y[i + 2] + add) & 0xFF) << 16 | ((r_u32)(y[i + 3] + add) & 0xFF) << 24);
        else for (int i = 0; i < 64; i += 8)
            { r_u32 w = 0; for (int k = 0; k < 8; k++) w |= (((r_u32)(y[i + k] + add) & 0xFF) >> 4) << (4 * k); PushWord(w); }
        return;
        }
    const int* cr = iPix[0]; const int* cb = iPix[1];
    int rgb[256][3];
    for (int py = 0; py < 16; py++)
        for (int px = 0; px < 16; px++)
            {
            const int blk = 2 + (py >> 3) * 2 + (px >> 3);                  // Y1 Y2 / Y3 Y4
            const int Y = iPix[blk][(py & 7) * 8 + (px & 7)];
            const int ci = (py >> 1) * 8 + (px >> 1), CR = cr[ci], CB = cb[ci];
            int R = Y + ((5743 * CR + 2048) >> 12);
            int G = Y - ((1408 * CB + 2925 * CR + 2048) >> 12);
            int B = Y + ((7258 * CB + 2048) >> 12);
            const int add = iSigned ? 0 : 128;
            rgb[py * 16 + px][0] = Clamp(R, -128, 127) + add; rgb[py * 16 + px][1] = Clamp(G, -128, 127) + add; rgb[py * 16 + px][2] = Clamp(B, -128, 127) + add;
            }
    if (iDepth == 3)                                                        // 15 bit: 256 piksel = 128 kata
        {
        for (int i = 0; i < 256; i += 2)
            {
            r_u32 w = 0;
            for (int k = 0; k < 2; k++)
                {
                r_u32 r = (r_u32)(rgb[i + k][0] & 0xFF) >> 3, g = (r_u32)(rgb[i + k][1] & 0xFF) >> 3, b = (r_u32)(rgb[i + k][2] & 0xFF) >> 3;
                w |= (r | (g << 5) | (b << 10) | (iBit15 ? 0x8000u : 0)) << (16 * k);
                }
            PushWord(w);
            }
        return;
        }
    // 24 bit: 256 piksel x 3 byte = 192 kata (R,G,B berurutan)
    r_u8 bytes[768]; for (int i = 0; i < 256; i++) { bytes[i * 3] = (r_u8)rgb[i][0]; bytes[i * 3 + 1] = (r_u8)rgb[i][1]; bytes[i * 3 + 2] = (r_u8)rgb[i][2]; }
    for (int i = 0; i < 768; i += 4) PushWord(bytes[i] | (bytes[i + 1] << 8) | (bytes[i + 2] << 16) | ((r_u32)bytes[i + 3] << 24));
    }

// ---------------- save / load state ----------------
void CMdec::SaveState(CStateWriter& w) const
    {
    w.Section("MDEC", this, (r_u32)sizeof(CMdec));
    w.Section("MFIF", iFifo, OutWords() > 0 ? (r_u32)(KFifo * 4) : 0u);          // isi FIFO hanya bila ada data keluaran
    }
bool CMdec::LoadState(const CStateReader& r)
    {
    if (!r.Has("MDEC", (r_u32)sizeof(CMdec))) return false;
    r_u32* keep = iFifo; r.Copy("MDEC", this, (r_u32)sizeof(CMdec)); iFifo = keep;
    r_u32 n; const r_u8* p = r.Find("MFIF", n);
    if (p && n == (r_u32)(KFifo * 4)) StateCopy(iFifo, p, n); else { iHead = iTail = 0; }
    return true;
    }
