#include "Gte.h"

static inline r_s32 S16(r_u32 v) { return (r_s32)(r_s16)(v & 0xFFFF); }
static inline r_s64 Wrap44(r_s64 v) { return (r_s64)((r_u64)v << 20) >> 20; }
static inline int Clz32(r_u32 v) { int n = 0; if (!v) return 32; while (!(v & 0x80000000u)) { v <<= 1; n++; } return n; }

CGte::CGte(r_u32* aD, r_u32* aC) : d(aD), c(aC)
    {
    for (int i = 0; i <= 0x100; i++)                         // tabel UNR: max(0, (0x40000/(i+0x100)+1)/2 - 0x101)
        { int v = (0x40000 / (i + 0x100) + 1) / 2 - 0x101; iUnr[i] = (r_u8)(v < 0 ? 0 : v); }
    }

// ---------------- akses register ----------------
r_u32 CGte::ReadData(int n)
    {
    switch (n)
        {
        case 1: case 3: case 5: case 8: case 9: case 10: case 11: return (r_u32)S16(d[n]);   // VZn, IR0..IR3 (s16)
        case 7: case 16: case 17: case 18: case 19: return d[n] & 0xFFFF;                        // OTZ, SZ0..3 (u16)
        case 15: return d[14];                                                                  // SXYP membaca SXY2
        case 28: case 29:                                                                       // IRGB/ORGB
            {
            r_u32 r = 0;
            for (int i = 0; i < 3; i++) { r_s32 v = S16(d[9 + i]) >> 7; if (v < 0) v = 0; if (v > 0x1F) v = 0x1F; r |= (r_u32)v << (5 * i); }
            return r;
            }
        case 31: { r_u32 v = d[30]; return (r_u32)Clz32((r_s32)v < 0 ? ~v : v); }               // LZCR
        default: return d[n];
        }
    }

void CGte::WriteData(int n, r_u32 v)
    {
    switch (n)
        {
        case 1: case 3: case 5: case 8: case 9: case 10: case 11: d[n] = (r_u32)S16(v); break;
        case 7: case 16: case 17: case 18: case 19: d[n] = v & 0xFFFF; break;
        case 15: d[12] = d[13]; d[13] = d[14]; d[14] = v; break;                                // SXYP: dorong FIFO
        case 28:                                                                                // IRGB -> IR1..3
            d[9] = (r_u32)((v & 0x1F) << 7); d[10] = (r_u32)(((v >> 5) & 0x1F) << 7); d[11] = (r_u32)(((v >> 10) & 0x1F) << 7); d[28] = v & 0x7FFF; break;
        case 29: case 31: break;                                                                // ORGB, LZCR: baca-saja
        default: d[n] = v; break;
        }
    }

r_u32 CGte::ReadCtrl(int n)
    {
    switch (n)
        {
        case 4: case 12: case 20: case 26: case 27: case 29: case 30: return (r_u32)S16(c[n]);  // 16-bit bertanda (H juga, sesuai bug perangkat keras)
        default: return c[n];
        }
    }

void CGte::WriteCtrl(int n, r_u32 v)
    {
    switch (n)
        {
        case 4: case 12: case 20: case 26: case 27: case 29: case 30: c[n] = (r_u32)S16(v); break;
        case 31: c[n] = v & 0x7FFFF000u; if (c[n] & 0x7F87E000u) c[n] |= 0x80000000u; break;
        default: c[n] = v; break;
        }
    }

// ---------------- utilitas aritmetika ----------------
r_s64 CGte::A(int n, r_s64 v)
    {
    if (v > 0x7FFFFFFFFFFLL) c[31] |= (1u << (31 - n));
    else if (v < -0x80000000000LL) c[31] |= (1u << (28 - n));
    return Wrap44(v);
    }

r_s64 CGte::A0(r_s64 v)
    {
    if (v > 0x7FFFFFFFLL) c[31] |= (1u << 16);
    else if (v < -0x80000000LL) c[31] |= (1u << 15);
    return v;
    }

r_s32 CGte::SatIr(int n, r_s32 v, bool lm)
    {
    const r_s32 lo = lm ? 0 : -0x8000;
    if (v > 0x7FFF) { c[31] |= (1u << (25 - n)); return 0x7FFF; }
    if (v < lo)     { c[31] |= (1u << (25 - n)); return lo; }
    return v;
    }

