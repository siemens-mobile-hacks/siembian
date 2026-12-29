#ifndef SIMBA_DEVSOUND_SINK_H
#define SIMBA_DEVSOUND_SINK_H

#include <e32base.h>
#include <drivers/audiostream.h>

const TInt KBlockFrames = KPcmBlockFrames;
const TInt KBlocks = KPcmWriteBlocks;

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
	// Counts the played blocks
	TUint32 Position() const;
	TInt iVolume;
	TPcmEffects iEffects;
private:
	void DoCancel();
	void RunL();
	TInt RunError(TInt aError);
	void Close();

	MRenderer& iRenderer;
	TBool iSecondary;
	RAudioStream iStream;
	TAudioStreamBuffer* iBuffer;
	TUint32 iSubmitted;
	TInt iRate;
	TInt iAppliedVolume;
	TBool iStarted;
	TBool iStopping;
};

#endif
