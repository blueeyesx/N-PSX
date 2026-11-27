// Penulis PNG untuk screenshot. C++ murni, tanpa pustaka: deflate "stored" (tanpa kompresi), RGB 8-bit, ditulis bertahap ke IByteSink
// (di Symbian dibungkus RFile) sehingga tidak perlu buffer sebesar gambar (hanya 64 KB).
#ifndef SCREENSHOT_H
#define SCREENSHOT_H
#include "R3000.h"

class IByteSink
    {
public:
    virtual ~IByteSink() {}
    virtual bool Write(const r_u8* aData, r_u32 aLen) = 0;     // false = gagal (disk penuh, dsb.)
    };

// aPixels: bingkai RGB565 (stride dalam piksel). Mengembalikan false bila penulisan gagal atau memori tidak cukup.
bool WritePngRgb565(IByteSink& aSink, const r_u16* aPixels, int aW, int aH, int aStride);
#endif
