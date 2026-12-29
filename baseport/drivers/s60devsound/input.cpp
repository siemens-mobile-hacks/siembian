#include "input.h"

const TInt KWriteTimeoutUs = 2000000;

struct TInputFormat {
	TInt iRate;
	TInt iEncoding;
	TInt iChannels;
	TInt iBytes;
};

class MRecordObserver {
public:
	virtual void InitializeComplete(TInt aError) = 0;
	virtual void ToneFinished(TInt) = 0;
	virtual void BufferToBeFilled(CBase*) = 0;
	virtual void PlayError(TInt) = 0;
	virtual void BufferToBeEmptied(CBase* aBuffer) = 0;
	virtual void RecordError(TInt aError) = 0;
	virtual void ConvertError(TInt) = 0;
	virtual void DeviceMessage(TUid, const TDesC8&) = 0;
	virtual TInt SendEvent(const TInputEvent& aEvent) = 0;
};

class CRecordingInput : public CControllerInput, public MCodecObserver, public MRecordObserver {
public:
	void ConstructL(const TInputPriority& aPriority, MInputSink& aSink, CBase* aDevice);
	~CRecordingInput();
	void PrimeL();
	void PauseL();
	void RecordL(RPointerArray<CRecordingBuffer>& aBuffers);
	void StopL();
	TInt MaxGain();
	TInt Gain();
	void SetGain(TInt aGain);
	void RatesL(RArray<TUint>& aValues);
	void ChannelsL(RArray<TUint>& aValues);
	void FormatsL(RArray<TUint>& aValues);
	void SupportedRatesL(RArray<TUint>& aValues);
	void SupportedChannelsL(RArray<TUint>& aValues);
	void SupportedFormatsL(RArray<TUint>& aValues);
	TInt64 Position();
	void SetFormatL(TInt aRate, TInt aChannels, TUint32 aFourCC, const RArray<TUint>& aRates);
	void SetCodec(CRecordCodec* aCodec);
	void SetBitRateL(TInt aRate, RArray<TUint>& aRates);
	void SetPriority(const TInputPriority& aPriority);

private:
	void InitializeComplete(TInt aError);
	void ToneFinished(TInt) {}
	void BufferToBeFilled(CBase*) {}
	void PlayError(TInt) {}
	void BufferToBeEmptied(CBase* aBuffer);
	void RecordError(TInt aError);
	void ConvertError(TInt) {}
	void DeviceMessage(TUid, const TDesC8&) {}
	TInt SendEvent(const TInputEvent& aEvent);
	void RequestData();
	void OutputReady(CBase* aBuffer);
	void CopyRatesL(const RArray<TUint>& aRates);
	TBool IsWriting() const;
	void WaitForWritesL();

	enum TState { EStopped, EReady, ERecording, EDraining, EPaused };
	TState iState;
	TBool iPending;
	MInputSink* iSink;
	CRecordCodec* iCodec;
	CBase* iDevice;
	RPointerArray<CRecordingBuffer>* iBuffers;
	RLibrary iLibrary;
	TInt iRate;
	TInt iChannels;
	TUint32 iFourCC;
	RArray<TUint> iRates;
	typedef void (*TCommand)(CBase*);
	typedef TInt (*TQuery)(CBase*);
	typedef void (*TInitialize)(CBase*, MRecordObserver&, TUint32, TInt);
	typedef void (*TSetConfig)(CBase*, const TInputFormat&);
	typedef void (*TSetPriority)(CBase*, const TInputPriority&);
	typedef void (*TSetGain)(CBase*, TInt);
	TCommand iNext;
	TCommand iRecord;
	TCommand iStop;
	TCommand iPause;
	TInitialize iInitialize;
	TSetConfig iConfigure;
	TSetPriority iSetPriority;
	TQuery iMaxGain;
	TQuery iGain;
	TSetGain iSetGain;
	TQuery iSamples;
};

extern "C" EXPORT_C CRecordingInput* NewRecordingInputL(const TInputPriority& aPriority, MInputSink& aSink, CBase* aDevice) {
	CRecordingInput* input = new (ELeave) CRecordingInput;
	CleanupStack::PushL(input);
	input->ConstructL(aPriority, aSink, aDevice);
	CleanupStack::Pop(input);
	return input;
}