void CGte::SetMac(int n, r_s64 acc, int sh) { d[24 + n] = (r_u32)(r_s32)(acc >> sh); }
void CGte::SetIrFromMac(int n, bool lm) { d[8 + n] = (r_u32)SatIr(n, (r_s32)d[24 + n], lm); }

// Matriks: 0 = rotasi, 1 = cahaya, 2 = warna cahaya, 3 = matriks "sampah" (bug perangkat keras)
void CGte::GetMatrix(int sel, TMat& m)
    {
    if (sel == 3)
        {
        r_s32 r = (r_s32)((d[6] & 0xFF) << 4);
        m[0][0] = -r; m[0][1] = r; m[0][2] = S16(d[8]);
        m[1][0] = m[1][1] = m[1][2] = S16(c[1]);
        m[2][0] = m[2][1] = m[2][2] = S16(c[2]);
        return;
        }
    const int b = (sel == 0) ? 0 : (sel == 1 ? 8 : 16);
    m[0][0] = S16(c[b]);       m[0][1] = S16(c[b] >> 16);
    m[0][2] = S16(c[b + 1]);   m[1][0] = S16(c[b + 1] >> 16);
    m[1][1] = S16(c[b + 2]);   m[1][2] = S16(c[b + 2] >> 16);
    m[2][0] = S16(c[b + 3]);   m[2][1] = S16(c[b + 3] >> 16);
    m[2][2] = S16(c[b + 4]);
    }

void CGte::GetVector(int sel, r_s32* v)
    {
    if (sel == 3) { v[0] = S16(d[9]); v[1] = S16(d[10]); v[2] = S16(d[11]); return; }
    v[0] = S16(d[sel * 2]); v[1] = S16(d[sel * 2] >> 16); v[2] = S16(d[sel * 2 + 1]);
    }

void CGte::GetTrans(int sel, r_s32* t)
    {
    if (sel == 3) { t[0] = t[1] = t[2] = 0; return; }
    const int b = (sel == 0) ? 5 : (sel == 1 ? 13 : 21);
    t[0] = (r_s32)c[b]; t[1] = (r_s32)c[b + 1]; t[2] = (r_s32)c[b + 2];
    }

// MAC = (T<<12 + M*V) >> (sf*12); IR = clamp(MAC). aFarBug: perilaku aneh MVMVA dengan far color.
void CGte::MulMatVec(const TMat& m, const r_s32* v, const r_s32* t, bool farBug, int sf, bool lm)
    {
    const int sh = sf * 12;
    r_s64 acc[3];
    for (int i = 0; i < 3; i++)
        {
        r_s64 a = (r_s64)t[i] << 12;
        if (farBug)
            {
            r_s64 tmp = A(i + 1, a + (r_s64)m[i][0] * v[0]);             // hanya untuk flag
            SatIr(i + 1, (r_s32)(tmp >> sh), false);
            a = A(i + 1, (r_s64)m[i][1] * v[1]);
            a = A(i + 1, a + (r_s64)m[i][2] * v[2]);
            }
        else
            {
            a = A(i + 1, a + (r_s64)m[i][0] * v[0]);
            a = A(i + 1, a + (r_s64)m[i][1] * v[1]);
            a = A(i + 1, a + (r_s64)m[i][2] * v[2]);
            }
        acc[i] = a;
        }
    for (int i = 0; i < 3; i++) SetMac(i + 1, acc[i], sh);
    for (int i = 0; i < 3; i++) SetIrFromMac(i + 1, lm);
    }

void CGte::PushColor()
    {
    d[20] = d[21]; d[21] = d[22];
    r_u32 out = d[6] & 0xFF000000u;
    for (int i = 0; i < 3; i++)
        {
        r_s32 v = (r_s32)d[25 + i] >> 4;
        if (v < 0)   { v = 0;   c[31] |= (1u << (21 - i)); }
        if (v > 255) { v = 255; c[31] |= (1u << (21 - i)); }
        out |= (r_u32)v << (8 * i);
        }
    d[22] = out;
    }

void CGte::PushSz(r_u32 z) { d[16] = d[17]; d[17] = d[18]; d[18] = d[19]; d[19] = z; }
void CGte::PushSxy(r_s32 x, r_s32 y) { d[12] = d[13]; d[13] = d[14]; d[14] = ((r_u32)y << 16) | ((r_u32)x & 0xFFFF); }

