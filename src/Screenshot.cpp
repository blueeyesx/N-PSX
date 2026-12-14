#include "Screenshot.h"

static r_u32 gCrcTab[256]; static bool gCrcInit = false;
static void InitCrc()
    {
    if (gCrcInit) return;
    for (r_u32 n = 0; n < 256; n++) { r_u32 c = n; for (int k = 0; k < 8; k++) c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1); gCrcTab[n] = c; }
    gCrcInit = true;
    }

struct TCrcSink
    {
    IByteSink& s; r_u32 crc; bool ok;
    explicit TCrcSink(IByteSink& aS) : s(aS), crc(0xFFFFFFFFu), ok(true) {}
    void Crc(const r_u8* d, r_u32 n) { for (r_u32 i = 0; i < n; i++) crc = gCrcTab[(crc ^ d[i]) & 0xFF] ^ (crc >> 8); }     // hanya memperbarui CRC (tipe chunk sudah ditulis)
    void Put(const r_u8* d, r_u32 n) { if (!ok) return; for (r_u32 i = 0; i < n; i++) crc = gCrcTab[(crc ^ d[i]) & 0xFF] ^ (crc >> 8); ok = s.Write(d, n); }
    r_u32 Final() const { return crc ^ 0xFFFFFFFFu; }
    };

static void Be32(r_u8* p, r_u32 v) { p[0] = (r_u8)(v >> 24); p[1] = (r_u8)(v >> 16); p[2] = (r_u8)(v >> 8); p[3] = (r_u8)v; }

// satu chunk kecil (IHDR / IEND) dengan CRC
static bool Chunk(IByteSink& s, const char* type, const r_u8* data, r_u32 len)
    {
    r_u8 hdr[8]; Be32(hdr, len); for (int i = 0; i < 4; i++) hdr[4 + i] = (r_u8)type[i];
    if (!s.Write(hdr, 8)) return false;
    TCrcSink c(s); c.Crc((const r_u8*)type, 4); if (len) c.Put(data, len);
    r_u8 tail[4]; Be32(tail, c.Final()); return c.ok && s.Write(tail, 4);
    }

bool WritePngRgb565(IByteSink& sink, const r_u16* px, int w, int h, int stride)
    {
    if (w <= 0 || h <= 0) return false;
    InitCrc();
    static const r_u8 sig[8] = { 0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A };
    if (!sink.Write(sig, 8)) return false;
    r_u8 ihdr[13]; Be32(ihdr, (r_u32)w); Be32(ihdr + 4, (r_u32)h); ihdr[8] = 8; ihdr[9] = 2; ihdr[10] = 0; ihdr[11] = 0; ihdr[12] = 0;   // 8 bit, RGB
    if (!Chunk(sink, "IHDR", ihdr, 13)) return false;

    const r_u32 rowBytes = 1u + 3u * (r_u32)w, raw = rowBytes * (r_u32)h;
    const r_u32 kBlock = 65535u, blocks = (raw + kBlock - 1) / kBlock;
    const r_u32 idatLen = 2u + raw + 5u * blocks + 4u;
    r_u8* blk = new r_u8[kBlock + 5];
    if (!blk) return false;

    r_u8 hdr[8]; Be32(hdr, idatLen); hdr[4] = 'I'; hdr[5] = 'D'; hdr[6] = 'A'; hdr[7] = 'T';
    bool ok = sink.Write(hdr, 8);
    TCrcSink c(sink); c.Crc((const r_u8*)"IDAT", 4);
    const r_u8 zh[2] = { 0x78, 0x01 }; c.Put(zh, 2);                                  // header zlib (tanpa kompresi)
    r_u32 adA = 1, adB = 0, remaining = raw, fill = 0, row = 0, col = 0;               // fill = byte terisi di blok aktif
    // proses aliran byte mentah baris demi baris
    r_u8 line[1 + 3 * 1024];                                                           // lebar maksimum 1024 piksel (VRAM)
    if (w > 1024) { delete[] blk; return false; }
    for (row = 0; row < (r_u32)h && c.ok; row++)
        {
        line[0] = 0;                                                                   // filter "None"
        const r_u16* src = px + row * (r_u32)stride;
        for (col = 0; col < (r_u32)w; col++)
            {
            r_u32 v = src[col];
            r_u32 r = (v >> 11) & 31, g = (v >> 5) & 63, b = v & 31;
            line[1 + col * 3] = (r_u8)((r << 3) | (r >> 2)); line[2 + col * 3] = (r_u8)((g << 2) | (g >> 4)); line[3 + col * 3] = (r_u8)((b << 3) | (b >> 2));
            }
        for (r_u32 i = 0; i < rowBytes; i++)
            {
            const r_u8 byte = line[i];
            if (fill == 0)                                                             // awal blok: tulis header stored di depan buffer
                {
                r_u32 len = remaining < kBlock ? remaining : kBlock;
                blk[0] = (remaining <= kBlock) ? 1 : 0;                                // BFINAL, BTYPE = 00
                blk[1] = (r_u8)len; blk[2] = (r_u8)(len >> 8); blk[3] = (r_u8)~len; blk[4] = (r_u8)(~len >> 8);
                }
            blk[5 + fill] = byte; fill++; remaining--;
            adA = (adA + byte) % 65521u; adB = (adB + adA) % 65521u;
            if (fill == ((blk[1] | (r_u32)(blk[2] << 8)))) { c.Put(blk, 5 + fill); fill = 0; if (!c.ok) break; }
            }
        }
    r_u8 ad[4]; Be32(ad, (adB << 16) | adA); if (c.ok) c.Put(ad, 4);
    delete[] blk;
    ok = ok && c.ok;
    if (ok) { r_u8 tail[4]; Be32(tail, c.Final()); ok = sink.Write(tail, 4); }
    if (!ok) return false;
    return Chunk(sink, "IEND", 0, 0);
    }
