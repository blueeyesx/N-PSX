// g++ -O2 -I../inc test_screenshot.cpp ../src/Screenshot.cpp -o test_screenshot && ./test_screenshot [direktori_keluaran]
// Menulis PNG lalu memeriksa sendiri: tanda tangan, CRC tiap chunk, Adler-32, blok stored, dan piksel hasil dekode = piksel asal.
#include <stdio.h>
#include <string.h>
#include <vector>
#include "Screenshot.h"
static int fails = 0;
#define CHECK(cond, msg) do { if (!(cond)) { printf("GAGAL: %s (baris %d)\n", msg, __LINE__); fails++; } else printf("ok    : %s\n", msg); } while (0)

struct VecSink : IByteSink { std::vector<unsigned char> d; int failAfter; VecSink() : failAfter(-1) {}
    bool Write(const r_u8* p, r_u32 n) { if (failAfter >= 0 && (int)d.size() + (int)n > failAfter) return false; d.insert(d.end(), p, p + n); return true; } };

static unsigned Crc(const unsigned char* p, size_t n) { static unsigned t[256]; static bool i = false; if (!i) { for (unsigned a = 0; a < 256; a++) { unsigned c = a; for (int k = 0; k < 8; k++) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1; t[a] = c; } i = true; }
    unsigned c = 0xFFFFFFFFu; for (size_t k = 0; k < n; k++) c = t[(c ^ p[k]) & 0xFF] ^ (c >> 8); return c ^ 0xFFFFFFFFu; }
static unsigned Rd32(const unsigned char* p) { return ((unsigned)p[0] << 24) | (p[1] << 16) | (p[2] << 8) | p[3]; }

// dekoder minimal: PNG RGB 8-bit, filter 0, zlib stored. Mengembalikan false bila ada struktur/CRC/Adler yang salah.
static bool Decode(const std::vector<unsigned char>& png, int& w, int& h, std::vector<unsigned char>& rgb, const char** why)
    {
    static const unsigned char sig[8] = { 0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A };
    if (png.size() < 8 || memcmp(&png[0], sig, 8)) { *why = "tanda tangan"; return false; }
    size_t pos = 8; std::vector<unsigned char> idat; bool gotEnd = false; w = h = 0;
    while (pos + 12 <= png.size())
        {
        unsigned len = Rd32(&png[pos]); if (pos + 12 + len > png.size()) { *why = "chunk terpotong"; return false; }
        const unsigned char* type = &png[pos + 4]; const unsigned char* data = &png[pos + 8];
        if (Crc(type, 4 + len) != Rd32(data + len)) { *why = "CRC chunk salah"; return false; }
        if (!memcmp(type, "IHDR", 4)) { w = (int)Rd32(data); h = (int)Rd32(data + 4); if (data[8] != 8 || data[9] != 2) { *why = "IHDR"; return false; } }
        else if (!memcmp(type, "IDAT", 4)) idat.insert(idat.end(), data, data + len);
        else if (!memcmp(type, "IEND", 4)) gotEnd = true;
        pos += 12 + len;
        }
    if (!gotEnd) { *why = "tanpa IEND"; return false; }
    if (idat.size() < 6 || idat[0] != 0x78) { *why = "header zlib"; return false; }
    std::vector<unsigned char> raw; size_t p = 2;
    for (;;)
        {
        if (p + 5 > idat.size()) { *why = "blok stored terpotong"; return false; }
        unsigned char hdr = idat[p]; unsigned len = idat[p + 1] | (idat[p + 2] << 8), nlen = idat[p + 3] | (idat[p + 4] << 8);
        if ((hdr & 6) != 0) { *why = "bukan blok stored"; return false; } if ((len ^ 0xFFFF) != nlen) { *why = "NLEN salah"; return false; }
        if (p + 5 + len + 4 > idat.size() + 0) { if (p + 5 + len > idat.size()) { *why = "data blok terpotong"; return false; } }
        raw.insert(raw.end(), idat.begin() + p + 5, idat.begin() + p + 5 + len); p += 5 + len;
        if (hdr & 1) break;
        }
    unsigned a = 1, b = 0; for (size_t i = 0; i < raw.size(); i++) { a = (a + raw[i]) % 65521; b = (b + a) % 65521; }
    if (p + 4 != idat.size() || Rd32(&idat[p]) != ((b << 16) | a)) { *why = "Adler-32 salah"; return false; }
    if (raw.size() != (size_t)h * (1 + 3 * (size_t)w)) { *why = "ukuran data mentah"; return false; }
    rgb.clear(); for (int y = 0; y < h; y++) { if (raw[(size_t)y * (1 + 3 * w)] != 0) { *why = "filter bukan 0"; return false; } rgb.insert(rgb.end(), raw.begin() + (size_t)y * (1 + 3 * w) + 1, raw.begin() + (size_t)(y + 1) * (1 + 3 * w)); }
    return true;
    }

