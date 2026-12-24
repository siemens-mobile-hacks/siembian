#ifndef SIMBA_DEVSOUND_SINK_H
#define SIMBA_DEVSOUND_SINK_H

#include "audio_channel.h"
#include "../s60mdaif/mdaif_api.h"

const TInt KBlockFrames = KMdaifChannelSamples;
const TInt KBlocks = 4;

class CSpeaker;

class MRenderer {
public:
	virtual void RenderL(CSpeaker& aSpeaker, TInt32* aOutput, TUint32 aPosition) = 0;
	virtual void Stopped() = 0;
	virtual void Failed(CSpeaker& aSpeaker, TInt aError) = 0;
};

class CSpeaker : public CActive {
public:
	CSpeaker(MRenderer& aRenderer, TBool aSecondary);
	TBool CanAddStream() const;
	TBool IsStopping() const;
	~CSpeaker();
	void StartL(TInt aRate);
	void Stop();
	TUint32 Position() const;
	TInt iVolume;
	TInt iGains[5];
	TBool iWidening;
private:
	void ExchangeL(const TDesC8& aRequest);
	void DoCancel();
	void RunL();
	TInt RunError(TInt aError);
	void Close();

	enum TState {
		EOpen, EVolume, EEnable, EStart, EWrite, EStop, EAdjust, EDisable
	};

	MRenderer& iRenderer;
	TBool iSecondary;
	RAudioChannel iDriver;
	RAudioIsc iIsc;
	TInt32* iRing;
	const volatile TMdaifDirectory* iDirectory;
	TUint32 iSubmitted;
	TState iState;
	TInt iRate;
	TInt iAppliedVolume;
	TBool iResetEqualizer;
	TBool iStopping;
};

#endif
