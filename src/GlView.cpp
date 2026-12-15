#include <eikenv.h>
#include <e32keys.h>
#include "AppUi.h"
#include "GlView.h"

// Profil renderer: waktu GL dan volume transfer, dibaca/reset oleh Core setiap 150 langkah.
extern r_u32 (*gProfClock)();
unsigned gViewUploadUs = 0, gViewSwapUs = 0, gViewUploadBytes = 0, gViewUploadRows = 0, gViewUploadCalls = 0;

static const char* KMenuKeys[] = { "play","load_game","save_state","load_state","screenshot","cheats","cpu_mode",
    "orientation","keymap","cover","wallpaper","multiplayer","storage","language","send_log","exit" };
static const TInt KMenuCount = sizeof(KMenuKeys)/sizeof(KMenuKeys[0]);
static TPtrC8 CpuKey(TInt aMode) { return aMode == ECpuInterp ? _L8("cpu_interp") : (aMode == ECpuDynarec ? _L8("cpu_dynarec") : _L8("cpu_blocks")); }
static TPtrC8 OrientationKey(TInt aMode)
    {
    switch (aMode)
        {
        case EOrientAuto:           return _L8("auto_sensor");
        case EOrientLandscape:     return _L8("landscape");
        case EOrientPortrait:      return _L8("portrait");
        case EOrientLandscapeFlip: return _L8("landscape_flip");
        default:                   return _L8("portrait_flip");
        }
    }
static const TInt KFrameUs = 1000;          // timer Symbian berdetak ~15,6 ms: periode kecil = langkah beruntun; kecepatan dibatasi kredit waktu di Core
static const TInt KCoverTex = 128;         // tekstur cover 128x128 (RGB565)
static const TInt KWallTex  = 256;

// ---------- helper gambar (koordinat piksel, titik asal kiri-atas) ----------
static void QuadPx(TInt x, TInt y, TInt w, TInt h, GLfloat u0, GLfloat v0, GLfloat u1, GLfloat v1)
    {
    const GLfloat vtx[] = { (GLfloat)x,(GLfloat)y, (GLfloat)(x+w),(GLfloat)y, (GLfloat)x,(GLfloat)(y+h), (GLfloat)(x+w),(GLfloat)(y+h) };
    const GLfloat uv[]  = { u0,v0, u1,v0, u0,v1, u1,v1 };
    glEnableClientState(GL_VERTEX_ARRAY); glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glVertexPointer(2, GL_FLOAT, 0, vtx); glTexCoordPointer(2, GL_FLOAT, 0, uv);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    }

static void SolidRect(TInt x, TInt y, TInt w, TInt h, GLfloat r, GLfloat g, GLfloat b, GLfloat a)
    {
    glDisable(GL_TEXTURE_2D);
    if (a < 1.0f) { glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); }
    glColor4f(r, g, b, a);
    const GLfloat vtx[] = { (GLfloat)x,(GLfloat)y, (GLfloat)(x+w),(GLfloat)y, (GLfloat)x,(GLfloat)(y+h), (GLfloat)(x+w),(GLfloat)(y+h) };
    glEnableClientState(GL_VERTEX_ARRAY); glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    glVertexPointer(2, GL_FLOAT, 0, vtx);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glDisable(GL_BLEND); glEnable(GL_TEXTURE_2D); glColor4f(1, 1, 1, 1);
    }

static void ModeLabel(TInt aMode, TDes& aOut)
    {
    static const TText* names[] = { _S("List"), _S("2x2"), _S("2x3"), _S("3x3"), _S("3x4") };
    aOut.Copy(TPtrC(names[aMode]));
    }

// ---------- konstruksi ----------
CGlView* CGlView::NewL(const TRect& aRect, CPsxAppUi& aUi)
    { CGlView* s = new (ELeave) CGlView(aUi); CleanupStack::PushL(s); s->ConstructL(aRect); CleanupStack::Pop(); return s; }

CGlView::CGlView(CPsxAppUi& aUi)
    : iUi(aUi),
      iDisp(EGL_NO_DISPLAY), iSurf(EGL_NO_SURFACE), iCtx(EGL_NO_CONTEXT),
      iTexWall(0), iTexGame(0), iTimer(NULL),
      iEff(EOrientPortrait), iGlPortraitFallback(EFalse), iScreen(EScrMenu), iBusy(EFalse), iPresented(EFalse),
      iSel(0), iScroll(0.0f), iCore(NULL), iLib(NULL), iText(NULL),
      iSlot(0), iMapSel(0), iMapWait(EFalse), iToastTicks(0),
      iTexW(512), iTexH(256), iDispW(320), iDispH(240), iGameTexW(0), iGameTexH(0), iPrevScreen(EScrMenu)
    {}