void CRecordingInput::ConstructL(const TInputPriority&, MInputSink& aSink, CBase* aDevice) {
	User::LeaveIfError(iLibrary.Load(_L("MMFDevSound.dll")));
	iNext = reinterpret_cast<TCommand>(iLibrary.Lookup(2));
	iConfigure = reinterpret_cast<TSetConfig>(iLibrary.Lookup(3));
	iInitialize = reinterpret_cast<TInitialize>(iLibrary.Lookup(5));
	iRecord = reinterpret_cast<TCommand>(iLibrary.Lookup(7));
	iSamples = reinterpret_cast<TQuery>(iLibrary.Lookup(17));
	iSetPriority = reinterpret_cast<TSetPriority>(iLibrary.Lookup(25));
	iSetGain = reinterpret_cast<TSetGain>(iLibrary.Lookup(32));
	iStop = reinterpret_cast<TCommand>(iLibrary.Lookup(28));
	iPause = reinterpret_cast<TCommand>(iLibrary.Lookup(29));
	iMaxGain = reinterpret_cast<TQuery>(iLibrary.Lookup(31));
	iGain = reinterpret_cast<TQuery>(iLibrary.Lookup(26));
	if (!iNext || !iConfigure || !iInitialize || !iRecord || !iSamples || !iSetPriority ||
		!iSetGain || !iStop || !iPause || !iMaxGain || !iGain) {
		User::Leave(KErrNotSupported);
	}
	iDevice = aDevice;
	iSink = &aSink;
}

CRecordingInput::~CRecordingInput() {
	iState = EStopped;
	if (iDevice)
		iStop(iDevice);
	delete iCodec;
	iRates.Close();
	iLibrary.Close();
}

void CRecordingInput::SetCodec(CRecordCodec* aCodec) {
	iCodec = aCodec;
	iCodec->SetDevice(iDevice);
	iCodec->SetObserver(*this);
}

void CRecordingInput::PrimeL() {
	if (!iCodec)
		User::Leave(KErrNotReady);
	iInitialize(iDevice, *this, iCodec->IsEncoded() ? iFourCC : 0x36315020, 3);
	iState = EReady;
}

void CRecordingInput::InitializeComplete(TInt aError) {
	if (aError && iState != EStopped)
		RecordError(aError);
}

void CRecordingInput::RecordL(RPointerArray<CRecordingBuffer>& aBuffers) {
	iBuffers = &aBuffers;
	iCodec->SetBuffers(aBuffers);
	iCodec->PrepareL();
	iCodec->ConfigureL(iRate, iChannels, iRate, iChannels, iRates);
	TInputFormat config = { 1, 2, 1, 0 };
	iConfigure(iDevice, config);
	iRecord(iDevice);
	iState = ERecording;
}

void CRecordingInput::PauseL() {
	if (iState != ERecording)
		return;
	iState = EDraining;
	if (iPending) {
		iCodec->Cancel();
		TRAPD(error, WaitForWritesL());
		// The device can report an error during the wait. Then it is stopped and its buffer is gone.
		if (iState == EStopped)
			return;
		if (!error)
			TRAP(error, iCodec->ProcessL());
		if (error) {
			iPending = EFalse;
			iState = EStopped;
			iStop(iDevice);
			User::Leave(error);
		}
	}
	if (iState == EDraining) {
		iPause(iDevice);
		iState = EPaused;
	}
}

void CRecordingInput::StopL() {
	if (iState == EStopped)
		return;
	PauseL();
	TInt error = KErrNone;
	if (iState == EPaused)
		TRAP(error, WaitForWritesL());
	if (iState == EStopped)
		return;
	iState = EStopped;
	if (!error)
		TRAP(error, iCodec->StopL());
	iPending = EFalse;
	iStop(iDevice);
	User::LeaveIfError(error);
}

