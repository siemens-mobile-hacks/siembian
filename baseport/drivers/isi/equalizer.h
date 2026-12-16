#ifndef __MDAIF_EQUALIZER_H__
#define __MDAIF_EQUALIZER_H__

class TMdaifEqualizer {
public:
	TBool Configure(const TUint8* aData, TInt aLength);
	void Reset();
	void GetGains(TInt (&aGainQ12)[5]) const;
	void Process(TUint16* aBuffer, TInt aWords, TBool aRate44 = EFalse);
	void ProcessResidual(TUint16* aBuffer, TInt aWords, const TInt* aPass, const TInt* aLow, TBool aHalf);
private:
	struct TBand {
		TInt Advance(TInt aIndex, TInt aChannel, TInt aInput);
		TInt iGain;
		TInt iBandPass[2];
		TInt iLowPass[2];
	};
	static const TInt KBands = 5;
	TBand iBands[KBands];
	TBool iEnabled;
};

#endif
