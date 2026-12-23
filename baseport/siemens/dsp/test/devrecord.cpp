#include <e32base.h>
#include <e32debug.h>
#include <e32svr.h>
#include <u32hal.h>
#include "../../../drivers/s60devsound/input.h"

typedef void (*TCommand)(CBase*);

class TRecorder {
public:
	virtual void InitializeComplete(TInt aError) {
		iError = aError;
		CActiveScheduler::Stop();
	}
	virtual void ToneFinished(TInt) {}
	virtual void BufferToBeFilled(TAny* aBuffer) {
		typedef TDes8& (*TData)(TAny*);
		TData data = (*reinterpret_cast<TData**>(aBuffer))[8];
		if (iReplay.Length()) {
			TInt bytes = Min(83, iReplay.Length());
			data(aBuffer).Copy(iReplay.Left(bytes));
			iReplay.Set(iReplay.Mid(bytes));
		} else {
			data(aBuffer).FillZ(1600);
		}
		static_cast<TInt*>(aBuffer)[9] = !iReplay.Length();
		iSubmit(iDevice);
	}
	virtual void PlayError(TInt aError) {
		iError = aError;
		CActiveScheduler::Stop();
	}
	virtual void BufferToBeEmptied(TAny* aBuffer) {
		typedef TDes8& (*TData)(TAny*);
		TData data = (*reinterpret_cast<TData**>(aBuffer))[8];
		TDes8& buffer = data(aBuffer);
		if (static_cast<TInt*>(aBuffer)[9]) {
			if (iLast || !iPausing || buffer.Length())
				iError = KErrCorrupt;
			iLast = ETrue;
			return;
		}
		if (iHold) {
			CActiveScheduler::Stop();
			return;
		}
		if (iExitDuringRead) {
			iNext(iDevice);
			User::Exit(KErrNone);
		}
		if (!iSamples)
			RDebug::Print(_L("Mic started %d"), iMode);
		if (iMode >= 0) {
			static const TInt sizes[] = { 13, 14, 16, 18, 20, 21, 27, 32 };
			if (buffer.Length() != sizes[iMode] || buffer[0] != ((iMode << 3) | 4)) {
				RecordError(KErrCorrupt);
				return;
			}
			if (iMode == 1)
				iClip.Append(buffer);
			TBuf<64> hex;
			for (TInt i = 0; i < buffer.Length(); ++i)
				hex.AppendNumFixedWidth(buffer[i], EHex, 2);
			if (!iSlow)
				RDebug::Print(_L("AMR %d %S"), iMode, &hex);
			iSamples += 160;
		} else {
			if (buffer.Length() != 2560) {
				RecordError(KErrCorrupt);
				return;
			}
			const TInt16* samples = reinterpret_cast<const TInt16*>(buffer.Ptr());
			TInt mean = 0;
			for (TInt i = 320; i < 1280; ++i)
				mean += samples[i];
			mean /= 960;
			TInt rising = 0;
			TInt peak = 0;
			for (TInt i = 320; i < 1280; ++i) {
				if (samples[i - 1] < mean && samples[i] >= mean)
					++rising;
				peak = Max(peak, Abs(samples[i] - mean));
			}
			RDebug::Print(_L("PCM peak %d periods %d"), peak, rising);
			if (iSamples >= 2560 && (Abs(rising - 120) > 2 || peak < 40 || peak >= 32767)) {
				RecordError(KErrCorrupt);
				return;
			}
			iSamples += 1280;
		}
		if (iDelay && iSamples == 160)
			User::After(iDelay);
		TInt target = iSlow && !iDelay ? 160 : (iMode >= 0 ? 5120 : 6400);
		if (iSamples < target) {
			iNext(iDevice);
			return;
		}
		if (iSlow)
			User::After(90000);
		iPausing = ETrue;
		iPause(iDevice);
		iPausing = EFalse;
		if (!iLast)
			iError = KErrCorrupt;
		CActiveScheduler::Stop();
	}
	virtual void RecordError(TInt aError) {
		iError = aError;
		CActiveScheduler::Stop();
	}
	virtual void ConvertError(TInt) {}
	virtual void DeviceMessage(TUid, const TDesC8&) {}
	virtual void SendEventToClient(const TAny*) {}
	TInt iError;
	TInt iSamples;
	TInt iMode;
	TBool iHold;
	TBool iExitDuringRead;
	TBool iSlow;
	TInt iDelay;
	TBool iPausing;
	TBool iLast;
	TBuf8<448> iClip;
	TPtrC8 iReplay;
	TCommand iSubmit;
	TCommand iPause;
	TCommand iNext;
	CBase* iDevice;
};