TBool CRecordingInput::IsWriting() const {
	for (TInt i = 0; i < iBuffers->Count(); ++i) {
		if ((*iBuffers)[i]->iStatus == CRecordingBuffer::EBeingEmptied)
			return ETrue;
	}
	return EFalse;
}

static TInt SetTimedOut(TAny* aTimedOut) {
	*static_cast<TBool*>(aTimedOut) = ETrue;
	return EFalse;
}

// The sink moves its file position only when a write completes, so the rest of the codec must not overtake a write.
// A failed write never releases its buffer.
void CRecordingInput::WaitForWritesL() {
	if (!IsWriting())
		return;
	TBool isTimedOut = EFalse;
	CPeriodic* timer = CPeriodic::NewL(CActive::EPriorityStandard);
	CleanupStack::PushL(timer);
	timer->Start(KWriteTimeoutUs, KWriteTimeoutUs, TCallBack(SetTimedOut, &isTimedOut));
	TInt error = KErrNone;
	while (!error && !isTimedOut && IsWriting()) {
		User::WaitForAnyRequest();
		CActiveScheduler::RunIfReady(error, CActive::EPriorityIdle);
	}
	CleanupStack::PopAndDestroy(timer);
	User::LeaveIfError(error);
	if (IsWriting())
		User::Leave(KErrTimedOut);
}

void CRecordingInput::BufferToBeEmptied(CBase* aBuffer) {
	if (iState == ERecording || iState == EDraining) {
		iPending = ETrue;
		iCodec->Submit(aBuffer);
	}
}

void CRecordingInput::RequestData() {
	iPending = EFalse;
	if (iState == ERecording)
		iNext(iDevice);
}

void CRecordingInput::OutputReady(CBase* aBuffer) {
	TRAPD(error, iSink->WriteL(aBuffer));
	if (error)
		RecordError(error);
}

void CRecordingInput::RecordError(TInt aError) {
	iPending = EFalse;
	iState = EStopped;
	iStop(iDevice);
	TInputEvent event = { { 0x101f7ea0 }, aError };
	iSink->SendEvent(event);
}

TInt CRecordingInput::SendEvent(const TInputEvent& aEvent) {
	return iSink->SendEvent(aEvent);
}

void CRecordingInput::CopyRatesL(const RArray<TUint>& aRates) {
	iRates.Reset();
	for (TInt i = 0; i < aRates.Count(); ++i)
		User::LeaveIfError(iRates.Append(aRates[i]));
}

void CRecordingInput::SetFormatL(TInt aRate, TInt aChannels, TUint32 aFourCC, const RArray<TUint>& aRates) {
	CopyRatesL(aRates);
	iRate = aRate;
	iChannels = aChannels;
	iFourCC = aFourCC;
}

void CRecordingInput::SetBitRateL(TInt aRate, RArray<TUint>& aRates) {
	iCodec->SetBitRateL(aRate, aRates);
	CopyRatesL(aRates);
}

void CRecordingInput::SetPriority(const TInputPriority& aPriority) {
	iSetPriority(iDevice, aPriority);
}

TInt CRecordingInput::MaxGain() {
	return iMaxGain(iDevice);
}

TInt CRecordingInput::Gain() {
	return iGain(iDevice);
}

void CRecordingInput::SetGain(TInt aGain) {
	iSetGain(iDevice, aGain);
}

TInt64 CRecordingInput::Position() {
	return TInt64(iSamples(iDevice)) * 125;
}

void CRecordingInput::RatesL(RArray<TUint>& aValues) {
	User::LeaveIfError(aValues.Append(8000));
}

void CRecordingInput::ChannelsL(RArray<TUint>& aValues) {
	User::LeaveIfError(aValues.Append(1));
}

void CRecordingInput::FormatsL(RArray<TUint>& aValues) {
	User::LeaveIfError(aValues.Append(0x36315020));
}

void CRecordingInput::SupportedRatesL(RArray<TUint>& aValues) {
	RatesL(aValues);
}

void CRecordingInput::SupportedChannelsL(RArray<TUint>& aValues) {
	ChannelsL(aValues);
}

void CRecordingInput::SupportedFormatsL(RArray<TUint>& aValues) {
	FormatsL(aValues);
}
