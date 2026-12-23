#ifndef __MDAIF_EQUALIZER_H__
#define __MDAIF_EQUALIZER_H__

class TMdaifEqualizer {
public:
	TBool Configure(const TUint8* aData, TInt aLength);
	void Reset();
	void LoadHistory(const TUint16 (&aPass)[10], const TUint16 (&aLow)[10]);
	void SaveHistory(TUint16 (&aPass)[10], TUint16 (&aLow)[10]) const;
	TBool IsEnabled() const {
		return iEnabled;
	}
	void SetGains(const TInt (&aGainQ12)[5]);
	void GetGains(TInt (&aGainQ12)[5]) const;
	void Process(TUint16* aBuffer, TInt aWords, TBool aRate44 = EFalse, TBool aMedia = EFalse);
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