void CGlView::ConstructL(const TRect& aRect)
    {
    iTexW = 512; iTexH = 256; iDispW = 320; iDispH = 240;
    CreateWindowL();
    SetExtentToWholeScreen();
    SetRect(aRect);
    ActivateL();
    TLog::Write(_L8("VIEW: mulai EGL"));
    InitEgl();
    TLog::Write(_L8("VIEW: EGL selesai"));
    {
    TInt big = 0; TInt avail = User::Available(big);
    TBuf8<96> hm; hm.Format(_L8("VIEW: heap bebas %d, blok terbesar %d"), avail, big);
    TLog::Write(hm);
    }
    { TBuf8<64> sz; sz.Format(_L8("VIEW: sizeof lib %d entry %d"), (TInt)sizeof(CGameLibrary), (TInt)sizeof(TGameEntry)); TLog::Write(sz); }
    TLog::Write(_L8("VIEW: sebelum library create"));
    iLib = CGameLibrary::NewL(iUi.Fs());
    TLog::Write(_L8("VIEW: library object dibuat"));
    iCore = CPsxCore::NewL(iUi.Fs(), *this);
    TLog::Write(_L8("VIEW: core siap"));
    {
    TInt big2 = 0; TInt avail2 = User::Available(big2);
    TBuf8<96> hm2; hm2.Format(_L8("VIEW: heap sisa %d, blok terbesar %d"), avail2, big2);
    TLog::Write(hm2);
    }
    InputLoad(iUi.Fs(), iKeys);
    iCore->SetFrameSkip(iUi.Cfg().iFrameSkip);
    iCore->SetCpuMode(iUi.Cfg().iCpuMode);
    iCore->LoadBios(PsxBiosFile());

    iLib->iMode = iUi.Cfg().iViewMode;
    TLog::Write(_L8("VIEW: sebelum scan ROM"));
    TRAPD(scanErr, iLib->ScanL());
    if (scanErr != KErrNone)
        {
        TBuf8<64> msg;
        msg.Format(_L8("VIEW: scan ROM gagal %d"), scanErr);
        TLog::Write(msg);
        }
    else TLog::Write(_L8("VIEW: scan ROM selesai"));

    TLog::Write(_L8("VIEW: sebelum text create"));
    iText = CGlText::NewL();
    TLog::Write(_L8("VIEW: text siap"));
    TLog::Write(_L8("VIEW: sebelum wallpaper"));
    SetWallpaper(iUi.Cfg().iWallpaper);
    TLog::Write(_L8("VIEW: wallpaper selesai"));
    TLog::Write(_L8("VIEW: sebelum timer"));
    iTimer = CIdle::NewL(CActive::EPriorityIdle);
    iTimer->Start(TCallBack(Tick, this));
    TLog::Write(_L8("VIEW: timer berjalan"));
    }

CGlView::~CGlView()
    {
    delete iTimer; delete iText; delete iLib; delete iCore; DoneEgl();
    }

void CGlView::SetupTex(GLuint aTex)
    {
    glBindTexture(GL_TEXTURE_2D, aTex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);  // texture filtering: nearest
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);       // agar wallpaper bisa bergulir
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    }

void CGlView::InitEgl()
    {
    iDisp = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (iDisp == EGL_NO_DISPLAY)
        { TLog::Write(_L8("EGL: display gagal")); User::Leave(KErrNotSupported); }
    if (!eglInitialize(iDisp, NULL, NULL))
        { TLog::Write(_L8("EGL: initialize gagal")); User::Leave(KErrNotSupported); }

    // RGB565, framebuffer 16-bit, tanpa depth/stencil
    const EGLint attr[] = { EGL_RED_SIZE,5, EGL_GREEN_SIZE,6, EGL_BLUE_SIZE,5,
                            EGL_DEPTH_SIZE,0, EGL_STENCIL_SIZE,0,
                            EGL_SURFACE_TYPE, EGL_WINDOW_BIT, EGL_NONE };
    EGLConfig cfg; EGLint n = 0;
    if (!eglChooseConfig(iDisp, attr, &cfg, 1, &n) || n < 1)
        { TLog::Write(_L8("EGL: config RGB565 tidak tersedia")); User::Leave(KErrNotSupported); }
    iSurf = eglCreateWindowSurface(iDisp, cfg, (void*)&Window(), NULL);
    if (iSurf == EGL_NO_SURFACE)
        { TLog::Write(_L8("EGL: window surface gagal")); User::Leave(KErrNotSupported); }
    iCtx = eglCreateContext(iDisp, cfg, EGL_NO_CONTEXT, NULL);
    if (iCtx == EGL_NO_CONTEXT)
        { TLog::Write(_L8("EGL: context gagal")); User::Leave(KErrNotSupported); }
    if (!eglMakeCurrent(iDisp, iSurf, iSurf, iCtx))
        { TLog::Write(_L8("EGL: make current gagal")); User::Leave(KErrNotSupported); }

    eglSwapInterval(iDisp, 0);                 // VSync off jika tersedia
    glDisable(GL_DEPTH_TEST); glDisable(GL_LIGHTING); glDisable(GL_BLEND);
    glHint(GL_PERSPECTIVE_CORRECTION_HINT, GL_FASTEST);
    glEnable(GL_TEXTURE_2D);
    GLuint t[2] = { 0, 0 }; glGenTextures(2, t);
    if (!t[0] || !t[1])
        { TLog::Write(_L8("EGL: pembuatan tekstur gagal")); User::Leave(KErrNoMemory); }
    iTexWall = t[0]; iTexGame = t[1];
    SetupTex(iTexWall); SetupTex(iTexGame);
    TLog::Write(_L8("EGL: siap"));
    }

