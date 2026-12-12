#ifndef __MDAIF_EQUALIZER_H__
#define __MDAIF_EQUALIZER_H__

class TMdaifEqualizer {
public:
	TBool Configure(const TUint8* aData, TInt aLength);
	void Reset();
	void Process(TUint16* aBuffer, TInt aWords);
private:
	struct TBand {
		TInt iGain;
		TInt iBandPass[2];
		TInt iLowPass[2];
	};
	static const TInt KBands = 5;
	TBand iBands[KBands];
	TBool iEnabled;
};

#endif
