#include <eikenv.h>
#include <bitdev.h>
#include <bitstd.h>
#include "GlText.h"

static const TInt KTexW = 256, KTexH = 32, KMaxItems = 80;

CGlText* CGlText::NewL() { return new (ELeave) CGlText; }
CGlText::~CGlText() { Reset(); iItems.Close(); }
void CGlText::Reset()
    {
    for (TInt i = 0; i < iItems.Count(); i++) { glDeleteTextures(1, &iItems[i].iTex); delete iItems[i].iKey; }
    iItems.Reset();
    }
CGlText::TItem* CGlText::Find(const TDesC& aKey)
    {
    for (TInt i = 0; i < iItems.Count(); i++) if (*iItems[i].iKey == aKey) return &iItems[i];
    return NULL;
    }

CGlText::TItem* CGlText::Create(const TDesC& aKey, const TDesC& aStr, TBool aBold)
    {
    if (iItems.Count() >= KMaxItems) Reset();
    CFbsBitmap* bmp = new CFbsBitmap; if (!bmp) return NULL;
    CFbsBitmapDevice* dev = NULL; CFbsBitGc* gc = NULL; TItem it; it.iKey = NULL; it.iTex = 0;
    TInt err = bmp->Create(TSize(KTexW, KTexH), EGray256);
    if (!err) { TRAP(err, dev = CFbsBitmapDevice::NewL(bmp)); }
    if (!err) err = dev->CreateContext(gc);
    if (err) { delete gc; delete dev; delete bmp; return NULL; }
    CEikonEnv* env = CEikonEnv::Static();
    const CFont* font = aBold ? env->TitleFont() : env->LegendFont();
    gc->SetBrushStyle(CGraphicsContext::ESolidBrush); gc->SetBrushColor(KRgbBlack); gc->Clear();
    gc->SetPenColor(KRgbWhite); gc->UseFont(font);
    gc->DrawText(aStr, TPoint(0, font->AscentInPixels()));
    it.iW = Min(font->TextWidthInPixels(aStr), KTexW);
    it.iH = Min(font->HeightInPixels(), KTexH);
    glGenTextures(1, &it.iTex);
    glBindTexture(GL_TEXTURE_2D, it.iTex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    bmp->LockHeap();
    glTexImage2D(GL_TEXTURE_2D, 0, GL_ALPHA, KTexW, KTexH, 0, GL_ALPHA, GL_UNSIGNED_BYTE, bmp->DataAddress());
    bmp->UnlockHeap();
    delete gc; delete dev; delete bmp;
    it.iKey = aKey.Alloc();
    if (!it.iKey || iItems.Append(it) != KErrNone) { glDeleteTextures(1, &it.iTex); delete it.iKey; return NULL; }
    return &iItems[iItems.Count() - 1];
    }

void CGlText::Draw(const TDesC& aStr, TInt aX, TInt aY, TBool aBold, GLfloat aR, GLfloat aG, GLfloat aB)
    {
    if (!aStr.Length()) return;
    TBuf<80> key; key.Append(aBold ? 'B' : 'N'); key.Append(aStr.Left(Min(aStr.Length(), 78)));
    TItem* it = Find(key);
    if (!it) it = Create(key, aStr.Left(Min(aStr.Length(), 78)), aBold);
    if (!it) return;
    glEnable(GL_TEXTURE_2D); glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glBindTexture(GL_TEXTURE_2D, it->iTex);
    glColor4f(aR, aG, aB, 1.0f);
    const GLfloat x0 = aX, y0 = aY, x1 = aX + it->iW, y1 = aY + it->iH;
    const GLfloat vtx[] = { x0,y0, x1,y0, x0,y1, x1,y1 };
    const GLfloat u = (GLfloat)it->iW / KTexW, v = (GLfloat)it->iH / KTexH;
    const GLfloat uv[]  = { 0,0, u,0, 0,v, u,v };
    glEnableClientState(GL_VERTEX_ARRAY); glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glVertexPointer(2, GL_FLOAT, 0, vtx); glTexCoordPointer(2, GL_FLOAT, 0, uv);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glDisable(GL_BLEND); glColor4f(1, 1, 1, 1);
    }
