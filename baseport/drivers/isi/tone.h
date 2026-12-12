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
public:
	TBool Start(const TIsiFrame& aRequest);
	void Mix(TUint16* aBuffer, TInt aWords);
	void Stop(TBool aNotify);
	TBool IsActive() const;
	TBool IsOwner(const TIsiFrame& aRequest) const;
private:
	TBool Next();
	TIsiFrame iRequest;
	TInt iPosition;
	TInt iUnit;
	TInt iRemaining;
	TInt iPhase[2];
	TInt iFrequency[2];
	TInt iTail;
};

#endif