// Pembagian hasil perkiraan Newton-Raphson seperti perangkat keras: ~ (H*20000h/SZ3 + 1)/2, maks 1FFFFh
r_u32 CGte::Divide(r_u32 h, r_u32 z)
    {
    if (z * 2 <= h) { c[31] |= (1u << 17); return 0x1FFFF; }
    int s = Clz32(z & 0xFFFF) - 16; if (s < 0) s = 0;
    r_u64 n = (r_u64)h << s; r_u64 dv = (r_u64)z << s;
    r_s64 u = (r_s64)iUnr[(dv - 0x7FC0) >> 7] + 0x101;
    dv = (r_u64)((0x2000080 - (r_s64)dv * u) >> 8);
    dv = (r_u64)((0x0000080 + (r_s64)dv * u) >> 8);
    r_u64 r = ((n * dv) + 0x8000) >> 16;
    return r > 0x1FFFF ? 0x1FFFF : (r_u32)r;
    }

// ---------------- perintah ----------------
void CGte::Rtps(int vi, int sf, bool lm)
    {
    TMat m; r_s32 t[3]; GetMatrix(0, m); GetTrans(0, t);
    RtpsPrepared(vi, sf, lm, m, t);
    }

void CGte::RtpsPrepared(int vi, int sf, bool lm, const TMat& m, const r_s32* t)
    {
    r_s32 v[3]; GetVector(vi, v);
    const int sh = sf * 12;
    r_s64 acc[3];
    for (int i = 0; i < 3; i++)
        {
        r_s64 a = (r_s64)t[i] << 12;
        a = A(i + 1, a + (r_s64)m[i][0] * v[0]); a = A(i + 1, a + (r_s64)m[i][1] * v[1]); a = A(i + 1, a + (r_s64)m[i][2] * v[2]);
        acc[i] = a;
        }
    for (int i = 0; i < 3; i++) SetMac(i + 1, acc[i], sh);
    d[9] = (r_u32)SatIr(1, (r_s32)d[25], lm); d[10] = (r_u32)SatIr(2, (r_s32)d[26], lm);
    SatIr(3, (r_s32)(acc[2] >> 12), false);                               // flag IR3 berdasarkan nilai >>12 (keanehan perangkat keras)
    { r_s32 lo = lm ? 0 : -0x8000, z = (r_s32)d[27]; d[11] = (r_u32)(z > 0x7FFF ? 0x7FFF : (z < lo ? lo : z)); }
    r_s32 sz = (r_s32)(acc[2] >> 12);
    if (sz < 0) { sz = 0; c[31] |= (1u << 18); } else if (sz > 0xFFFF) { sz = 0xFFFF; c[31] |= (1u << 18); }
    PushSz((r_u32)sz);

    r_u32 q = Divide(c[26] & 0xFFFF, (r_u32)sz);
    r_s64 x = A0((r_s64)q * S16(d[9])  + (r_s32)c[24]);
    r_s64 y = A0((r_s64)q * S16(d[10]) + (r_s32)c[25]);
    r_s32 sx = (r_s32)(x >> 16), sy = (r_s32)(y >> 16);
    if (sx < -0x400) { sx = -0x400; c[31] |= (1u << 14); } else if (sx > 0x3FF) { sx = 0x3FF; c[31] |= (1u << 14); }
    if (sy < -0x400) { sy = -0x400; c[31] |= (1u << 13); } else if (sy > 0x3FF) { sy = 0x3FF; c[31] |= (1u << 13); }
    PushSxy(sx, sy);
    r_s64 dq = A0((r_s64)q * S16(c[27]) + (r_s32)c[28]);
    d[24] = (r_u32)(r_s32)dq;
    r_s32 i0 = (r_s32)(dq >> 12);
    if (i0 < 0) { i0 = 0; c[31] |= (1u << 12); } else if (i0 > 0x1000) { i0 = 0x1000; c[31] |= (1u << 12); }
    d[8] = (r_u32)i0;
    }

