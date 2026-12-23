#include <e32base.h>
#include <e32debug.h>

const TInt KMaxClients = 16;
const TInt KPeriod = 800;
const TInt KPlaying = 1;

typedef void (*TCommand)(CBase*);

class TStream {
public:
	virtual void InitializeComplete(TInt aError) {
		iError = aError;
		CActiveScheduler::Stop();
	}
	virtual void ToneFinished(TInt) {}
	virtual void BufferToBeFilled(TAny* aBuffer) {
		// E50 CMMFDescriptorBuffer::Data, vtable 0xf8b16e48, slot 8.
		typedef TDes8& (*TData)(TAny*);
		TData data = (*reinterpret_cast<TData**>(aBuffer))[8];
		TDes8& buffer = data(aBuffer);
		TInt bytes = buffer.MaxLength();
		if (!iBlocks++)
			RDebug::Print(_L("Fill %d %d %u"), iId, bytes, User::NTickCount());
		buffer.SetLength(bytes);
		TInt16* samples = reinterpret_cast<TInt16*>(const_cast<TUint8*>(buffer.Ptr()));
		for (TInt i = 0; i < bytes / 2; ++i) {
			samples[i] = iSine[iPhase];
			iPhase += 71 + 10 * iId;
			if (iPhase >= KPeriod)
				iPhase -= KPeriod;
		}
		iSubmit(iDevice);
	}
	virtual void PlayError(TInt aError) {
		iError = aError;
		RDebug::Print(_L("PlayError %d %d %u"), iId, aError, User::NTickCount());
	}
	virtual void BufferToBeEmptied(TAny*) {}
	virtual void RecordError(TInt) {}
	virtual void ConvertError(TInt) {}
	virtual void DeviceMessage(TUid, const TDesC8&) {}
	virtual void SendEventToClient(const TAny*) {}

	TCommand iSubmit;
	CBase* iDevice;
	const TInt16* iSine;
	TInt iId;
	TInt iPhase;
	TInt iBlocks;
	TInt iError;
};

static TInt Finish(TAny*) {
	CActiveScheduler::Stop();
	return 0;
}

static void RunFor(CPeriodic& aTimer, TInt aUs) {
	aTimer.Start(aUs, aUs, TCallBack(Finish, NULL));
	CActiveScheduler::Start();
	aTimer.Cancel();
}

static void CheckL() {
	RLibrary dll;
	User::LeaveIfError(dll.Load(_L("MMFDevSound.dll")));
	CleanupClosePushL(dll);
	typedef CBase* (*TNew)();
	typedef void (*TInit)(CBase*, TStream&, TInt);
	typedef TInt (*TMaxVolume)(CBase*);
	typedef void (*TSetVolume)(CBase*, TInt);
	TNew create = reinterpret_cast<TNew>(dll.Lookup(27));
	TInit init = reinterpret_cast<TInit>(dll.Lookup(6));
	TCommand play = reinterpret_cast<TCommand>(dll.Lookup(35));
	TCommand stop = reinterpret_cast<TCommand>(dll.Lookup(28));
	TCommand submit = reinterpret_cast<TCommand>(dll.Lookup(33));
	TMaxVolume maximum = reinterpret_cast<TMaxVolume>(dll.Lookup(34));
	TSetVolume volume = reinterpret_cast<TSetVolume>(dll.Lookup(37));
	if (!create || !init || !play || !stop || !submit || !maximum || !volume)
		User::Leave(KErrNotSupported);

	TInt16 sine[KPeriod];
	TInt x = 1 << 20;
	TInt y = 0;
	for (TInt i = 0; i < KPeriod; ++i) {
		sine[i] = (y * 600) >> 20;
		x -= (y * 515) >> 16;
		y += (x * 515) >> 16;
	}

	CPeriodic* timer = CPeriodic::NewL(CActive::EPriorityHigh);
	CleanupStack::PushL(timer);
	const TInt counts[] = { 1, 3, 4, 5, 6, 8, 16, 6, 5, 6 };
	for (TInt trial = 0; trial < TInt(sizeof(counts) / sizeof(counts[0])); ++trial) {
		TStream streams[KMaxClients] = {};
		TInt count = counts[trial];
		TBool reverse = trial == 7;
		TBool replace = trial == 8;
		RDebug::Print(_L("Trial %d %d %u"), trial, count, User::NTickCount());
		for (TInt i = 0; i < count + replace; ++i) {
			if (i == count) {
				RunFor(*timer, 5000000);
				stop(streams[0].iDevice);
				RDebug::Print(_L("Released 0 %u"), User::NTickCount());
			}
			TInt id = reverse ? count - 1 - i : i;
			TStream& stream = streams[id];
			stream.iId = id;
			stream.iSine = sine;
			stream.iSubmit = submit;
			stream.iDevice = create();
			CleanupStack::PushL(stream.iDevice);
			stream.iError = KErrTimedOut;
			init(stream.iDevice, stream, KPlaying);
			RunFor(*timer, 5000000);
			User::LeaveIfError(stream.iError);
			volume(stream.iDevice, maximum(stream.iDevice));
			if (trial == 9 && id == 4)
				continue;
			if (trial == 9 && id == 5) {
				RunFor(*timer, 1000000);
				for (TInt active = 0; active < 4; ++active)
					if (!streams[active].iBlocks || streams[active].iError)
						User::Leave(KErrCorrupt);
				play(streams[4].iDevice);
				play(streams[5].iDevice);
				RDebug::Print(_L("Started 4 %u"), User::NTickCount());
			} else {
				play(stream.iDevice);
			}
			RDebug::Print(_L("Started %d %u"), id, User::NTickCount());
			if (reverse)
				RunFor(*timer, 400000);
		}
		RunFor(*timer, 5000000);
		for (TInt i = count + replace - 1; i >= 0; --i) {
			TInt id = reverse ? count - 1 - i : i;
			TStream& stream = streams[id];
			if (stream.iBlocks && !(replace && id == 0))
				stop(stream.iDevice);
			RDebug::Print(_L("Done %d %d %d %u"), id, stream.iError, stream.iBlocks, User::NTickCount());
			CleanupStack::PopAndDestroy(stream.iDevice);
		}
		User::After(400000);
	}
	CleanupStack::PopAndDestroy(2);
}

GLDEF_C TInt E32Main() {
	CTrapCleanup* cleanup = CTrapCleanup::New();
	if (!cleanup)
		return KErrNoMemory;
	CActiveScheduler scheduler;
	CActiveScheduler::Install(&scheduler);
	TRAPD(r, CheckL());
	CActiveScheduler::Install(NULL);
	delete cleanup;
	RDebug::Print(_L("Streams regression result %d"), r);
	return r;
}
