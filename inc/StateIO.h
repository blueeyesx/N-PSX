// Wadah state bersekat untuk save/load state. Tiap bagian: tag 4 byte + panjang 4 byte (little-endian) + data.
// Penulis dengan buffer NULL hanya menghitung ukuran (dua tahap: ukur, lalu tulis).
#ifndef STATEIO_H
#define STATEIO_H
#include "R3000.h"

inline void StateCopy(void* aDst, const void* aSrc, r_u32 aLen)
    { r_u8* d = (r_u8*)aDst; const r_u8* s = (const r_u8*)aSrc; for (r_u32 i = 0; i < aLen; i++) d[i] = s[i]; }

class CStateWriter
    {
public:
    explicit CStateWriter(r_u8* aBuf) : iBuf(aBuf), iPos(0) {}
    void  Section(const char* aTag, const void* aData, r_u32 aLen)
        {
        if (iBuf)
            {
            for (int k = 0; k < 4; k++) iBuf[iPos + k] = (r_u8)aTag[k];
            for (int k = 0; k < 4; k++) iBuf[iPos + 4 + k] = (r_u8)(aLen >> (8 * k));
            StateCopy(iBuf + iPos + 8, aData, aLen);
            }
        iPos += 8 + aLen;
        }
    r_u32 Size() const { return iPos; }
private:
    r_u8* iBuf; r_u32 iPos;
    };

class CStateReader
    {
public:
    CStateReader(const r_u8* aBuf, r_u32 aLen) : iBuf(aBuf), iLen(aLen) {}
    const r_u8* Find(const char* aTag, r_u32& aLen) const        // NULL bila tak ada / terpotong
        {
        r_u32 pos = 0;
        while (pos + 8 <= iLen)
            {
            r_u32 l = iBuf[pos + 4] | ((r_u32)iBuf[pos + 5] << 8) | ((r_u32)iBuf[pos + 6] << 16) | ((r_u32)iBuf[pos + 7] << 24);
            if (pos + 8 + l > iLen) return 0;
            if (iBuf[pos] == (r_u8)aTag[0] && iBuf[pos + 1] == (r_u8)aTag[1] && iBuf[pos + 2] == (r_u8)aTag[2] && iBuf[pos + 3] == (r_u8)aTag[3]) { aLen = l; return iBuf + pos + 8; }
            pos += 8 + l;
            }
        return 0;
        }
    bool Has(const char* aTag, r_u32 aLen) const { r_u32 n; return Find(aTag, n) != 0 && n == aLen; }
    bool Copy(const char* aTag, void* aDst, r_u32 aLen) const { r_u32 n; const r_u8* p = Find(aTag, n); if (!p || n != aLen) return false; StateCopy(aDst, p, aLen); return true; }
private:
    const r_u8* iBuf; r_u32 iLen;
    };
#endif