void CGlView::DoneEgl()
    {
    if (iDisp == EGL_NO_DISPLAY) return;
    if (iCtx != EGL_NO_CONTEXT || iSurf != EGL_NO_SURFACE)
        eglMakeCurrent(iDisp, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    if (iCtx != EGL_NO_CONTEXT) eglDestroyContext(iDisp, iCtx);
    if (iSurf != EGL_NO_SURFACE) eglDestroySurface(iDisp, iSurf);
    eglTerminate(iDisp);
    iCtx = EGL_NO_CONTEXT; iSurf = EGL_NO_SURFACE; iDisp = EGL_NO_DISPLAY;
    }

TSize CGlView::LogicalSize() const
    {
    TSize s = Size();
    if (iGlPortraitFallback) return TSize(s.iHeight, s.iWidth);
    return s;
    }

void CGlView::SetOrientation(TOrientMode aEff)
    {
    iEff = aEff;
    const TBool portrait = (aEff == EOrientPortrait || aEff == EOrientPortraitFlip);
    TSize physical = Size();
    iGlPortraitFallback = (portrait && physical.iWidth > physical.iHeight);

    // Koreksi hanya D-pad agar arah fisik mengikuti orientasi gambar.
    // Rotasi manual di menu Keymap tetap terpisah dan tombol wajah tidak ikut diputar.
    TInt padRotation = 0;
    if (aEff == EOrientLandscapeFlip)
        padRotation = 0; // Tombol fisik tidak ikut berputar pada perangkat dengan orientasi native.
    else if (aEff == EOrientPortrait)
        padRotation = iGlPortraitFallback ? 1 : 0;
    else if (aEff == EOrientPortraitFlip)
        // Fallback portrait E72 memakai arah transformasi GL; orientasi native tidak memutar tombol fisik.
        padRotation = iGlPortraitFallback ? 3 : 0;
    iKeys.SetOrientationRotation(padRotation);

    glViewport(0, 0, physical.iWidth, physical.iHeight);
    TBuf8<80> msg;
    msg.Format(_L8("ORIENT: GL fallback=%d physical=%dx%d"), (TInt)iGlPortraitFallback, physical.iWidth, physical.iHeight);
    TLog::Write(msg);
    ForcePresent();
    }

void CGlView::UploadTexture565(GLuint aTex, const TUint16* aData, TInt aW, TInt aH)
    {
    glBindTexture(GL_TEXTURE_2D, aTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, aW, aH, 0, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, aData);
    }

// Wallpaper: file ke-N dari folder wallpapers (jpg/png), decode & skala 256x256 RGB565
void CGlView::SetWallpaper(TInt aIndex)
    {
    CDir* dir = NULL;
    if (iUi.Fs().GetDir(PsxDir(EDirWall), KEntryAttNormal, ESortByName, dir) != KErrNone || !dir) return;
    // kumpulkan indeks file gambar (jpg/png)
    RArray<TInt> imgs;
    for (TInt n = 0; n < dir->Count(); n++)
        {
        TParse p; p.Set((*dir)[n].iName, NULL, NULL);
        if (!p.Ext().CompareF(_L(".jpg")) || !p.Ext().CompareF(_L(".png"))) imgs.Append(n);
        }
    if (imgs.Count())
        {
        TInt want = aIndex % imgs.Count();
        TFileName path = PsxDir(EDirWall); path.Append((*dir)[imgs[want]].iName);
        iUi.Cfg().iWallpaper = want;
        CFbsBitmap* bmp = NULL; TRAPD(err, bmp = LoadScaledL(iUi.Fs(), path, TSize(KWallTex, KWallTex)));
        if (!err && bmp && bmp->SizeInPixels() == TSize(KWallTex, KWallTex))
            {
            bmp->LockHeap();
            UploadTexture565(iTexWall, (const TUint16*)bmp->DataAddress(), KWallTex, KWallTex);
            bmp->UnlockHeap();
            }
        else TLog::Write(_L8("Wallpaper gagal dimuat"));
        delete bmp;
        }
    imgs.Close();
    delete dir;
    }

void CGlView::ReloadStorage()
    {
    for (TInt i = 0; i < iLib->Count(); i++) FreeCover(iLib->At(i));
    iCore->LoadBios(PsxBiosFile());
    iLib->ScanL();
    SetWallpaper(iUi.Cfg().iWallpaper);
    }

void CGlView::ShowToast(const TDesC& aText)
    { iToast.Copy(aText.Left(Min(aText.Length(), iToast.MaxLength()))); iToastTicks = 75; }      // ~2,5 detik pada 30 FPS

void CGlView::DoScreenshot()
    {
    TBuf<48> name; TBuf<80> msg;
    const TInt err = iCore->TakeScreenshot(name);
    if (err == KErrNone) { msg = iUi.I18n().T(_L8("shot_saved")); msg.Append(_L(": ")); msg.Append(name.Left(Min(name.Length(), 40))); }
    else { msg = iUi.I18n().T(_L8("shot_failed")); msg.AppendFormat(_L(" (%d)"), err); }
    ShowToast(msg);
    }

void CGlView::DrawToast()
    {
    if (iToastTicks <= 0) return;
    iToastTicks--;
    if (iToastTicks == 0 && iScreen == EScrGame && iCore) iCore->ForcePresent();   // toast selesai: gambar ulang game tanpa teks
    const TSize sz = LogicalSize();
    SolidRect(0, sz.iHeight - 20, sz.iWidth, 20, 0, 0, 0, 0.8f);
    iText->Draw(iToast, 4, sz.iHeight - 17, EFalse, 1.0f, 1.0f, 0.6f);
    }

void CGlView::ReleaseKeys()
    {
    iKeys.ClearHeld();
    if (iCore) iCore->SetInput(0, 0);
    }

void CGlView::CycleViewMode()
    {
    iLib->iMode = (iLib->iMode + 1) % EViewModeCount;
    iUi.Cfg().iViewMode = iLib->iMode;
    iLib->iTopRow = 0;
    }

// ---------- cover ----------
void CGlView::LoadCover(TGameEntry& g)
    {
    g.iCoverTried = ETrue;
    TFileName path;
    if (!iLib->CoverPath(g, g.iCoverVar, path)) return;
    CFbsBitmap* bmp = NULL; TRAPD(err, bmp = LoadScaledL(iUi.Fs(), path, TSize(KCoverTex, KCoverTex)));
    if (err || !bmp || bmp->SizeInPixels() != TSize(KCoverTex, KCoverTex)) { TLog::Write(_L8("Cover gagal dimuat")); delete bmp; return; }
    GLuint t; glGenTextures(1, &t); SetupTex(t);
    bmp->LockHeap();
    UploadTexture565(t, (const TUint16*)bmp->DataAddress(), KCoverTex, KCoverTex);
    bmp->UnlockHeap();
    delete bmp;
    g.iCoverTex = t;
    }

void CGlView::FreeCover(TGameEntry& g)
    {
    if (g.iCoverTex) { GLuint t = g.iCoverTex; glDeleteTextures(1, &t); g.iCoverTex = 0; }
    g.iCoverTried = EFalse;
    }

void CGlView::DrawCover(TGameEntry& g, TInt x, TInt y, TInt w, TInt h, TBool aSel)
    {
    if (aSel) SolidRect(x - 2, y - 2, w + 4, h + 4, 0.2f, 0.7f, 1.0f, 1.0f);   // bingkai pilihan
    if (g.iCoverTex)
        { glBindTexture(GL_TEXTURE_2D, g.iCoverTex); glColor4f(1,1,1,1); QuadPx(x, y, w, h, 0, 0, 1, 1); }
    else
        { SolidRect(x, y, w, h, 0.18f, 0.18f, 0.22f, 1.0f); iText->Draw(_L("No cover"), x + 3, y + h/2 - 6, EFalse, 0.7f, 0.7f, 0.7f); }
    }

// ---------- gambar ----------
TInt CGlView::Tick(TAny* aThis)
    {
    CGlView* v = (CGlView*)aThis;
    if (!v->iBusy) { v->iBusy = ETrue; v->DrawScene(); v->iBusy = EFalse; }
    return 1;
    }

void CGlView::DrawScene()
    {
    if (iScreen == EScrGame)
        {
        // Jalankan emulasi dulu. Bila langkah ini tidak menghasilkan frame baru (lompat frame), lewati
        // glClear + gambar + eglSwapBuffers sama sekali: layar tetap menampilkan frame terakhir (hemat besar, terutama GL software).
        if (iPrevScreen != EScrGame) iCore->ForcePresent();           // baru masuk dari menu/pustaka: layar harus digambar ulang
        iPrevScreen = iScreen;
        iPresented = EFalse;
        iCore->RunFrame();
        if (!iPresented && iToastTicks <= 0) return;
        }
    else
        {
        iPrevScreen = iScreen;
        static TUint lastDraw = 0; const TUint now = User::NTickCount();    // menu/pustaka: batasi ~30 gambar/detik
        if (now - lastDraw < 30) return;
        lastDraw = now;
        }
    iScroll += 0.0015f; if (iScroll > 1.0f) iScroll -= 1.0f;   // wallpaper bergerak perlahan
    const TSize physical = Size();
    const TSize sz = LogicalSize();
    glDisable(GL_BLEND); glEnable(GL_TEXTURE_2D); glColor4f(1, 1, 1, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glMatrixMode(GL_PROJECTION); glLoadIdentity();
    glOrthof(0, (GLfloat)physical.iWidth, (GLfloat)physical.iHeight, 0, -1, 1);
    glMatrixMode(GL_MODELVIEW); glLoadIdentity();
    if (iGlPortraitFallback)
        {
        // Transformasi tepat: (x,y) portrait menjadi (y, 240-x) pada framebuffer 320x240.
        if (iEff == EOrientPortraitFlip)
            { glTranslatef((GLfloat)physical.iWidth, 0, 0); glRotatef(90, 0, 0, 1); }
        else
            { glTranslatef(0, (GLfloat)physical.iHeight, 0); glRotatef(-90, 0, 0, 1); }
        }
    else if (iEff == EOrientLandscapeFlip || iEff == EOrientPortraitFlip)
        { glTranslatef(physical.iWidth/2.0f, physical.iHeight/2.0f, 0); glRotatef(180, 0, 0, 1); glTranslatef(-physical.iWidth/2.0f, -physical.iHeight/2.0f, 0); }
    switch (iScreen)
        {
        case EScrGame:    DrawGame();    break;
        case EScrKeyMap:  DrawKeyMap();  break;
        case EScrLibrary: DrawLibrary(); break;
        default:          DrawMenu();    break;
        }
    DrawToast();
    const r_u32 swap0 = gProfClock ? gProfClock() : 0;
    eglSwapBuffers(iDisp, iSurf);
    if (gProfClock) gViewSwapUs += (r_u32)(gProfClock() - swap0);
    }

void CGlView::DrawMenu()
    {
    const TSize sz = LogicalSize(); const TInt W = sz.iWidth, H = sz.iHeight;
    glBindTexture(GL_TEXTURE_2D, iTexWall); glColor4f(1,1,1,1);
    QuadPx(0, 0, W, H, iScroll, iScroll * 0.5f, iScroll + 1.0f, iScroll * 0.5f + 1.0f);
    SolidRect(W/10, 6, W - W/5, H - 12, 0.0f, 0.0f, 0.05f, 0.55f);
    // Judul dipisahkan jelas dari daftar; jarak ini tidak mengubah tinggi baris menu.
    iText->Draw(_L("N-PSX"), W/10 + 8, 5, ETrue, 1, 1, 1);
    const TInt rowH = 22, top = 38, vis = Max(1, (H - top - 10) / rowH);
    TInt first = Max(0, Min(iSel - vis/2, KMenuCount - vis));
    for (TInt i = first; i < Min(KMenuCount, first + vis); i++)
        {
        const TInt y = top + (i - first) * rowH;
        if (i == iSel)
            {
            // Bidang fokus mengikuti tinggi TitleFont agar seluruh huruf terpilih,
            // termasuk bagian bawah/descender, tetap berada di dalam highlight.
            const TInt titleH = CEikonEnv::Static()->TitleFont()->HeightInPixels();
            const TInt focusH = Max(rowH, titleH + 6);
            // Pangkas ruang kosong di atas; pertahankan posisi tepi bawah highlight.
            const TInt focusY = y;
            const TInt focusBottom = y + rowH + (focusH - rowH) / 2;
            SolidRect(W/10 + 3, focusY, W - W/5 - 6, focusBottom - focusY, 0.15f, 0.45f, 0.85f, 0.58f);
            }
        TPtrC8 key((const TUint8*)KMenuKeys[i]);
        TBuf<64> label(iUi.I18n().T(key));
        if (key == _L8("cpu_mode"))                                         // tampilkan mode yang aktif
            { label.Append(_L(": ")); label.Append(iUi.I18n().T(CpuKey(iUi.Cfg().iCpuMode))); }
        if (key == _L8("language")) { label.Append(_L(": ")); label.Append(iUi.Cfg().iLang == _L("id") ? _L("Indonesia") : _L("English")); }
        if (key == _L8("orientation")) { label.Append(_L(": ")); label.Append(iUi.I18n().T(OrientationKey(iUi.Cfg().iOrient))); }
        // Baris fokus tetap memakai TitleFont (lebih besar); baris lain memakai LegendFont.
        iText->Draw(label, W/10 + 11, y + (i == iSel ? 0 : 2), i == iSel, 1, 1, 1);
        }
    }

TInt CGlView::LibCols()
    {
    const TSize sz = LogicalSize(); TInt c, r;
    iLib->GridDims(iLib->iMode, sz.iWidth > sz.iHeight, c, r);
    return c;
    }

void CGlView::DrawLibrary()
    {
    const TSize sz = LogicalSize(); const TInt W = sz.iWidth, H = sz.iHeight; const TBool land = W > H;
    const TInt hdr = 20, ftr = 56;
    glBindTexture(GL_TEXTURE_2D, iTexWall); glColor4f(0.35f, 0.35f, 0.35f, 1);
    QuadPx(0, 0, W, H, iScroll, iScroll * 0.5f, iScroll + 1.0f, iScroll * 0.5f + 1.0f);   // wallpaper redup
    glColor4f(1, 1, 1, 1);
    SolidRect(0, 0, W, hdr, 0, 0, 0, 0.75f);
    iText->Draw(_L("N-PSX"), 4, 2, ETrue, 1, 1, 1);
    TBuf<8> lbl; ModeLabel(iLib->iMode, lbl);
    iText->Draw(lbl, W - 46, 3, EFalse, 0.6f, 0.8f, 1.0f);
    const TInt count = iLib->Count();
    if (!count) {
        iText->Draw(iUi.I18n().T(_L8("no_games")), 8, hdr + 20, EFalse, 1, 1, 1);
        SolidRect(0, H - 20, W, 20, 0, 0, 0, 0.8f);
        iText->Draw(iUi.I18n().T(_L8("soft_view_mode")), 4, H - 15, EFalse, 0.9f, 0.9f, 1.0f);
        iText->Draw(iUi.I18n().T(_L8("soft_menu")), W - 38, H - 15, EFalse, 0.9f, 0.9f, 1.0f);
        return;
        }

    TInt cols, rows, first, last;
    const TInt areaH = H - hdr - ftr;
    if (iLib->iMode == EViewList)
        {
        const TInt rowH = 52; rows = Max(1, areaH / rowH);
        iLib->EnsureVisible(1, rows);
        first = iLib->iTopRow; last = Min(first + rows, count) - 1;
        for (TInt i = first; i <= last; i++)
            {
            TGameEntry& g = iLib->At(i); const TInt y = hdr + (i - first) * rowH;
            if (i == iLib->iSel) SolidRect(0, y, W, rowH, 0.15f, 0.45f, 0.85f, 0.55f);
            DrawCover(g, 6, y + 4, rowH - 8, rowH - 8, i == iLib->iSel);          // cover di kiri
            TBuf<64> l1, l2, l3; iLib->FormatInfo(g, iUi.I18n().T(_L8("states")), l1, l2, l3);
            iText->Draw(l1, rowH + 6, y + 4,  ETrue,  1, 1, 1);                    // info di kanan
            iText->Draw(l2, rowH + 6, y + 20, EFalse, 0.85f, 0.85f, 0.85f);
            iText->Draw(l3, rowH + 6, y + 34, EFalse, 0.85f, 0.85f, 0.85f);
            }
        }
    else
        {
        iLib->GridDims(iLib->iMode, land, cols, rows);
        const TInt cw = W / cols, ch = areaH / rows, side = Min(cw, ch) - 6;
        iLib->EnsureVisible(cols, rows);
        first = iLib->iTopRow * cols; last = Min(first + cols * rows, count) - 1;
        for (TInt i = first; i <= last; i++)
            {
            const TInt rel = i - first, r = rel / cols, c = rel % cols;
            DrawCover(iLib->At(i), c * cw + (cw - side)/2, hdr + r * ch + (ch - side)/2, side, side, i == iLib->iSel);
            }
        }
    // footer: info game terpilih
    SolidRect(0, H - ftr, W, ftr, 0, 0, 0, 0.8f);
    { TBuf<64> l1, l2, l3, date, state; iLib->FormatInfo(iLib->At(iLib->iSel), iUi.I18n().T(_L8("states")), l1, l2, l3);
      const TInt sep = l3.Find(_L("  -  "));
      if (sep >= 0) { date.Copy(l3.Left(sep)); state.Copy(l3.Mid(sep + 5)); }
      else date.Copy(l3);
      iText->Draw(l1, 4, H - ftr + 2, ETrue, 1, 1, 1);
      // Baris detail: tanggal di kiri, format/ukuran di kanan tanggal,
      // lalu jumlah state digeser lebih ke kanan pada baris yang sama.
      iText->Draw(date, 4, H - ftr + 29, EFalse, 0.85f, 0.85f, 0.85f);
      iText->Draw(l2, 112, H - ftr + 29, EFalse, 0.85f, 0.85f, 0.85f);
      iText->Draw(state, 270, H - ftr + 29, EFalse, 0.85f, 0.85f, 0.85f);
      iText->Draw(iUi.I18n().T(_L8("soft_view_mode")), 4, H - 15, EFalse, 0.9f, 0.9f, 1.0f);
      iText->Draw(iUi.I18n().T(_L8("soft_menu")), W - 38, H - 15, EFalse, 0.9f, 0.9f, 1.0f); }
    // lepas cover di luar layar, muat satu cover per frame (hindari tersendat)
    for (TInt i = 0; i < count; i++) if (i < first || i > last) FreeCover(iLib->At(i));
    for (TInt i = first; i <= last; i++)
        { TGameEntry& g = iLib->At(i); if (!g.iCoverTex && !g.iCoverTried) { LoadCover(g); break; } }
    }

// Layar pemetaan: 14 tombol PS1 + "kembalikan bawaan" + "rotasi D-pad"
void CGlView::DrawKeyMap()
    {
    const TSize sz = LogicalSize(); const TInt W = sz.iWidth, H = sz.iHeight;
    glBindTexture(GL_TEXTURE_2D, iTexWall); glColor4f(0.45f, 0.45f, 0.45f, 1);
    QuadPx(0, 0, W, H, iScroll, iScroll * 0.5f, iScroll + 1.0f, iScroll * 0.5f + 1.0f);
    glColor4f(1, 1, 1, 1);
    SolidRect(0, 0, W, 20, 0, 0, 0, 0.75f);
    iText->Draw(iUi.I18n().T(_L8("keymap")), 4, 2, ETrue, 1, 1, 1);
    const TInt rows = CInputMap::KButtons + 2, rowH = 16, top = 24, vis = Max(1, (H - top - 18) / rowH);
    const TInt first = Max(0, Min(iMapSel - vis / 2, rows - vis));
    for (TInt i = first; i < Min(rows, first + vis); i++)
        {
        const TInt y = top + (i - first) * rowH;
        if (i == iMapSel) SolidRect(0, y - 1, W, rowH, 0.15f, 0.45f, 0.85f, 0.65f);
        TBuf<64> line;
        if (i < CInputMap::KButtons)
            {
            const TInt btn = CInputMap::ButtonOrder(i); const char* nm = CInputMap::ButtonName(btn);
            TBuf<40> keys; TInt ks[8]; TInt n = iKeys.KeysFor(btn, ks, 8);
            for (TInt k = 0; k < n; k++) { TBuf<16> kn; KeyName(ks[k], kn); if (k) keys.Append(_L(", ")); if (keys.Length() + kn.Length() < 38) keys.Append(kn); }
            if (n == 0) keys = _L("-");
            TBuf<16> label; label.Copy(TPtrC8((const TUint8*)nm));
            if (iMapWait && i == iMapSel) line.Format(_L("%S: ..."), &label); else line.Format(_L("%S:  %S"), &label, &keys);
            }
        else if (i == CInputMap::KButtons) line = iUi.I18n().T(_L8("reset_default"));
        else line.Format(_L("%S: %d"), &iUi.I18n().T(_L8("dpad_rot")), iKeys.Rotation() * 90);
        iText->Draw(line, 6, y, i == iMapSel, 1, 1, 1);
        }
    if (iMapWait) { TBuf<48> msg(iUi.I18n().T(_L8("press_key"))); iText->Draw(msg, 6, H - 16, ETrue, 1.0f, 0.85f, 0.2f); }
    }

void CGlView::DrawGame()
    {
    const TSize sz = LogicalSize();
    glBindTexture(GL_TEXTURE_2D, iTexGame); glColor4f(1,1,1,1);
    QuadPx(0, 0, sz.iWidth, sz.iHeight, 0, 0, (GLfloat)iDispW / iTexW, (GLfloat)iDispH / iTexH);   // hanya area tampil
    }

void CGlView::PresentFrame(const TUint16* aRgb565, TInt aTexW, TInt aTexH, TInt aDispW, TInt aDispH, TInt aX, TInt aY, TInt aWidth, TInt aHeight)
    {
    // Alokasi tekstur sekali; pembaruan berikutnya hanya mengunggah rectangle yang berubah.
    glBindTexture(GL_TEXTURE_2D, iTexGame);
    if (aTexW != iGameTexW || aTexH != iGameTexH)
        {
        // Alokasikan storage tekstur langsung di driver. Frame pertama setelah perubahan
        // mode display ditandai full-dirty oleh CGpu::UpdateDisplayRect(), sehingga
        // glTexSubImage2D berikutnya mengisi seluruh area tanpa buffer kosong 256KB-1MB.
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, aTexW, aTexH, 0, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, NULL);
        iGameTexW = aTexW; iGameTexH = aTexH;
        }
    if (aX < 0) { aWidth += aX; aX = 0; }
    if (aY < 0) { aHeight += aY; aY = 0; }
    if (aX + aWidth > aDispW) aWidth = aDispW - aX;
    if (aY + aHeight > aDispH) aHeight = aDispH - aY;
    if (aWidth <= 0 || aHeight <= 0) return;
    // RGB565 memakai 2 byte/piksel; alignment 2 menjaga stride rapat meski lebar ganjil.
    glPixelStorei(GL_UNPACK_ALIGNMENT, 2);
    const r_u32 upload0 = gProfClock ? gProfClock() : 0;
    glTexSubImage2D(GL_TEXTURE_2D, 0, aX, aY, aWidth, aHeight, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, aRgb565);
    if (gProfClock) gViewUploadUs += (r_u32)(gProfClock() - upload0);
    gViewUploadRows += (r_u32)aHeight;
    gViewUploadBytes += (r_u32)(aWidth * aHeight * 2);
    gViewUploadCalls++;
    iTexW = aTexW; iTexH = aTexH; iDispW = aDispW; iDispH = aDispH; iPresented = ETrue;
    }

void CGlView::StartSelectedGame()
    {
    if (!iLib->Count()) return;
    TGameEntry& g = iLib->At(iLib->iSel);
    iCore->LoadDisc(g.iPath);
    TLog::Write(_L8("Game dipilih"));
    ReleaseKeys();
    iScreen = EScrGame;
    }

// ---------- tombol ----------
TKeyResponse CGlView::KeyMapKey(const TKeyEvent& aKey, TEventCode aType)
    {
    const TInt rows = CInputMap::KButtons + 2;
    if (iMapWait)                                                          // menunggu tombol baru untuk baris terpilih
        {
        if (aType == EEventKeyDown)
            {
            if (aKey.iScanCode == EStdKeyDevice1) iMapWait = EFalse;       // soft kanan = batal
            else { iKeys.Rebind(CInputMap::ButtonOrder(iMapSel), aKey.iScanCode); InputSave(iUi.Fs(), iKeys); iMapWait = EFalse; }
            }
        return EKeyWasConsumed;
        }
    if (aType != EEventKey) return EKeyWasConsumed;
    if (aKey.iScanCode == EStdKeyDevice1) { InputSave(iUi.Fs(), iKeys); iScreen = EScrMenu; return EKeyWasConsumed; }
    switch (aKey.iCode)
        {
        case EKeyUpArrow:   iMapSel = (iMapSel + rows - 1) % rows; break;
        case EKeyDownArrow: iMapSel = (iMapSel + 1) % rows; break;
        case EKeyOK: case EKeyEnter:
            if (iMapSel < CInputMap::KButtons) iMapWait = ETrue;
            else if (iMapSel == CInputMap::KButtons) { InputDefaults(iKeys); InputSave(iUi.Fs(), iKeys); }
            else { iKeys.SetRotation(iKeys.Rotation() + 1); InputSave(iUi.Fs(), iKeys); }
            break;
        default: return EKeyWasNotConsumed;
        }
    return EKeyWasConsumed;
    }

TKeyResponse CGlView::OfferKeyEventL(const TKeyEvent& aKey, TEventCode aType)
    {
    if (iScreen == EScrGame)                                               // permainan: tekan & lepas dipetakan ke pad PS1
        {
        if (aType == EEventKeyDown)
            {
            const TInt act = iKeys.KeyDown(aKey.iScanCode);
            TBuf8<120> keyLog;
            keyLog.Format(_L8("PAD: DOWN mode=%d scan=%d code=%d raw=%d manual=%d orient=%d mask=%d"),
                (TInt)iEff, aKey.iScanCode, aKey.iCode, iKeys.Lookup(aKey.iScanCode),
                iKeys.Rotation(), iKeys.OrientationRotation(), (TInt)iKeys.Mask());
            TLog::Write(keyLog);
            if (act == EActMenu) { ReleaseKeys(); iScreen = EScrLibrary; }
            else if (act == EActShot) DoScreenshot();
            else iCore->SetInput(0, iKeys.Mask());
            }
        else if (aType == EEventKeyUp)
            {
            iKeys.KeyUp(aKey.iScanCode);
            iCore->SetInput(0, iKeys.Mask());
            TBuf8<120> keyLog;
            keyLog.Format(_L8("PAD: UP mode=%d scan=%d code=%d raw=%d manual=%d orient=%d mask=%d"),
                (TInt)iEff, aKey.iScanCode, aKey.iCode, iKeys.Lookup(aKey.iScanCode),
                iKeys.Rotation(), iKeys.OrientationRotation(), (TInt)iKeys.Mask());
            TLog::Write(keyLog);
            }
        return EKeyWasConsumed;
        }
    if (iScreen == EScrKeyMap) return KeyMapKey(aKey, aType);
    if (aType != EEventKey) return EKeyWasNotConsumed;
    if (iScreen == EScrLibrary)
        {
        const TBool list = (iLib->iMode == EViewList);
        const TInt cols = list ? 1 : LibCols();
        if (aKey.iScanCode == EStdKeyDevice0) { CycleViewMode(); return EKeyWasConsumed; } // soft kiri = ganti mode sekali tekan
        if (aKey.iScanCode == EStdKeyDevice1) { iScreen = EScrMenu; return EKeyWasConsumed; } // soft kanan = menu N-PSX
        switch (aKey.iCode)
            {
            case EKeyUpArrow:    iLib->Move(-cols); break;
            case EKeyDownArrow:  iLib->Move(cols);  break;
            case EKeyLeftArrow:  iLib->Move(list ? -5 : -1); break;
            case EKeyRightArrow: iLib->Move(list ? 5 : 1);   break;
            case '*':            CycleViewMode(); break;                                           // ganti mode tampilan
            case '#':            if (iLib->Count()) { TGameEntry& g = iLib->At(iLib->iSel); iLib->NextCoverVariant(g); FreeCover(g); } break;
            case EKeyOK: case EKeyEnter: StartSelectedGame(); break;
            default: return EKeyWasNotConsumed;
            }
        return EKeyWasConsumed;
        }
    // ----- menu utama -----
    CPsxAppUi& ui = iUi;
    switch (aKey.iCode)
        {
        case EKeyUpArrow:   iSel = (iSel + KMenuCount - 1) % KMenuCount; break;
        case EKeyDownArrow: iSel = (iSel + 1) % KMenuCount; break;
        case EKeyLeftArrow: SetWallpaper(ui.Cfg().iWallpaper + 1); break;
        case EKeyOK: case EKeyEnter:
            {
            TPtrC8 k((const TUint8*)KMenuKeys[iSel]);
            if      (k == _L8("play"))        { if (iCore->GameName().Length()) { ReleaseKeys(); iScreen = EScrGame; } else iScreen = EScrLibrary; }
            else if (k == _L8("load_game"))   iScreen = EScrLibrary;
            else if (k == _L8("keymap"))      { iMapSel = 0; iMapWait = EFalse; iScreen = EScrKeyMap; }
            else if (k == _L8("screenshot"))  DoScreenshot();
            else if (k == _L8("cpu_mode"))                                  // Interpreter -> Cache blok -> Dynarec ARM (eksperimental) -> ...
                {
                ui.Cfg().iCpuMode = (ui.Cfg().iCpuMode + 1) % ECpuModeCount;
                iCore->SetCpuMode(ui.Cfg().iCpuMode);
                TBuf<80> msg(ui.I18n().T(_L8("cpu_mode"))); msg.Append(_L(": ")); msg.Append(ui.I18n().T(CpuKey(ui.Cfg().iCpuMode)));
                ShowToast(msg);
                }
            else if (k == _L8("storage"))     ui.CycleDrive();
            else if (k == _L8("save_state"))  { const TInt e = StateSave(ui.Fs(), *iCore, iSlot); TBuf<80> m(ui.I18n().T(e == KErrNone ? _L8("state_saved") : _L8("state_failed"))); if (e) m.AppendFormat(_L(" (%d)"), e); ShowToast(m); }
            else if (k == _L8("load_state"))  { const TInt e = StateLoad(ui.Fs(), *iCore, iSlot); ReleaseKeys(); TBuf<80> m(ui.I18n().T(e == KErrNone ? _L8("state_loaded") : _L8("state_failed"))); if (e) m.AppendFormat(_L(" (%d)"), e); ShowToast(m); }
            else if (k == _L8("cheats"))      { RArray<TUint32> a; RArray<TUint16> v;
                                                CheatsLoad(ui.Fs(), iCore->GameName(), a, v); iCore->SetCheats(a, v); a.Close(); v.Close(); }
            else if (k == _L8("cover"))       { if (iLib->Count()) { TGameEntry& g = iLib->At(iLib->iSel); iLib->NextCoverVariant(g); FreeCover(g); } }
            else if (k == _L8("wallpaper"))   SetWallpaper(ui.Cfg().iWallpaper + 1);
            else if (k == _L8("orientation")) ui.HandleCommandL(ECmdOrientBase + ((ui.Cfg().iOrient + 1) % 5));
            else if (k == _L8("language"))    { ui.CycleLanguage(); ShowToast(ui.Cfg().iLang == _L("id") ? _L("Bahasa: Indonesia") : _L("Language: English")); }
            else if (k == _L8("send_log"))    TLog::SendL();
            else if (k == _L8("exit"))        ui.HandleCommandL(ECmdExit);
            // "multiplayer": tampilkan submenu Wi-Fi/Bluetooth lalu panggil CNetplay::Start
            break;
            }
        default: return EKeyWasNotConsumed;
        }
    return EKeyWasConsumed;
    }
