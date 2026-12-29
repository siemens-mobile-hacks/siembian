#ifndef __DEVSOUND_H__
#define __DEVSOUND_H__

#include <e32base.h>
#include "mmfevent.h"

// The part of the DevSound client that Simba uses. The names and the layout follow sounddevice.h.
enum TMMFState {
	EMMFStateIdle,
	EMMFStatePlaying,
	EMMFStateTonePlaying,
	EMMFStateRecording
};

enum TSampleRate {
	ERate8000Hz = 0x01,
	ERate48000Hz = 0x40
};

const TInt KEncodingPcm16 = 2;
const TUint32 KPcm16 = 0x36315020;
const TUint32 KAmr = 0x524D4120;

class TFourCC {
public:
	TFourCC(TUint32 aCode) : iFourCC(aCode) {
	}

private:
	TUint32 iFourCC;
};

class TMMFPrioritySettings;

struct TMMFCapabilities {
	TInt iRate;
	TInt iEncoding;
	TInt iChannels;
	TInt iBufferSize;
};

// There is no public mmfbuffer.h: only the places of SetLastBuffer and Data are proven, by the tests.
class CMMFBuffer : public CBase {
public:
	virtual TBool LastBuffer() = 0;
	virtual void SetLastBuffer(TBool aLast) = 0;
	virtual void SetStatus(TInt aStatus) = 0;
	virtual void SetFrameNumber(TUint aFrame) = 0;
	virtual void SetTimeToPlay(const TTimeIntervalMicroSeconds& aTime) = 0;
	virtual TDes8& Data() = 0;
};

class MDevSoundObserver {
public:
	virtual void InitializeComplete(TInt aError) = 0;
	virtual void ToneFinished(TInt aError) = 0;
	virtual void BufferToBeFilled(CMMFBuffer* aBuffer) = 0;
	virtual void PlayError(TInt aError) = 0;
	virtual void BufferToBeEmptied(CMMFBuffer* aBuffer) = 0;
	virtual void RecordError(TInt aError) = 0;
	virtual void ConvertError(TInt aError) = 0;
	virtual void DeviceMessage(TUid aType, const TDesC8& aMessage) = 0;
	virtual void SendEventToClient(const TMMFEvent& aEvent) = 0;
};

class CMMFDevSound : public CBase {
public:
	IMPORT_C static CMMFDevSound* NewL();
	IMPORT_C void InitializeL(MDevSoundObserver& aObserver, TMMFState aMode);
	IMPORT_C void InitializeL(MDevSoundObserver& aObserver, TFourCC aCode, TMMFState aMode);
	IMPORT_C void SetConfigL(const TMMFCapabilities& aConfig);
	IMPORT_C TInt MaxVolume();
	IMPORT_C void SetVolume(TInt aVolume);
	IMPORT_C void PlayInitL();
	IMPORT_C void PlayData();
	IMPORT_C void RecordInitL();
	IMPORT_C void RecordData();
	IMPORT_C void Stop();
	IMPORT_C void Pause();
	IMPORT_C void PlayToneL(TInt aFrequency, const TTimeIntervalMicroSeconds& aDuration);
	IMPORT_C void PlayDualToneL(TInt aFirst, TInt aSecond, const TTimeIntervalMicroSeconds& aDuration);
	IMPORT_C void SetToneRepeats(TInt aCount, const TTimeIntervalMicroSeconds& aSilence);
	IMPORT_C void PlayDTMFStringL(const TDesC& aDigits);
	IMPORT_C TInt SamplesPlayed();
	IMPORT_C TInt SamplesRecorded();
	IMPORT_C TInt MaxGain();
	IMPORT_C TInt Gain();
	IMPORT_C void SetGain(TInt aGain);
	IMPORT_C void SetPrioritySettings(const TMMFPrioritySettings& aSettings);
};

#endif
