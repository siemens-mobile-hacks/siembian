#ifndef SIMBA_DEVSOUND_AUDIO_DECODER_H
#define SIMBA_DEVSOUND_AUDIO_DECODER_H

#include "playback.h"

class CAudioDecoder : public CBase {
public:
	enum TCodec { EMp3, EAmr };
	void OpenL(TCodec aCodec, TInt aRate);
	~CAudioDecoder();
	void Append(const TUint8* aData, TInt aBytes, TBool aLast);
	TBool NextL(TPtrC8& aPcm, TBool& aLast);
private:
	typedef TInt (*TDecode)(TAny*, const TUint8*, TInt&, TInt16*, TInt&);
	RLibrary iLibrary;
	TAny* iCodec;
	TDecode iDecode;
	TCleanupOperation iDestroy;
	TBool NextAmrL(TPtrC8& aPcm, TBool& aLast);
	TCodec iFormat;
	TInt iRate;
	TBool iLast;
	TBuf8<KStereoBytes + 1440> iInput;
	TInt16 iSamples[1152 * 2];
	TPtrC8 iPending;
};

#endif