// Interpolasi ke far color: MAC = ((FC<<12 - T) >> sh) * IR0 + T, lalu >> sh; IR dari MAC; dorong FIFO warna
void CGte::Interp(r_s64 t1, r_s64 t2, r_s64 t3, int sf, bool lm)
    {
    const int sh = sf * 12; r_s64 t[3] = { t1, t2, t3 }; r_s64 acc[3];
    for (int i = 0; i < 3; i++)
        {
        r_s64 diff = A(i + 1, ((r_s64)(r_s32)c[21 + i] << 12) - t[i]);
        r_s32 irt = SatIr(i + 1, (r_s32)(diff >> sh), false);
        acc[i] = A(i + 1, (r_s64)irt * S16(d[8]) + t[i]);
        }
    for (int i = 0; i < 3; i++) SetMac(i + 1, acc[i], sh);
    for (int i = 0; i < 3; i++) SetIrFromMac(i + 1, lm);
    PushColor();
    }

void CGte::LightStep1(int vi, int sf, bool lm)
    {
    TMat m; GetMatrix(1, m); r_s32 v[3], t[3] = { 0, 0, 0 }; GetVector(vi, v);
    MulMatVec(m, v, t, false, sf, lm);
    }
void CGte::LightStep2(int sf, bool lm)
    {
    TMat m; GetMatrix(2, m); r_s32 v[3], t[3]; GetVector(3, v); GetTrans(1, t);
    MulMatVec(m, v, t, false, sf, lm);
    }

void CGte::ColorMul(int sf, bool lm)
    {
    const int sh = sf * 12; r_s64 acc[3];
    for (int i = 0; i < 3; i++) acc[i] = A(i + 1, ((r_s64)((d[6] >> (8 * i)) & 0xFF) * S16(d[9 + i])) << 4);
    for (int i = 0; i < 3; i++) SetMac(i + 1, acc[i], sh);
    for (int i = 0; i < 3; i++) SetIrFromMac(i + 1, lm);
    PushColor();
    }
void CGte::ColorDepth(int sf, bool lm)
    {
    r_s64 t[3];
    for (int i = 0; i < 3; i++) t[i] = A(i + 1, ((r_s64)((d[6] >> (8 * i)) & 0xFF) * S16(d[9 + i])) << 4);
    Interp(t[0], t[1], t[2], sf, lm);
    }

