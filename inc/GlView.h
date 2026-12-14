#ifndef GLVIEW_H
#define GLVIEW_H
#include <coecntrl.h>
#include <GLES/egl.h>
#include <GLES/gl.h>
#include "Psx.h"
#include "Library.h"
#include "GlText.h"
#include "InputMap.h"
class CPsxAppUi;

enum TScreen { EScrMenu, EScrLibrary, EScrGame, EScrKeyMap };

// Layar penuh: menu, pustaka game (daftar/grid + cover + info), dan tampilan game via OpenGL ES 1.1
class CGlView : public CCoeControl, public MPsxVideoSink
    {
public:
    static CGlView* NewL(const TRect& aRect, CPsxAppUi& aUi);
    ~CGlView();
    void SetOrientation(TOrientMode aEff);
    TSize LogicalSize() const;
    void SetWallpaper(TInt aIndex);                 // ganti wallpaper dari folder wallpapers
    void ReloadStorage();                           // setelah drive/folder berubah
    void CycleViewMode();
    void ReleaseKeys();
    void ReloadLanguage() { if (iText) iText->Reset(); }       // buang cache glyph setelah ganti bahasa
    void ForcePresent() { if (iCore) iCore->ForcePresent(); }   // gambar ulang layar game pada langkah berikutnya (kembali dari background, dst.)
    void DoScreenshot();                            // simpan layar game sebagai PNG + tampilkan pesan                             // lepas semua tombol yang tertahan (mis. aplikasi kehilangan fokus)                           // daftar -> 2x2 -> 2x3 -> 3x3 -> 3x4
    void PresentFrame(const TUint16* aRgb565, TInt aTexW, TInt aTexH, TInt aDispW, TInt aDispH, TInt aX, TInt aY, TInt aWidth, TInt aHeight);
    TKeyResponse OfferKeyEventL(const TKeyEvent& aKey, TEventCode aType);
private:
    CGlView(CPsxAppUi& aUi);
    void ConstructL(const TRect& aRect);
    void InitEgl();
    void DoneEgl();
    void DrawScene();
    void DrawMenu();
    void DrawLibrary();
    void DrawGame();
    void DrawKeyMap();
    void DrawToast();
    void ShowToast(const TDesC& aText);
    TKeyResponse KeyMapKey(const TKeyEvent& aKey, TEventCode aType);
    void DrawCover(TGameEntry& aG, TInt aX, TInt aY, TInt aW, TInt aH, TBool aSel);
    void LoadCover(TGameEntry& aG);
    void FreeCover(TGameEntry& aG);
    void SetupTex(GLuint aTex);
    void UploadTexture565(GLuint aTex, const TUint16* aData, TInt aW, TInt aH);
    TInt LibCols();
    void StartSelectedGame();
    static TInt Tick(TAny* aThis);
    void Draw(const TRect&) const {}

    CPsxAppUi& iUi;
    EGLDisplay iDisp; EGLSurface iSurf; EGLContext iCtx;
    GLuint iTexWall, iTexGame;
    CIdle* iTimer;
    TOrientMode iEff;
    TBool iGlPortraitFallback;
    TScreen iScreen;
    TBool iBusy, iPresented;               // cegah masuk ulang saat decode gambar (scheduler bersarang)
    TInt iSel;                 // item menu terpilih
    GLfloat iScroll;           // offset UV wallpaper (gerak)
    CPsxCore* iCore;
    CGameLibrary* iLib;
    CGlText* iText;
    TInt iSlot;
    CInputMap iKeys;
    TInt iMapSel; TBool iMapWait;
    TBuf<80> iToast; TInt iToastTicks;              // pesan singkat di bawah layar
    TInt iTexW, iTexH, iDispW, iDispH;             // ukuran tekstur layar game & area tampil
    TInt iGameTexW, iGameTexH;                     // ukuran tekstur game yang sudah dialokasikan di GL (0 = belum); selanjutnya hanya sub-gambar yang diunggah
    TScreen iPrevScreen;                           // layar pada langkah sebelumnya (deteksi masuk ke layar game)
    };
#endif