class CSpeechEncoder : public CBase {
public:
	virtual TInt GetSupportedBitrates(RArray<TUint>& aRates) = 0;
	virtual TInt SetBitrate(TUint aRate) = 0;
	virtual TInt GetBitrate(TUint& aRate) = 0;
};

static void CheckSpeechL(RLibrary& aLibrary, CBase* aDevice, TInt aMode) {
	typedef CSpeechEncoder* (*TInterface)(CBase*, TUid);
	TInterface get = reinterpret_cast<TInterface>(aLibrary.Lookup(14));
	CSpeechEncoder* encoder = get(aDevice, TUid::Uid(0x10207ab2));
	if (!encoder)
		User::Leave(KErrNotSupported);
	CleanupStack::PushL(encoder);
	RArray<TUint> rates;
	CleanupClosePushL(rates);
	User::LeaveIfError(encoder->GetSupportedBitrates(rates));
	static const TUint expected[] = { 4750, 5150, 5900, 6700, 7400, 7950, 10200, 12200 };
	if (rates.Count() != 8 || rates[aMode] != expected[aMode])
		User::Leave(KErrCorrupt);
	User::LeaveIfError(encoder->SetBitrate(expected[aMode]));
	if (encoder->SetBitrate(12345) != KErrNotSupported)
		User::Leave(KErrCorrupt);
	TUint rate = 0;
	User::LeaveIfError(encoder->GetBitrate(rate));
	if (rate != expected[aMode])
		User::Leave(KErrCorrupt);
	CleanupStack::PopAndDestroy(2);
}

class CDrainProbe : public CRecordCodec, public MInputSink {
public:
	void SetDevice(CBase*) {}
	void SetObserver(MCodecObserver& aObserver) { iObserver = &aObserver; }
	void SetBuffers(RPointerArray<CRecordingBuffer>& aBuffers) {
		iBuffers = &aBuffers;
		iLast = EFalse;
	}
	RPointerArray<CRecordingBuffer>* iBuffers;
	void PrepareL() {}
	void ConfigureL(TInt, TInt, TInt, TInt, RArray<TUint>&) {}
	void SetBitRateL(TInt, RArray<TUint>&) {}
	TBool IsEncoded() const { return EFalse; }
	void Submit(CBase* aBuffer) {
		iLast = reinterpret_cast<TInt*>(aBuffer)[9];
		if (!iLast)
			CActiveScheduler::Stop();
	}
	void ProcessL() {
		if (iPass == 0)
			User::Leave(KErrDiskFull);
		iObserver->RequestData();
	}
	void StopL() {
		if (!iLast)
			User::Leave(KErrCorrupt);
		if (iPass == 1)
			User::Leave(KErrDiskFull);
	}
	void WriteL(CBase*) {}
	void BufferEmptied(CBase*) {}
	TInt SendEvent(const TInputEvent& aEvent) {
		iError = aEvent.iError;
		return KErrNone;
	}
	void RunL() {}
	void DoCancel() {}
	TInt iPass;
	TInt iError;
	TBool iLast;
	MCodecObserver* iObserver;
};

static TInt DrainTimeout(TAny* aProbe) {
	static_cast<CDrainProbe*>(aProbe)->iError = KErrTimedOut;
	CActiveScheduler::Stop();
	return 0;
}

