#include <e32debug.h>
#include <e32property.h>
#include <e32svr.h>
#include <u32hal.h>
#include <drivers/slider.h>

const TInt KKeyguardRetries = 3;
const TInt KRetryDelayUs = 100000;
const TUid KPSUidUikon = {0x101F8773};
const TUint32 KUikFlipStatus = 3;
const TUid KAknKeyLockNotifierUid = {0x100059B0};

enum TKeyLockNotifierReason {
	ELockEnabled,
	ELockDisabled,
	EInquire = 4
};

struct TKeyLockParams {
	TKeyLockNotifierReason iReason;
	TBool iEnabled;
};

// RAknKeyLock (RM-170 AVKON ordinals 90-92) sends a 12-byte request with a signature and gets an 8-byte inquiry reply.
// Its functions drop the error of a busy notifier, so a caller cannot retry.
struct TKeyLockMessage {
	TInt iSignature;
	TKeyLockParams iParams;
};

__ASSERT_COMPILE(sizeof(TKeyLockMessage) == 12);
__ASSERT_COMPILE(sizeof(TKeyLockParams) == 8);

static TInt SetKeyguard(TBool aLock) {
	RNotifier notifier;
	TInt r = notifier.Connect();
	if (r != KErrNone)
		return r;

	TPckgBuf<TKeyLockMessage> message;
	message().iSignature = 'a' * 'k' * 'n';
	message().iParams.iReason = EInquire;
	message().iParams.iEnabled = EFalse;
	TPckgBuf<TKeyLockParams> reply;
	reply.FillZ();
	r = notifier.StartNotifier(KAknKeyLockNotifierUid, message, reply);
	if (r == KErrNone)
		notifier.CancelNotifier(KAknKeyLockNotifierUid);
	if (r == KErrNone && reply.Length() != sizeof(TKeyLockParams))
		r = KErrCorrupt;
	if (r == KErrNone && aLock != reply().iEnabled) {
		message().iParams.iReason = aLock ? ELockEnabled : ELockDisabled;
		TRequestStatus status;
		notifier.StartNotifierAndGetResponse(status, KAknKeyLockNotifierUid, message, message);
		User::WaitForRequest(status);
		r = status.Int();
		if (r == KErrNone)
			notifier.CancelNotifier(KAknKeyLockNotifierUid);
	}
	notifier.Close();
	return r;
}

static TInt ApplySlider(RProperty& aFlip, TUint32& aApplied) {
	TInt position;
	TInt r = aFlip.Get(position);
	if (r != KErrNone)
		return r;
	TUint32 state;
	r = UserSvr::HalFunction(EHalGroupKeyboard, KKeyboardHalSliderState, &state, NULL);
	if (r != KErrNone)
		return r;
	TBool open = state & KSliderOpen;
	if (state == aApplied || open != position)
		return KErrNone;

	r = SetKeyguard(!open);
	if (r == KErrNone)
		aApplied = state;
	return r;
}

static TBool WaitForChange(TRequestStatus& aChange, RTimer& aTimer, TBool aRetry) {
	if (!aRetry) {
		User::WaitForRequest(aChange);
		return ETrue;
	}

	TRequestStatus timeout;
	aTimer.After(timeout, KRetryDelayUs);
	User::WaitForRequest(aChange, timeout);
	if (aChange == KRequestPending)
		return EFalse;
	aTimer.Cancel();
	User::WaitForRequest(timeout);
	return ETrue;
}

static TInt WatchSlider(RProperty& aFlip, TUint32 aApplied) {
	RTimer timer;
	TInt r = timer.CreateLocal();
	if (r != KErrNone)
		return r;

	TInt retries = 0;
	TRequestStatus change;
	aFlip.Subscribe(change);
	for (;;) {
		if (WaitForChange(change, timer, retries != 0)) {
			retries = 0;
			r = change.Int();
			if (r != KErrNone)
				break;
			aFlip.Subscribe(change);
		}

		r = ApplySlider(aFlip, aApplied);
		TBool transient = r == KErrNotReady || r == KErrInUse || r == KErrAlreadyExists || r == KErrServerBusy ||
			r == KErrServerTerminated;
		if (transient && retries < KKeyguardRetries) {
			++retries;
			continue;
		}
		retries = 0;
		if (r != KErrNone)
			RDebug::Printf("Slider: keyguard update failed (%d)", r);
	}
	timer.Close();
	return r;
}

GLDEF_C TInt E32Main() {
	TUint32 state;
	TInt r = UserSvr::HalFunction(EHalGroupKeyboard, KKeyboardHalSliderState, &state, NULL);
	if (r == KErrNotSupported)
		return KErrNone;
	if (r != KErrNone)
		return r;

	RProperty flip;
	r = flip.Attach(KPSUidUikon, KUikFlipStatus);
	if (r != KErrNone)
		return r;
	r = WatchSlider(flip, state);
	flip.Close();
	return r;
}