void CGte::Execute(r_u32 cmd)
    {
    c[31] = 0;
    const int sf = (cmd >> 19) & 1, mx = (cmd >> 17) & 3, vv = (cmd >> 15) & 3, cv = (cmd >> 13) & 3;
    const bool lm = ((cmd >> 10) & 1) != 0; const int sh = sf * 12;
    switch (cmd & 0x3F)
        {
        case 0x01: Rtps(0, sf, lm); break;                                          // RTPS
        case 0x30:                                                                   // RTPT
            { TMat m; r_s32 t[3]; GetMatrix(0, m); GetTrans(0, t); RtpsPrepared(0, sf, lm, m, t); RtpsPrepared(1, sf, lm, m, t); RtpsPrepared(2, sf, lm, m, t); } break;
        case 0x06:                                                                   // NCLIP
            {
            r_s32 x0 = S16(d[12]), y0 = S16(d[12] >> 16), x1 = S16(d[13]), y1 = S16(d[13] >> 16), x2 = S16(d[14]), y2 = S16(d[14] >> 16);
            r_s64 v = (r_s64)x0 * y1 + (r_s64)x1 * y2 + (r_s64)x2 * y0 - (r_s64)x0 * y2 - (r_s64)x1 * y0 - (r_s64)x2 * y1;
            d[24] = (r_u32)(r_s32)A0(v);
            } break;
        case 0x0C:                                                                   // OP (hasil silang)
            {
            r_s32 d1 = S16(c[0]), d2 = S16(c[2]), d3 = S16(c[4]); r_s32 i1 = S16(d[9]), i2 = S16(d[10]), i3 = S16(d[11]);
            r_s64 a1 = A(1, (r_s64)i3 * d2 - (r_s64)i2 * d3), a2 = A(2, (r_s64)i1 * d3 - (r_s64)i3 * d1), a3 = A(3, (r_s64)i2 * d1 - (r_s64)i1 * d2);
            SetMac(1, a1, sh); SetMac(2, a2, sh); SetMac(3, a3, sh);
            SetIrFromMac(1, lm); SetIrFromMac(2, lm); SetIrFromMac(3, lm);
            } break;
        case 0x12:                                                                   // MVMVA
            { TMat m; r_s32 v[3], t[3]; GetMatrix(mx, m); GetVector(vv, v); GetTrans(cv, t); MulMatVec(m, v, t, cv == 2, sf, lm); } break;
        case 0x10:                                                                   // DPCS
            { r_s64 t[3]; for (int i = 0; i < 3; i++) t[i] = (r_s64)((d[6] >> (8 * i)) & 0xFF) << 16; Interp(t[0], t[1], t[2], sf, lm); } break;
        case 0x2A:                                                                   // DPCT (3x, warna dari RGB0)
            for (int k = 0; k < 3; k++)
                { r_s64 t[3]; for (int i = 0; i < 3; i++) t[i] = (r_s64)((d[20] >> (8 * i)) & 0xFF) << 16; Interp(t[0], t[1], t[2], sf, lm); }
            break;
        case 0x11: Interp((r_s64)S16(d[9]) << 12, (r_s64)S16(d[10]) << 12, (r_s64)S16(d[11]) << 12, sf, lm); break;   // INTPL
        case 0x29: ColorDepth(sf, lm); break;                                        // DCPL
        case 0x1E: LightStep1(0, sf, lm); LightStep2(sf, lm); PushColor(); break;    // NCS
        case 0x20: for (int k = 0; k < 3; k++) { LightStep1(k, sf, lm); LightStep2(sf, lm); PushColor(); } break;   // NCT
        case 0x1B: LightStep1(0, sf, lm); LightStep2(sf, lm); ColorMul(sf, lm); break;                              // NCCS
        case 0x3F: for (int k = 0; k < 3; k++) { LightStep1(k, sf, lm); LightStep2(sf, lm); ColorMul(sf, lm); } break;   // NCCT
        case 0x13: LightStep1(0, sf, lm); LightStep2(sf, lm); ColorDepth(sf, lm); break;                            // NCDS
        case 0x16: for (int k = 0; k < 3; k++) { LightStep1(k, sf, lm); LightStep2(sf, lm); ColorDepth(sf, lm); } break;  // NCDT
        case 0x1C: LightStep2(sf, lm); ColorMul(sf, lm); break;                      // CC
        case 0x14: LightStep2(sf, lm); ColorDepth(sf, lm); break;                    // CDP
        case 0x28:                                                                   // SQR
            { r_s64 a[3]; for (int i = 0; i < 3; i++) a[i] = A(i + 1, (r_s64)S16(d[9 + i]) * S16(d[9 + i]));
              { for (int i = 0; i < 3; i++) SetMac(i + 1, a[i], sh); for (int i = 0; i < 3; i++) SetIrFromMac(i + 1, lm); } } break;
        case 0x2D: case 0x2E:                                                        // AVSZ3 / AVSZ4
            {
            const r_s64 z0 = d[16] & 0xFFFF, z1 = d[17] & 0xFFFF, z2 = d[18] & 0xFFFF, z3 = d[19] & 0xFFFF;
            r_s64 s = ((cmd & 0x3F) == 0x2D) ? (r_s64)S16(c[29]) * (z1 + z2 + z3) : (r_s64)S16(c[30]) * (z0 + z1 + z2 + z3);
            d[24] = (r_u32)(r_s32)A0(s);
            r_s32 o = (r_s32)(s >> 12);
            if (o < 0) { o = 0; c[31] |= (1u << 18); } else if (o > 0xFFFF) { o = 0xFFFF; c[31] |= (1u << 18); }
            d[7] = (r_u32)o;
            } break;
        case 0x3D:                                                                   // GPF
            { r_s64 a[3]; for (int i = 0; i < 3; i++) a[i] = A(i + 1, (r_s64)S16(d[9 + i]) * S16(d[8]));
              { for (int i = 0; i < 3; i++) SetMac(i + 1, a[i], sh); for (int i = 0; i < 3; i++) SetIrFromMac(i + 1, lm); } PushColor(); } break;
        case 0x3E:                                                                   // GPL
            { r_s64 a[3]; for (int i = 0; i < 3; i++) a[i] = A(i + 1, ((r_s64)(r_s32)d[25 + i] << sh) + (r_s64)S16(d[9 + i]) * S16(d[8]));
              { for (int i = 0; i < 3; i++) SetMac(i + 1, a[i], sh); for (int i = 0; i < 3; i++) SetIrFromMac(i + 1, lm); } PushColor(); } break;
        default: break;
        }
    if (c[31] & 0x7F87E000u) c[31] |= 0x80000000u;
    }
