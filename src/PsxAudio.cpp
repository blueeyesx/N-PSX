#include "PsxAudio.h"
#include "Psx.h"

static void LogAudioHeap(const TDesC8& aStage)
    {
    TInt largest = 0;
    TInt freeBytes = User::Available(largest);
    TBuf8<128> msg;
    msg.Format(_L8("AUDIO HEAP: %S free=%d largest=%d"), &aStage, freeBytes, largest);
    TLog::Write(msg);
    }

static const TInt KFrames = 1024;

CPsxAudio* CPsxAudio::NewL(CSpu& aSpu)
    { CPsxAudio* s = new (ELeave) CPsxAudio(aSpu); CleanupStack::PushL(s); s->ConstructL(); CleanupStack::Pop(); return s; }

void CPsxAudio::ConstructL()
    {
    LogAudioHeap(_L8("sebelum NewL stream"));
    iStream = CMdaAudioOutputStream::NewL(*this);
    LogAudioHeap(_L8("sesudah NewL stream"));
    iSettings.iChannels   = TMdaAudioDataSettings::EChannelsStereo;
    iSettings.iSampleRate = TMdaAudioDataSettings::ESampleRate44100Hz;
    LogAudioHeap(_L8("sebelum Open"));
    iStream->Open(&iSettings);                          // hasilnya lewat MaoscOpenComplete
    LogAudioHeap(_L8("sesudah Open dipanggil"));
    }

CPsxAudio::~CPsxAudio() { if (iStream) { iStream->Stop(); delete iStream; } }

void CPsxAudio::MaoscOpenComplete(TInt aError)
    {
    TBuf8<96> status;
    status.Format(_L8("AUDIO: OpenComplete err=%d"), aError);
    TLog::Write(status);
    LogAudioHeap(_L8("OpenComplete"));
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
    // Ambil semua sampel yang tersedia; jangan menunggu 1024 frame penuh.
    // Pada emulasi yang lebih lambat dari waktu nyata, ambang penuh membuat sampel
    // tertahan di ring buffer lalu sampel lama terbuang saat ring penuh.
    TInt got = 0;
    if (!iMuted) got = iSpu.ReadSamples((r_s16*)p, KFrames);
    for (TInt i = got * 2; i < KFrames * 2; i++) p[i] = 0;
    TRAPD(writeError, iStream->WriteL(b));
    if (writeError != KErrNone)
        {
        TBuf8<64> msg;
        msg.Format(_L8("AUDIO: WriteL err=%d got=%d"), writeError, got);
        TLog::Write(msg);
        }
    }

void CPsxAudio::MaoscBufferCopied(TInt aError, const TDesC8& aBuffer)
    {
    if (aError != KErrNone || !iOpen) return;                           // KErrAbort saat dihentikan
    Submit(&aBuffer == &iBuf[0] ? 0 : 1);
    }

void CPsxAudio::MaoscPlayComplete(TInt) { iOpen = EFalse; }
