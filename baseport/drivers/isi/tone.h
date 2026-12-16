#ifndef __ISI_TONE_H__
#define __ISI_TONE_H__

const TUint8 KResourceTone = 0x77;

enum TToneMessage {
	ETonePlayReq = 1,
	ETonePlayResp = 2,
	EToneStopReq = 7,
	EToneStopResp = 8,
	EToneEnded = 9
};

class TTone {
	friend class DMdaifServer;
public:
	TBool Start(const TIsiFrame& aRequest, TInt aRateHz);
	void Mix(TUint16* aBuffer, TInt aWords);
	void Stop(TBool aNotify);
	TBool IsActive() const;
	TBool IsOwner(const TIsiFrame& aRequest) const;
	TBool Next();
	TBool IsDetached() const;
	TBool UsesPcm() const;
	TInt Apply() const;
	TInt DurationMs() const;
private:
	TBool iSoftware;
	TBool iPreset;
	TInt iRepeatStart;
	TInt iRepeats;
	TIsiFrame iRequest;
	TInt iPosition;
	TInt iUnit;
	TInt iRemaining;
	TInt iRateHz;
	TInt iPhase[2];
	TInt iFrequency[2];
	TInt iTail;
};

#endif
