#include "PsxAudio.h"

static const TInt KFrames = 1024;

CPsxAudio* CPsxAudio::NewL(CSpu& aSpu)
    { CPsxAudio* s = new (ELeave) CPsxAudio(aSpu); CleanupStack::PushL(s); s->ConstructL(); CleanupStack::Pop(); return s; }

void CPsxAudio::ConstructL()
    {
    iStream = CMdaAudioOutputStream::NewL(*this);
    iSettings.iChannels   = TMdaAudioDataSettings::EChannelsStereo;
    iSettings.iSampleRate = TMdaAudioDataSettings::ESampleRate44100Hz;
    iStream->Open(&iSettings);                          // hasilnya lewat MaoscOpenComplete
    }

CPsxAudio::~CPsxAudio() { if (iStream) { iStream->Stop(); delete iStream; } }

void CPsxAudio::MaoscOpenComplete(TInt aError)
    {
    if (aError != KErrNone) return;                     // perangkat mungkin tidak mendukung 44,1 kHz stereo: coba 22 kHz (TODO)
    iOpen = ETrue;
    iStream->SetVolume(iStream->MaxVolume() / 2);
    iStream->SetPriority(EPriorityNormal, EMdaPriorityPreferenceTime);
    Submit(0); Submit(1);                               // dua buffer bergantian
    }

void CPsxAudio::Submit(TInt aIdx)
    {
    TBuf8<4096>& b = iBuf[aIdx];
    b.SetLength(KFrames * 4);
    TInt16* p = (TInt16*)b.Ptr();
    // Semua-atau-tidak: bila SPU belum menghasilkan satu blok penuh (emulasi lebih lambat dari waktu nyata),
    // kirim senyap penuh dan biarkan sampel menumpuk. Ini menghindari bunyi "kresek" dari blok setengah terisi.
    TInt got = 0;
    if (!iMuted && iSpu.Buffered() >= KFrames) got = iSpu.ReadSamples((r_s16*)p, KFrames);
    for (TInt i = got * 2; i < KFrames * 2; i++) p[i] = 0;
    TRAP_IGNORE(iStream->WriteL(b));
    }

void CPsxAudio::MaoscBufferCopied(TInt aError, const TDesC8& aBuffer)
    {
    if (aError != KErrNone || !iOpen) return;                           // KErrAbort saat dihentikan
    Submit(&aBuffer == &iBuf[0] ? 0 : 1);
    }

void CPsxAudio::MaoscPlayComplete(TInt) { iOpen = EFalse; }
