// Teks di OpenGL ES: render ke bitmap abu-abu (EGray256) -> tekstur GL_ALPHA, di-cache
#ifndef GLTEXT_H
#define GLTEXT_H
#include <GLES/gl.h>
#include "Psx.h"
class CGlText : public CBase
    {
public:
    static CGlText* NewL();
    ~CGlText();
    void Draw(const TDesC& aStr, TInt aX, TInt aY, TBool aBold, GLfloat aR, GLfloat aG, GLfloat aB);
    void Reset();                       // buang cache (mis. setelah ganti bahasa)
private:
    struct TItem { HBufC* iKey; GLuint iTex; TInt iW; TInt iH; };
    TItem* Find(const TDesC& aKey);
    TItem* Create(const TDesC& aKey, const TDesC& aStr, TBool aBold);
    RArray<TItem> iItems;
    };
#endif