static void CheckDrainL(CBase* aDevice) {
	RLibrary dll;
	User::LeaveIfError(dll.Load(_L("DevSoundAudioInput.dll")));
	CleanupClosePushL(dll);
	TNewRecordingInput create = reinterpret_cast<TNewRecordingInput>(dll.Lookup(11));
	if (!create)
		User::Leave(KErrNotSupported);
	RPointerArray<CRecordingBuffer> buffers;
	CleanupClosePushL(buffers);
	CDrainProbe* probe = new (ELeave) CDrainProbe;
	CleanupStack::PushL(probe);
	TInputPriority priority = {};
	CControllerInput* input = create(priority, *probe, aDevice);
	CleanupStack::Pop(probe);
	CleanupStack::PushL(input);
	input->SetCodec(probe);
	CPeriodic* timer = CPeriodic::NewL(CActive::EPriorityHigh);
	CleanupStack::PushL(timer);
	for (TInt pass = 0; pass < 3; ++pass) {
		probe->iPass = pass;
		input->PrimeL();
		probe->iBuffers = NULL;
		input->RecordL(buffers);
		if (probe->iBuffers != &buffers)
			User::Leave(KErrCorrupt);
		timer->Start(3000000, 3000000, TCallBack(DrainTimeout, probe));
		CActiveScheduler::Start();
		timer->Cancel();
		User::LeaveIfError(probe->iError);
		TRAPD(error, input->StopL());
		RDebug::Print(_L("Drain %d error %d last %d"), pass, error, probe->iLast);
		if (error != (pass < 2 ? KErrDiskFull : KErrNone))
			User::Leave(KErrCorrupt);
	}
	RDebug::Print(_L("Recording input recovered after two failed drains"));
	CleanupStack::PopAndDestroy(4);
}

_LIT(KExitCapture, "capture");

class RCaptureProbe : public RSessionBase {
public:
	void CheckBufferL() {
		TBuf8<104> settings;
		settings.FillZ(104);
		settings[0] = 3;
		User::LeaveIfError(SendReceive(0, TIpcArgs(0, &settings)));
		TPtr8 invalid(NULL, 0, 16);
		TRequestStatus pending;
		SendReceive(19, TIpcArgs(0, 0, &invalid), pending);
		TInt result = SendReceive(26, TIpcArgs());
		if (result)
			SendReceive(20, TIpcArgs());
		User::WaitForRequest(pending);
		User::LeaveIfError(result);
		if (pending != KErrBadDescriptor)
			User::Leave(KErrCorrupt);
		TBuf8<16> event;
		TInt handle = SendReceive(19, TIpcArgs(0, 0, &event));
		User::LeaveIfError(handle);
		RChunk chunk;
		chunk.SetHandle(handle);
		chunk.Close();
		TPckgBuf<TInt> samples;
		User::LeaveIfError(SendReceive(43, TIpcArgs(0, 0, &samples)));
		if (!handle || event.Length() != 16 || event[12] != 1 || samples() != 1280)
			User::Leave(KErrCorrupt);
		User::LeaveIfError(SendReceive(29, TIpcArgs()));
	}
};

static void CheckBufferL() {
	RLibrary dll;
	User::LeaveIfError(dll.Load(_L("MMFAudioServerProxy.dll")));
	CleanupClosePushL(dll);
	typedef TInt (*TOpen)(RSessionBase*);
	TOpen connect = reinterpret_cast<TOpen>(dll.Lookup(3));
	TOpen open = reinterpret_cast<TOpen>(dll.Lookup(2));
	if (!connect || !open)
		User::Leave(KErrNotSupported);
	RSessionBase host;
	User::LeaveIfError(connect(&host));
	CleanupClosePushL(host);
	RCaptureProbe session;
	TInt handle = open(&host);
	User::LeaveIfError(handle);
	session.SetHandle(handle);
	CleanupClosePushL(session);
	session.CheckBufferL();
	CleanupStack::PopAndDestroy(3);
}

