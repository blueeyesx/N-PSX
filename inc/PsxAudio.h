// Keluaran audio Symbian: menarik sampel stereo 44,1 kHz dari CSpu dan memutarnya lewat CMdaAudioOutputStream.
// BELUM DIUJI di perangkat. Saat emulasi lebih lambat dari waktu nyata, buffer kosong diisi senyap (suara terputus-putus).
#ifndef PSXAUDIO_H
#define PSXAUDIO_H
#include <e32base.h>
#include <mdaaudiooutputstream.h>
#include <mda/common/audio.h>
#include "Spu.h"

class CPsxAudio : public CBase, public MMdaAudioOutputStreamCallback
    {
public:
    static CPsxAudio* NewL(CSpu& aSpu);
    ~CPsxAudio();
    void SetMuted(TBool aMuted) { iMuted = aMuted; }
    // MMdaAudioOutputStreamCallback
    void MaoscOpenComplete(TInt aError);
    void MaoscBufferCopied(TInt aError, const TDesC8& aBuffer);
    void MaoscPlayComplete(TInt aError);
private:
    explicit CPsxAudio(CSpu& aSpu) : iSpu(aSpu) {}
    void ConstructL();
    void Submit(TInt aIdx);
    CSpu& iSpu;
    CMdaAudioOutputStream* iStream;
    TMdaAudioDataSettings iSettings;
    TBool iOpen, iMuted;
    TBuf8<4096> iBuf[2];                    // 1024 frame stereo 16-bit (~23 ms) per buffer
    };
#endif
