#include "input.h"

const TInt KWriteTimeoutUs = 2000000;

class CRecordingInput : public CControllerInput, public MCodecObserver, public MDevSoundObserver {
public:
	void ConstructL(const TMMFPrioritySettings& aPriority, MInputSink& aSink, CBase* aDevice);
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
	void SetPriority(const TMMFPrioritySettings& aPriority);

private:
	void InitializeComplete(TInt aError);
	void ToneFinished(TInt) {}
	void BufferToBeFilled(CMMFBuffer*) {}
	void PlayError(TInt) {}
	void BufferToBeEmptied(CMMFBuffer* aBuffer);
	void RecordError(TInt aError);
	void ConvertError(TInt) {}
	void DeviceMessage(TUid, const TDesC8&) {}
	void SendEventToClient(const TMMFEvent& aEvent);
	TInt SendEvent(const TMMFEvent& aEvent);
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
	CMMFDevSound* iDevice;
	RPointerArray<CRecordingBuffer>* iBuffers;
	TInt iRate;
	TInt iChannels;
	TUint32 iFourCC;
	RArray<TUint> iRates;
};

extern "C" EXPORT_C CRecordingInput* NewRecordingInputL(
	const TMMFPrioritySettings& aPriority,
	MInputSink& aSink,
	CBase* aDevice
) {
	CRecordingInput* input = new (ELeave) CRecordingInput;
	CleanupStack::PushL(input);
	input->ConstructL(aPriority, aSink, aDevice);
	CleanupStack::Pop(input);
	return input;
}

void CRecordingInput::ConstructL(const TMMFPrioritySettings&, MInputSink& aSink, CBase* aDevice) {
	iDevice = static_cast<CMMFDevSound*>(aDevice);
	iSink = &aSink;
}

CRecordingInput::~CRecordingInput() {
	iState = EStopped;
	if (iDevice)
		iDevice->Stop();
	delete iCodec;
	iRates.Close();
}

void CRecordingInput::SetCodec(CRecordCodec* aCodec) {
	iCodec = aCodec;
	iCodec->SetDevice(iDevice);
	iCodec->SetObserver(*this);
}

void CRecordingInput::PrimeL() {
	if (!iCodec)
		User::Leave(KErrNotReady);
	iDevice->InitializeL(*this, iCodec->IsEncoded() ? iFourCC : KPcm16, EMMFStateRecording);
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
	TMMFCapabilities config = { ERate8000Hz, KEncodingPcm16, 1, 0 };
	iDevice->SetConfigL(config);
	iDevice->RecordInitL();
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
			iDevice->Stop();
			User::Leave(error);
		}
	}
	if (iState == EDraining) {
		iDevice->Pause();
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
	iDevice->Stop();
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

void CRecordingInput::BufferToBeEmptied(CMMFBuffer* aBuffer) {
	if (iState == ERecording || iState == EDraining) {
		iPending = ETrue;
		iCodec->Submit(aBuffer);
	}
}

void CRecordingInput::RequestData() {
	iPending = EFalse;
	if (iState == ERecording)
		iDevice->RecordData();
}

void CRecordingInput::OutputReady(CBase* aBuffer) {
	TRAPD(error, iSink->WriteL(aBuffer));
	if (error)
		RecordError(error);
}

void CRecordingInput::RecordError(TInt aError) {
	iPending = EFalse;
	iState = EStopped;
	iDevice->Stop();
	TMMFEvent event = { { KMMFEventCategoryPlaybackComplete }, aError, 0 };
	iSink->SendEvent(event);
}

TInt CRecordingInput::SendEvent(const TMMFEvent& aEvent) {
	return iSink->SendEvent(aEvent);
}

void CRecordingInput::SendEventToClient(const TMMFEvent& aEvent) {
	iSink->SendEvent(aEvent);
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

void CRecordingInput::SetPriority(const TMMFPrioritySettings& aPriority) {
	iDevice->SetPrioritySettings(aPriority);
}

TInt CRecordingInput::MaxGain() {
	return iDevice->MaxGain();
}

TInt CRecordingInput::Gain() {
	return iDevice->Gain();
}

void CRecordingInput::SetGain(TInt aGain) {
	iDevice->SetGain(aGain);
}

TInt64 CRecordingInput::Position() {
	return TInt64(iDevice->SamplesRecorded()) * 125;
}

void CRecordingInput::RatesL(RArray<TUint>& aValues) {
	User::LeaveIfError(aValues.Append(8000));
}

void CRecordingInput::ChannelsL(RArray<TUint>& aValues) {
	User::LeaveIfError(aValues.Append(1));
}

void CRecordingInput::FormatsL(RArray<TUint>& aValues) {
	User::LeaveIfError(aValues.Append(KPcm16));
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
