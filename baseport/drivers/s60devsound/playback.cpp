#include "playback.h"

const TUint32 KPlaybackServerSid = 0x7f887603;

TInt RPlayback::Open(TInt aRate, TInt aChannels, TBool aPrebuffer) {
	TInt r = Connect();
	if (r != KErrNone)
		return r;
	r = SendReceive(EConfigure, TIpcArgs(aRate, aChannels, aPrebuffer));
	if (r != KErrNone)
		Close();
	return r;
}

TInt RPlayback::Connect() {
	TSecurityPolicy host(TSecureId(KPlaybackServerSid), ECapabilityProtServ);
	TInt r = CreateSession(KMixerName, TVersion(), 3, EIpcSession_Unsharable, &host);
	if (r != KErrNotFound && r != KErrServerTerminated)
		return r;
	RProcess worker;
	r = worker.Create(_L("Z:\\sys\\bin\\simbaplayback.exe"), KNullDesC);
	if (r != KErrNone)
		return r;
	TRequestStatus ready;
	worker.Rendezvous(ready);
	worker.Resume();
	User::WaitForRequest(ready);
	worker.Close();
	if (ready.Int() != KErrNone && ready.Int() != KErrAlreadyExists)
		return ready.Int();
	return CreateSession(KMixerName, TVersion(), 3, EIpcSession_Unsharable, &host);
}

void RPlayback::ReserveToneL(TBool aFinite, TRequestStatus& aStatus) {
	User::LeaveIfError(Connect());
	SendReceive(EReserveTone, TIpcArgs(aFinite), aStatus);
}

void RPlayback::ReserveCaptureL(TRequestStatus& aStatus) {
	User::LeaveIfError(Connect());
	SendReceive(EReserveCapture, TIpcArgs(), aStatus);
}

void RPlayback::Submit(const TDesC8& aSamples, TBool aLast, TRequestStatus& aStatus) {
	SendReceive(EQueue, TIpcArgs(&aSamples, aLast), aStatus);
}

TInt RPlayback::SamplesPlayed() {
	TPckgBuf<TInt> samples;
	TInt r = SendReceive(EPosition, TIpcArgs(&samples));
	return r == KErrNone ? samples() : r;
}

TInt RPlayback::Pause(TBool aPaused) {
	return SendReceive(EPause, TIpcArgs(aPaused));
}

TInt RPlayback::SetGain(TInt aVolume, TInt aLeft) {
	return SendReceive(EGain, TIpcArgs(aVolume, aLeft));
}

void RPlayback::WaitForDrain(TRequestStatus& aStatus) {
	SendReceive(EWaitForDrain, TIpcArgs(), aStatus);
}

void RPlayback::OpenMediaEffectL(TDes8& aState, TEffectType aType) {
	if (!Handle())
		User::LeaveIfError(Connect());
	User::LeaveIfError(SendReceive(EOpenMediaEffect, TIpcArgs(&aState, aType)));
}

void RPlayback::SetMediaEffectL(const TMediaEffect& aState) {
	TPckgC<TMediaEffect> packet(aState);
	User::LeaveIfError(SendReceive(ESetMediaEffect, TIpcArgs(&packet)));
}

void RPlayback::WatchMediaEffect(TDes8& aChange, TRequestStatus& aStatus) {
	SendReceive(EWatchMediaEffect, TIpcArgs(&aChange), aStatus);
}

void RPlayback::CancelMediaEffect() {
	SendReceive(ECancelMediaEffect, TIpcArgs());
}

void RPlayback::Stop() {
	SendReceive(ERemove, TIpcArgs());
}
