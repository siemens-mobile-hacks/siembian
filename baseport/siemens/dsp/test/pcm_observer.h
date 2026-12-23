#ifndef SIEMENS_DSP_TEST_PCM_OBSERVER_H
#define SIEMENS_DSP_TEST_PCM_OBSERVER_H

#include <e32base.h>
#include <e32debug.h>

struct TFormat {
	TInt iRate;
	TInt iEncoding;
	TInt iChannels;
	TInt iBytes;
};

typedef void (*TCommand)(CBase*);

static TInt16 Sine(TInt aPhase, TInt aRate) {
	static const TInt16 KQuarter[] = {
		0, 25, 49, 74, 98, 122, 147, 171, 195, 219, 243, 267, 290,
		314, 337, 360, 383, 405, 428, 450, 471, 493, 514, 535, 556, 576,
		596, 615, 634, 653, 672, 690, 707, 724, 741, 757, 773, 788, 803,
		818, 831, 845, 858, 870, 882, 893, 904, 914, 924, 933, 942, 950,
		957, 964, 970, 976, 981, 985, 989, 992, 995, 997, 999, 1000, 1000
	};
	TInt index = (aPhase * 256 + aRate / 2) / aRate;
	TInt offset = index % 128;
	TInt16 value = KQuarter[offset <= 64 ? offset : 128 - offset];
	return index < 128 ? value : -value;
}

class TObserver {
public:
	virtual void InitializeComplete(TInt aError) {
		iError = aError;
		CActiveScheduler::Stop();
	}
	virtual void ToneFinished(TInt) {}
	virtual void BufferToBeFilled(TAny* aBuffer) {
		typedef TDes8& (*TData)(TAny*);
		TData data = (*reinterpret_cast<TData**>(aBuffer))[8];
		TDes8& buffer = data(aBuffer);
		TInt frameBytes = iRate == 8000 ? 2 : 4;
		TInt frames = Min(iRemaining, buffer.MaxLength() / frameBytes);
		buffer.SetLength(frames * frameBytes);
		iRemaining -= frames;
		if (!iRemaining && (!iEmptyLast || !frames))
			static_cast<TInt*>(aBuffer)[9] = ETrue;
		TInt16* samples = reinterpret_cast<TInt16*>(const_cast<TUint8*>(buffer.Ptr()));
		for (TInt i = 0; i < buffer.Length() / 2; ++i) {
			TInt channel = iRate == 8000 ? 0 : (i & 1);
			samples[i] = Sine(iPhase[channel], iRate);
			iPhase[channel] += iFrequency + channel * 1000;
			if (iPhase[channel] >= iRate)
				iPhase[channel] -= iRate;
		}
		iSubmit(iDevice);
	}
	virtual void PlayError(TInt aError) {
		iError = aError;
		CActiveScheduler::Stop();
	}
	virtual void BufferToBeEmptied(TAny*) {}
	virtual void RecordError(TInt) {}
	virtual void ConvertError(TInt) {}
	virtual void DeviceMessage(TUid, const TDesC8&) {}
	virtual void SendEventToClient(const TAny*) {}
	TInt iError;
	TBool iEmptyLast;
	TInt iRemaining;
	TInt iRate;
	TInt iFrequency;
	TInt iPhase[2];
	TCommand iSubmit;
	CBase* iDevice;
};

static TInt Timeout(TAny*) {
	CActiveScheduler::Stop();
	return 0;
}

static void RunFor(CPeriodic& aTimer, TInt aPeriod) {
	aTimer.Start(aPeriod, aPeriod, TCallBack(Timeout, NULL));
	CActiveScheduler::Start();
	aTimer.Cancel();
}

#endif