static void Expect(unsigned v, unsigned char* o) { unsigned r = (v >> 11) & 31, g = (v >> 5) & 63, b = v & 31; o[0] = (unsigned char)((r << 3) | (r >> 2)); o[1] = (unsigned char)((g << 2) | (g >> 4)); o[2] = (unsigned char)((b << 3) | (b >> 2)); }

int main(int argc, char** argv)
    {
    static unsigned rng = 5; struct S { int w, h, stride; const char* nama; } cases[] = { { 1, 1, 1, "1x1" }, { 7, 3, 10, "7x3 (stride > lebar)" }, { 320, 240, 1024, "320x240 (stride VRAM)" }, { 640, 480, 1024, "640x480" }, { 256, 240, 1024, "256x240" } };
    for (int c = 0; c < 5; c++)
        {
        const S& s = cases[c]; std::vector<unsigned short> img((size_t)s.stride * s.h);
        for (size_t i = 0; i < img.size(); i++) { rng = rng * 1664525u + 1013904223u; img[i] = (unsigned short)((rng >> 8) & 0xFFFF); }
        if (c == 3) for (int y = 0; y < s.h; y++) for (int x = 0; x < s.w; x++) img[(size_t)y * s.stride + x] = (unsigned short)(((x * 31 / s.w) << 11) | ((y * 63 / s.h) << 5) | ((x + y) & 31));   // gradasi
        VecSink sink; bool ok = WritePngRgb565(sink, &img[0], s.w, s.h, s.stride);
        int w, h; std::vector<unsigned char> rgb; const char* why = "";
        bool dec = ok && Decode(sink.d, w, h, rgb, &why);
        char msg[160]; snprintf(msg, sizeof(msg), "PNG %s: struktur, CRC, Adler-32 valid (%zu byte)", s.nama, sink.d.size()); CHECK(dec, msg); if (!dec) printf("      alasan: %s\n", why);
        bool same = dec && w == s.w && h == s.h; if (same) for (int y = 0; y < h && same; y++) for (int x = 0; x < w; x++) { unsigned char e[3]; Expect(img[(size_t)y * s.stride + x], e); if (memcmp(e, &rgb[((size_t)y * w + x) * 3], 3)) { same = false; break; } }
        snprintf(msg, sizeof(msg), "PNG %s: piksel hasil dekode = piksel asal (konversi 565 -> 888)", s.nama); CHECK(same, msg);
        if (argc > 1) { char path[256]; snprintf(path, sizeof(path), "%s/shot_%d.png", argv[1], c); FILE* f = fopen(path, "wb"); if (f) { fwrite(&sink.d[0], 1, sink.d.size(), f); fclose(f); } }
        }
    { std::vector<unsigned short> img(320 * 240, 0x1234); VecSink sink; sink.failAfter = 5000; CHECK(!WritePngRgb565(sink, &img[0], 320, 240, 320), "kegagalan tulis (disk penuh) dilaporkan sebagai false"); }
    { std::vector<unsigned short> img(4, 0); VecSink sink; CHECK(!WritePngRgb565(sink, &img[0], 0, 2, 2) && !WritePngRgb565(sink, &img[0], 2000, 1, 2000), "ukuran tidak valid ditolak"); }
    printf("\n%s (%d gagal)\n", fails ? "ADA YANG GAGAL" : "SEMUA UJI LULUS", fails);
    return fails ? 1 : 0;
    }