static void CheckL(TBool aChild) {
	if (!aChild) {
		RProcess child;
		User::LeaveIfError(child.Create(_L("Z:\\sys\\bin\\sysstart.exe"), KExitCapture));
		CleanupClosePushL(child);
		TRequestStatus exited;
		child.Logon(exited);
		child.Resume();
		User::WaitForRequest(exited);
		if (child.ExitType() != EExitKill || exited.Int())
			User::Leave(KErrCorrupt);
		CleanupStack::PopAndDestroy(&child);
		CheckBufferL();
	}
	RLibrary dll;
	User::LeaveIfError(dll.Load(_L("MMFDevSound.dll")));
	CleanupClosePushL(dll);
	typedef CBase* (*TNew)();
	typedef void (*TInit)(CBase*, TRecorder&, TInt);
	typedef TInt (*TGet)(CBase*);
	TNew create = reinterpret_cast<TNew>(dll.Lookup(27));
	TInit init = reinterpret_cast<TInit>(dll.Lookup(6));
	TCommand start = reinterpret_cast<TCommand>(dll.Lookup(7));
	TCommand stop = reinterpret_cast<TCommand>(dll.Lookup(28));
	TGet recorded = reinterpret_cast<TGet>(dll.Lookup(17));
	typedef void (*TInitCodec)(CBase*, TRecorder&, TUint32, TInt);
	TInitCodec codec = reinterpret_cast<TInitCodec>(dll.Lookup(5));
	TCommand pause = reinterpret_cast<TCommand>(dll.Lookup(29));
	TCommand next = reinterpret_cast<TCommand>(dll.Lookup(2));
	if (!create || !init || !start || !stop || !recorded || !next || !pause || !codec)
		User::Leave(KErrNotSupported);
	CBase* device = create();
	CleanupStack::PushL(device);
	TRecorder observer = TRecorder();
	observer.iSubmit = reinterpret_cast<TCommand>(dll.Lookup(33));
	TCommand play = reinterpret_cast<TCommand>(dll.Lookup(35));
	TGet played = reinterpret_cast<TGet>(dll.Lookup(10));
	if (!observer.iSubmit || !play || !played)
		User::Leave(KErrNotSupported);
	observer.iNext = next;
	observer.iPause = pause;
	observer.iDevice = device;
	if (aChild) {
		init(device, observer, 3);
		CActiveScheduler::Start();
		User::LeaveIfError(observer.iError);
		observer.iHold = ETrue;
		start(device);
		CActiveScheduler::Start();
		User::LeaveIfError(observer.iError);
		next(device);
		stop(device);
		RDebug::Print(_L("Capture stopped with pending read"));
		observer.iHold = EFalse;
		observer.iExitDuringRead = ETrue;
	} else {
		for (TInt pass = 0; pass < 2; ++pass) {
			init(device, observer, 3);
			CActiveScheduler::Start();
			User::LeaveIfError(observer.iError);
			start(device);
			if (pass) {
				observer.iPausing = ETrue;
				pause(device);
				observer.iPausing = EFalse;
				if (!observer.iLast || observer.iError || recorded(device))
					User::Leave(KErrCorrupt);
			}
			stop(device);
		}
		RDebug::Print(_L("Capture recovered after client exit, Stop and Pause"));

		CBase* output = create();
		CleanupStack::PushL(output);
		TRecorder player = TRecorder();
		player.iSubmit = observer.iSubmit;
		player.iDevice = output;
		init(output, player, 1);
		CActiveScheduler::Start();
		User::LeaveIfError(player.iError);
		init(device, observer, 3);
		CActiveScheduler::Start();
		User::LeaveIfError(observer.iError);
		observer.iHold = ETrue;
		start(device);
		CActiveScheduler::Start();
		observer.iHold = EFalse;
		User::LeaveIfError(observer.iError);
		play(output);
		CActiveScheduler::Start();
		RDebug::Print(_L("Playback during capture %d"), player.iError);
		if (player.iError != KErrInUse || played(output) || recorded(device) != 1280)
			User::Leave(KErrCorrupt);
		stop(output);
		stop(device);
		play(output);
		CActiveScheduler::Start();
		if (player.iError != KErrUnderflow || played(output) != 800)
			User::Leave(KErrCorrupt);
		stop(output);
		CleanupStack::PopAndDestroy(output);
		CBase* recorder = create();
		CleanupStack::PushL(recorder);
		CheckDrainL(recorder);
		CleanupStack::PopAndDestroy(recorder);
	}
	for (TInt pass = 0; pass < 12; ++pass) {
		if (pass == 1 || pass == 2) {
			init(device, observer, 1);
			CActiveScheduler::Start();
			User::LeaveIfError(observer.iError);
			play(device);
			CActiveScheduler::Start();
			if (observer.iError != KErrUnderflow || played(device) != 800)
				User::Leave(KErrCorrupt);
			stop(device);
		}
		observer.iSlow = pass >= 9;
		observer.iDelay = pass == 9 ? 300000 : pass == 10 ? 700000 : 0;
		observer.iMode = observer.iSlow ? 7 : pass - 1;
		observer.iSamples = 0;
		observer.iLast = EFalse;
		if (pass)
			codec(device, observer, 0x524d4120, 3);
		else
			init(device, observer, 3);
		CActiveScheduler::Start();
		User::LeaveIfError(observer.iError);
		if (pass && !observer.iSlow)
			CheckSpeechL(dll, device, observer.iMode);
		start(device);
		CActiveScheduler::Start();
		if (pass == 10) {
			RDebug::Print(_L("AMR overrun %d samples %d"), observer.iError, observer.iSamples);
			if (observer.iError != KErrAbort || observer.iSamples != 25 * 160 || observer.iLast)
				User::Leave(KErrCorrupt);
			stop(device);
			continue;
		}
		User::LeaveIfError(observer.iError);
		TInt samples = recorded(device);
		RDebug::Print(_L("Recorded %d of %d last %d"), samples, observer.iSamples, observer.iLast);
		if (!observer.iLast || samples != observer.iSamples)
			User::Leave(KErrCorrupt);
		if (observer.iSlow && !observer.iDelay) {
			if (samples != 160)
				User::Leave(KErrCorrupt);
		} else if (samples != (pass ? 5120 : 6400)) {
			User::Leave(KErrCorrupt);
		}
		stop(device);
	}

	typedef void (*TSetPriority)(CBase*, const TInputPriority&);
	TSetPriority priority = reinterpret_cast<TSetPriority>(dll.Lookup(25));
	if (!priority)
		User::Leave(KErrNotSupported);
	TInt period;
	User::LeaveIfError(UserSvr::HalFunction(EHalGroupKernel, EKernelHalNTickPeriod, &period, NULL));
	observer.iHold = ETrue;
	for (TInt pass = 0; pass < 3; ++pass) {
		codec(device, observer, 0x524d4120, 3);
		CActiveScheduler::Start();
		User::LeaveIfError(observer.iError);
		TInputPriority profile = { { 80, pass == 2 ? 0x00060001 : 0x00950001, 0, 0 } };
		priority(device, profile);
		TUint32 before = User::NTickCount();
		start(device);
		if (pass == 0) {
			User::After(100000);
			if (recorded(device))
				User::Leave(KErrCorrupt);
		} else {
			CActiveScheduler::Start();
			User::LeaveIfError(observer.iError);
			TInt elapsed = (User::NTickCount() - before) * period;
			RDebug::Print(_L("AMR preference %08x first frame %d us"), profile.iFields[1], elapsed);
			if (recorded(device) != 160 || (pass == 1 ? elapsed < 320000 || elapsed > 500000 : elapsed > 150000))
				User::Leave(KErrCorrupt);
		}
		stop(device);
	}
	observer.iHold = EFalse;
	observer.iReplay.Set(observer.iClip);
	typedef void (*TSet)(CBase*, TInt);
	TSet setVolume = reinterpret_cast<TSet>(dll.Lookup(37));
	if (!setVolume)
		User::Leave(KErrNotSupported);
	codec(device, observer, 0x524d4120, 1);
	CActiveScheduler::Start();
	User::LeaveIfError(observer.iError);
	setVolume(device, 10);
	play(device);
	CActiveScheduler::Start();
	RDebug::Print(_L("AMR replay error %d frames %d"), observer.iError, played(device));
	if (observer.iError != KErrUnderflow || played(device) != 5120)
		User::Leave(KErrCorrupt);
	stop(device);
	CleanupStack::PopAndDestroy(2);
}

GLDEF_C TInt E32Main() {
	CTrapCleanup* cleanup = CTrapCleanup::New();
	if (!cleanup)
		return KErrNoMemory;
	CActiveScheduler scheduler;
	CActiveScheduler::Install(&scheduler);
	TBuf<32> command;
	if (User::CommandLineLength() <= command.MaxLength())
		User::CommandLine(command);
	TBool child = command == KExitCapture;
	TRAPD(r, CheckL(child));
	CActiveScheduler::Install(NULL);
	delete cleanup;
	if (child)
		return r ? r : KErrCorrupt;
	RDebug::Print(_L("DevRecord regression result %d"), r);
	return r;
}
