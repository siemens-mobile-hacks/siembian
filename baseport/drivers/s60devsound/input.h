#ifndef SIMBA_RECORDING_INPUT_H
#define SIMBA_RECORDING_INPUT_H

#include <e32base.h>

struct TInputPriority {
	TInt iFields[4];
};

struct TInputEvent {
	TUid iCategory;
	TInt iError;
};

class MInputSink {
public:
	virtual void WriteL(CBase* aBuffer) = 0;
	virtual void BufferEmptied(CBase* aBuffer) = 0;
	virtual TInt SendEvent(const TInputEvent& aEvent) = 0;
};

class MCodecObserver {
public:
	virtual void RequestData() = 0;
	virtual void OutputReady(CBase* aBuffer) = 0;
	virtual TInt SendEvent(const TInputEvent& aEvent) = 0;
};

class CRecordingBuffer : public CBase {
public:
	enum TStatus { EAvailable, EBeingFilled, EFull, EBeingEmptied, EUnavailable };

	TUid iType;
	TStatus iStatus;
};

class CRecordCodec : public CActive {
public:
	CRecordCodec() : CActive(EPriorityStandard) {}
	virtual void SetDevice(CBase* aDevice) = 0;
	virtual void SetObserver(MCodecObserver& aObserver) = 0;
	virtual void SetBuffers(RPointerArray<CRecordingBuffer>& aBuffers) = 0;
	virtual void Submit(CBase* aBuffer) = 0;
	virtual void ConfigureL(TInt aRate, TInt aChannels, TInt aOutputRate, TInt aOutputChannels, RArray<TUint>& aRates) = 0;
	virtual void SetBitRateL(TInt aRate, RArray<TUint>& aRates) = 0;
	virtual void PrepareL() = 0;
	virtual TBool IsEncoded() const = 0;
	virtual void StopL() = 0;
	virtual void ProcessL() = 0;
};

class CControllerInput : public CBase {
public:
	virtual void PrimeL() = 0;
	virtual void PauseL() = 0;
	virtual void RecordL(RPointerArray<CRecordingBuffer>& aBuffers) = 0;
	virtual void StopL() = 0;
	virtual TInt MaxGain() = 0;
	virtual TInt Gain() = 0;
	virtual void SetGain(TInt aGain) = 0;
	virtual void RatesL(RArray<TUint>& aValues) = 0;
	virtual void ChannelsL(RArray<TUint>& aValues) = 0;
	virtual void FormatsL(RArray<TUint>& aValues) = 0;
	virtual void SupportedRatesL(RArray<TUint>& aValues) = 0;
	virtual void SupportedChannelsL(RArray<TUint>& aValues) = 0;
	virtual void SupportedFormatsL(RArray<TUint>& aValues) = 0;
	virtual TInt64 Position() = 0;
	virtual void SetFormatL(TInt aRate, TInt aChannels, TUint32 aFourCC, const RArray<TUint>& aRates) = 0;
	virtual void SetCodec(CRecordCodec* aCodec) = 0;
	virtual void SetBitRateL(TInt aRate, RArray<TUint>& aRates) = 0;
	virtual void SetPriority(const TInputPriority& aPriority) = 0;
};

typedef CControllerInput* (*TNewRecordingInput)(const TInputPriority&, MInputSink&, CBase*);

#endif
