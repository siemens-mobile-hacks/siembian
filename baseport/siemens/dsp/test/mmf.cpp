#include <e32base.h>
#include <e32debug.h>
#include <e32svr.h>
#include <u32hal.h>

class TMidiObserver {
public:
	virtual void StateChanged(TInt aOld, TInt aNew, const TTimeIntervalMicroSeconds& aTime, TInt aError) {
		RDebug::Print(_L("MMF MIDI state %d -> %d time %d error %d"), aOld, aNew, TInt(aTime.Int64()), aError);
		iError = aError;
		iState = aNew;
		CActiveScheduler::Stop();
	}
	virtual void Tempo(TInt) {}
	virtual void Volume(TInt aChannel, TReal32 aLevel) {
		++iVolumeEvents;
		iVolumeChannel = aChannel;
		Mem::Copy(&iVolumeBits, &aLevel, sizeof(iVolumeBits));
	}
	virtual void Mute(TInt, TBool) {}
	virtual void Sync(const TTimeIntervalMicroSeconds&, TInt64) {}
	virtual void MetaData(TInt, const TTimeIntervalMicroSeconds&) {}
	virtual void Message(const TAny*) {}
	virtual void Polyphony(TInt) {}
	virtual void Instrument(TInt, TInt, TInt) {}
	TInt iError;
	TInt iState;
	TInt iVolumeEvents = 0;
	TInt iVolumeChannel;
	TUint32 iVolumeBits;
};

typedef CBase* (*TNewClient)(TMidiObserver&, TInt, TInt);
typedef void (*TOpenDes)(CBase*, const TDesC8&);
typedef void (*TPlay)(CBase*);
typedef TInt (*TGetInt)(CBase*);
typedef TInt (*TSetPitch)(CBase*, TInt);
typedef void (*TSetLevel)(CBase*, TInt);
typedef TTimeIntervalMicroSeconds (*TGetTime)(CBase*);
typedef void (*TSetTime)(CBase*, const TTimeIntervalMicroSeconds&);
typedef void (*TSetRepeats)(CBase*, TInt, const TTimeIntervalMicroSeconds&);
typedef void (*TOpenFile)(CBase*, const TDesC&);

typedef TInt (*TBankCount)(CBase*, TBool);
typedef TInt (*TBankId)(CBase*, TBool, TInt);
typedef TInt (*TInstrumentCount)(CBase*, TInt, TBool);
typedef TInt (*TInstrumentId)(CBase*, TInt, TBool, TInt);

static void CheckBankL(RLibrary& aDll, CBase* aClient) {
	TBankCount banks = reinterpret_cast<TBankCount>(aDll.Lookup(57));
	TBankId bankId = reinterpret_cast<TBankId>(aDll.Lookup(46));
	TInstrumentCount instruments = reinterpret_cast<TInstrumentCount>(aDll.Lookup(69));
	TInstrumentId instrumentId = reinterpret_cast<TInstrumentId>(aDll.Lookup(59));
	if (!banks || !bankId || !instruments || !instrumentId)
		User::Leave(KErrNotSupported);
	if (banks(aClient, EFalse) != 1 || banks(aClient, ETrue) != 0 || bankId(aClient, EFalse, 0) != 0)
		User::Leave(KErrCorrupt);
	if (instruments(aClient, 0, EFalse) != 128)
		User::Leave(KErrCorrupt);
	for (TInt i = 0; i < 128; ++i) {
		if (instrumentId(aClient, 0, EFalse, i) != i)
			User::Leave(KErrCorrupt);
	}
	TRAPD(r, instruments(aClient, 1, EFalse));
	if (r != KErrNotFound)
		User::Leave(KErrCorrupt);
	RDebug::Print(_L("MMF MIDI bank 0, programs 0-127"));
}

typedef void (*TGetInstrument)(CBase*, TInt, TInt&, TInt&);
typedef void (*TSetInstrument)(CBase*, TInt, TInt, TInt);

static void CheckProgramL(TGetInstrument aGet, CBase* aClient, TInt aChannel, TInt aProgram, TInt aBank) {
	TInt program;
	TInt bank;
	aGet(aClient, aChannel, program, bank);
	RDebug::Print(_L("MMF MIDI channel %d program %d bank %d"), aChannel, program, bank);
	if (program != aProgram || bank != aBank)
		User::Leave(KErrCorrupt);
}

typedef TInt (*TSendMessage)(CBase*, const TDesC8&);
typedef TReal32 (*TChannelVolume)(CBase*, TInt);
typedef TReal32 (*TMaxChannelVolume)(CBase*);

static void CheckLevelL(TChannelVolume aVolume, CBase* aClient, TInt aChannel, TUint32 aExpected) {
	TReal32 level = aVolume(aClient, aChannel);
	TUint32 bits;
	Mem::Copy(&bits, &level, sizeof(bits));
	if (bits != aExpected) {
		RDebug::Print(_L("MMF MIDI channel %d volume %08x expected %08x"), aChannel, bits, aExpected);
		User::Leave(KErrCorrupt);
	}
}

static void CheckMessagesL(RLibrary& aDll, TOpenDes aOpen, TPlay aPlay, TSetTime aStop, TGetTime aPosition) {
	static const TUint8 KSong[] = {
		'M', 'T', 'h', 'd', 0, 0, 0, 6, 0, 0, 0, 1, 0, 100,
		'M', 'T', 'r', 'k', 0, 0, 0, 9,
		0, 0xb2, 7, 64, 0x82, 0x18, 0xff, 0x2f, 0
	};
	typedef CBase* (*TNewClientEx)(TMidiObserver&, TInt, TInt, TBool);
	typedef HBufC* (*TInstrumentName)(CBase*, TInt, TBool, TInt);
	typedef HBufC* (*TPercussionName)(CBase*, TInt, TInt, TBool, TInt);
	TNewClientEx create = reinterpret_cast<TNewClientEx>(aDll.Lookup(90));
	TGetInt state = reinterpret_cast<TGetInt>(aDll.Lookup(75));
	TInstrumentName instrument = reinterpret_cast<TInstrumentName>(aDll.Lookup(58));
	TPercussionName percussion = reinterpret_cast<TPercussionName>(aDll.Lookup(66));
	TSendMessage send = reinterpret_cast<TSendMessage>(aDll.Lookup(4));
	TChannelVolume volume = reinterpret_cast<TChannelVolume>(aDll.Lookup(55));
	TMaxChannelVolume maximum = reinterpret_cast<TMaxChannelVolume>(aDll.Lookup(64));
	TGetInstrument get = reinterpret_cast<TGetInstrument>(aDll.Lookup(8));
	if (!create || !state || !instrument || !percussion || !send || !volume || !maximum || !get)
		User::Leave(KErrNotSupported);
	TMidiObserver observer;
	CBase* client = create(observer, 0, 0, ETrue);
	CleanupStack::PushL(client);
	TPtrC8 file(KSong, sizeof(KSong));
	aOpen(client, file);
	CActiveScheduler::Start();
	User::LeaveIfError(observer.iError);
	if (state(client) != 1 || observer.iState != 1)
		User::Leave(KErrCorrupt);
	TRAPD(programError, delete instrument(client, 0, EFalse, 73));
	TRAPD(keyError, delete percussion(client, 38, 0, EFalse, 0));
	if (programError != KErrNotSupported || keyError != KErrNotSupported)
		User::Leave(KErrCorrupt);
	if (maximum(client) != 0)
		User::Leave(KErrCorrupt);
	CheckLevelL(volume, client, 0, 0xc084de67);
	CheckLevelL(volume, client, 2, 0xc13e7aad);
	_LIT8(KShort, "\x90\x45");
	_LIT8(KPanLeft, "\xb0\x0a\x00");
	_LIT8(KPanRight, "\xb1\x0a\x7f");
	_LIT8(KPrograms, "\xc0\x49\xc0\x00");
	_LIT8(KFull, "\xb0\x07\x7f");
	_LIT8(KFlute, "\x90\x45\x6e");
	_LIT8(KPiano, "\x91\x48\x6e");
	_LIT8(KMute, "\xb0\x07\x00");
	_LIT8(KPianoOff, "\x81\x48\x00");
	_LIT8(KFluteOff, "\x80\x45\x00");
	TRAPD(shortMessage, send(client, KShort));
	if (shortMessage != KErrCorrupt)
		User::Leave(KErrCorrupt);
	if (send(client, KPanLeft) != 3 || send(client, KPanRight) != 3)
		User::Leave(KErrCorrupt);
	aPlay(client);
	CActiveScheduler::Start();
	User::LeaveIfError(observer.iError);
	if (state(client) != 2 || observer.iState != 2)
		User::Leave(KErrCorrupt);
	User::After(300000);
	if (send(client, KPrograms) != 2 || send(client, KFull) != 3)
		User::Leave(KErrCorrupt);
	CheckProgramL(get, client, 0, 73, 15488);
	CheckLevelL(volume, client, 0, 0);
	if (send(client, KFlute) != 3 || send(client, KPiano) != 3)
		User::Leave(KErrCorrupt);
	User::After(160000);
	aStop(client, TTimeIntervalMicroSeconds(0));
	CActiveScheduler::Start();
	User::LeaveIfError(observer.iError);
	if (state(client) != 6 || observer.iState != 6)
		User::Leave(KErrCorrupt);
	if (observer.iVolumeEvents != 1 || observer.iVolumeChannel != 0 || observer.iVolumeBits != 0)
		User::Leave(KErrCorrupt);
	TInt paused = aPosition(client).Int64();
	aPlay(client);
	CActiveScheduler::Start();
	User::LeaveIfError(observer.iError);
	if (state(client) != 2 || observer.iState != 2)
		User::Leave(KErrCorrupt);
	User::After(220000);
	TInt elapsed = aPosition(client).Int64() - paused;
	if (elapsed <= 0 || elapsed > 240000)
		User::Leave(KErrCorrupt);
	User::After(240000 - elapsed);
	if (send(client, KMute) != 3)
		User::Leave(KErrCorrupt);
	CheckLevelL(volume, client, 0, 0xff7fffff);
	CheckLevelL(volume, client, 1, 0xc084de67);
	User::After(300000);
	if (send(client, KPianoOff) != 3 || send(client, KFluteOff) != 3)
		User::Leave(KErrCorrupt);
	CActiveScheduler::Start();
	User::LeaveIfError(observer.iError);
	if (state(client) != 6 || observer.iState != 6)
		User::Leave(KErrCorrupt);
	CheckLevelL(volume, client, 0, 0xc084de67);
	if (observer.iVolumeEvents != 2 || observer.iVolumeChannel != 0 || observer.iVolumeBits != 0xff7fffff)
		User::Leave(KErrCorrupt);
	RDebug::Print(_L("MMF MIDI short messages passed"));
	CleanupStack::PopAndDestroy(client);
}

static void CheckInstrumentsL(RLibrary& aDll, TNewClient aCreate, TOpenDes aOpen, TPlay aPlay) {
	static const TUint8 KSong[] = {
		'M', 'T', 'h', 'd', 0, 0, 0, 6, 0, 0, 0, 1, 0, 100,
		'M', 'T', 'r', 'k', 0, 0, 0, 23,
		0, 0x90, 69, 110, 100, 0x80, 69, 0,
		0, 0x90, 69, 110, 20, 0xc0, 64, 80, 0x80, 69, 0,
		0, 0xff, 0x2f, 0
	};
	TGetInstrument get = reinterpret_cast<TGetInstrument>(aDll.Lookup(8));
	TSetInstrument set = reinterpret_cast<TSetInstrument>(aDll.Lookup(9));
	TSetTime seek = reinterpret_cast<TSetTime>(aDll.Lookup(28));
	if (!get || !set || !seek)
		User::Leave(KErrNotSupported);
	TMidiObserver observer;
	CBase* client = aCreate(observer, 0, 0);
	CleanupStack::PushL(client);
	TPtrC8 file(KSong, sizeof(KSong));
	aOpen(client, file);
	CActiveScheduler::Start();
	User::LeaveIfError(observer.iError);
	CheckProgramL(get, client, 9, 0, 15360);
	seek(client, 950000);
	CheckProgramL(get, client, 0, 64, 15488);
	seek(client, 0);
	set(client, 0, 15488, 73);
	CheckProgramL(get, client, 0, 0, 15488);
	aPlay(client);
	CActiveScheduler::Start();
	User::LeaveIfError(observer.iError);
	User::After(300000);
	CheckProgramL(get, client, 0, 73, 15488);
	set(client, 0, 0, 40);
	TRAPD(missing, set(client, 0, 1, 15));
	if (missing != KErrNotFound)
		User::Leave(KErrCorrupt);
	CheckProgramL(get, client, 0, 40, 0);
	CheckProgramL(get, client, 1, 0, 15488);
	User::After(550000);
	CheckProgramL(get, client, 0, 64, 15488);
	CActiveScheduler::Start();
	User::LeaveIfError(observer.iError);
	CheckProgramL(get, client, 0, 0, 15488);
	CleanupStack::PopAndDestroy(client);
}

static void CheckTempoL(RLibrary& aDll, TNewClient aCreate, TOpenDes aOpen, TPlay aPlay, TGetTime aPosition) {
	static const TUint8 KSong[] = {
		'M', 'T', 'h', 'd', 0, 0, 0, 6, 0, 0, 0, 1, 0, 100,
		'M', 'T', 'r', 'k', 0, 0, 0, 34,
		0, 0xff, 0x51, 3, 9, 0x27, 0xc0, 0, 0x90, 69, 110, 100, 0x80, 69, 0,
		0, 0xff, 0x51, 3, 0x12, 0x4f, 0x80, 0, 0x90, 72, 110, 100, 0x80, 72, 0,
		0, 0xff, 0x2f, 0
	};
	TMidiObserver observer;
	CBase* client = aCreate(observer, 0, 0);
	CleanupStack::PushL(client);
	TPtrC8 file(KSong, sizeof(KSong));
	aOpen(client, file);
	CActiveScheduler::Start();
	User::LeaveIfError(observer.iError);
	TGetInt tempo = reinterpret_cast<TGetInt>(aDll.Lookup(74));
	TSetLevel setTempo = reinterpret_cast<TSetLevel>(aDll.Lookup(44));
	TGetTime duration = reinterpret_cast<TGetTime>(aDll.Lookup(70));
	TSetTime seek = reinterpret_cast<TSetTime>(aDll.Lookup(28));
	TGetInt rate = reinterpret_cast<TGetInt>(aDll.Lookup(53));
	TSetLevel setRate = reinterpret_cast<TSetLevel>(aDll.Lookup(15));
	if (!tempo || !setTempo || !duration || !seek || !rate || !setRate)
		User::Leave(KErrNotSupported);
	if (tempo(client) != 100000000)
		User::Leave(KErrCorrupt);
	TRAPD(low, setTempo(client, 999999));
	if (low != KErrArgument || tempo(client) != 100000000)
		User::Leave(KErrCorrupt);
	setTempo(client, 1000000);
	if (tempo(client) != 4000000)
		User::Leave(KErrCorrupt);
	setTempo(client, KMaxTInt);
	if (tempo(client) != 2048000000)
		User::Leave(KErrCorrupt);
	setTempo(client, 150999999);
	if (tempo(client) != 150000000)
		User::Leave(KErrCorrupt);
	seek(client, 800000);
	if (tempo(client) != 50000000)
		User::Leave(KErrCorrupt);
	seek(client, 0);
	if (tempo(client) != 100000000)
		User::Leave(KErrCorrupt);
	setTempo(client, 200000000);
	if (duration(client).Int64() != 1800000 || rate(client) != 100000)
		User::Leave(KErrCorrupt);
	aPlay(client);
	CActiveScheduler::Start();
	User::LeaveIfError(observer.iError);
	User::After(200000);
	if (tempo(client) != 200000000)
		User::Leave(KErrCorrupt);
	User::After(400000);
	if (tempo(client) != 50000000)
		User::Leave(KErrCorrupt);
	TInt position = aPosition(client).Int64();
	RDebug::Print(_L("MMF MIDI tempo change requested at %d"), position);
	if (position < 600000 || position > 940000)
		User::Leave(KErrCorrupt);
	if (position < 900000)
		User::After(900000 - position);
	setTempo(client, 125000000);
	setRate(client, 160000);
	if (tempo(client) != 125000000 || rate(client) != 160000)
		User::Leave(KErrCorrupt);
	CActiveScheduler::Start();
	User::LeaveIfError(observer.iError);
	if (tempo(client) != 100000000 || rate(client) != 160000)
		User::Leave(KErrCorrupt);
	RDebug::Print(_L("MMF MIDI tempo passed"));
	CleanupStack::PopAndDestroy(client);
}

static void CheckL() {
	RLibrary dll;
	User::LeaveIfError(dll.Load(_L("MidiClient.dll")));
	CleanupClosePushL(dll);
	TNewClient create = reinterpret_cast<TNewClient>(dll.Lookup(31));
	TOpenDes open = reinterpret_cast<TOpenDes>(dll.Lookup(36));
	TPlay play = reinterpret_cast<TPlay>(dll.Lookup(32));
	if (!create || !open || !play)
		User::Leave(KErrNotSupported);
	TMidiObserver observer;
	RDebug::Print(_L("MMF MIDI creating client"));
	CBase* client = create(observer, 0, 0);
	CleanupStack::PushL(client);
	CheckBankL(dll, client);
	RDebug::Print(_L("MMF MIDI opening SMF"));
	static const TUint8 KSong[] = {
		'M', 'T', 'h', 'd', 0, 0, 0, 6, 0, 2, 0, 2, 0xe7, 8,
		'M', 'T', 'r', 'k', 0, 0, 0, 19,
		0, 0xff, 0x51, 3, 0x03, 0xd0, 0x90, 0, 0x90, 69, 110, 80, 0xb0, 7, 0, 0, 0xff, 0x2f, 0,
		'M', 'T', 'r', 'k', 0, 0, 0, 11,
		0, 0x90, 72, 110, 80, 72, 0, 0, 0xff, 0x2f, 0
	};
	TPtrC8 file(KSong, sizeof(KSong));
	open(client, file);
	CActiveScheduler::Start();
	User::LeaveIfError(observer.iError);
	if (observer.iState != 1)
		User::Leave(KErrNotReady);
	TGetInt maxVolume = reinterpret_cast<TGetInt>(dll.Lookup(48));
	TGetInt volume = reinterpret_cast<TGetInt>(dll.Lookup(76));
	TSetLevel setVolume = reinterpret_cast<TSetLevel>(dll.Lookup(1));
	TGetInt balance = reinterpret_cast<TGetInt>(dll.Lookup(51));
	TSetLevel setBalance = reinterpret_cast<TSetLevel>(dll.Lookup(2));
	TGetTime duration = reinterpret_cast<TGetTime>(dll.Lookup(70));
	TGetTime position = reinterpret_cast<TGetTime>(dll.Lookup(71));
	TSetTime seek = reinterpret_cast<TSetTime>(dll.Lookup(28));
	if (!maxVolume || !volume || !setVolume || !balance || !setBalance || !duration || !position || !seek)
		User::Leave(KErrNotSupported);
	if (volume(client) != 9 || maxVolume(client) != 10)
		User::Leave(KErrCorrupt);
	if (balance(client))
		User::Leave(KErrCorrupt);
	setBalance(client, -50);
	if (balance(client) != -50)
		User::Leave(KErrCorrupt);
	setBalance(client, 0);
	setVolume(client, maxVolume(client) / 2);
	if (volume(client) != 5 || duration(client).Int64() != 800000)
		User::Leave(KErrCorrupt);
	play(client);
	CActiveScheduler::Start();
	User::LeaveIfError(observer.iError);
	if (observer.iState != 2)
		User::Leave(KErrNotReady);
	CActiveScheduler::Start();
	User::LeaveIfError(observer.iError);
	if (observer.iState != 1 && observer.iState != 6)
		User::Leave(KErrNotReady);
	if (position(client).Int64())
		User::Leave(KErrCorrupt);
	seek(client, TTimeIntervalMicroSeconds(400000));
	if (position(client).Int64() != 400000)
		User::Leave(KErrCorrupt);
	seek(client, TTimeIntervalMicroSeconds(405000));
	play(client);
	CActiveScheduler::Start();
	User::LeaveIfError(observer.iError);
	CActiveScheduler::Start();
	User::LeaveIfError(observer.iError);
	TPlay close = reinterpret_cast<TPlay>(dll.Lookup(34));
	TOpenFile openFile = reinterpret_cast<TOpenFile>(dll.Lookup(39));
	if (!close || !openFile)
		User::Leave(KErrNotSupported);
	close(client);
	CActiveScheduler::Start();
	User::LeaveIfError(observer.iError);
	if (observer.iState != 5)
		User::Leave(KErrNotReady);
	openFile(client, _L("z:\\resource\\simbatest.mid"));
	CActiveScheduler::Start();
	User::LeaveIfError(observer.iError);
	if (duration(client).Int64() != 500000)
		User::Leave(KErrCorrupt);
	if (observer.iState != 2)
		User::Leave(KErrNotReady);
	setVolume(client, 7);
	CActiveScheduler::Start();
	User::LeaveIfError(observer.iError);
	if (observer.iState != 6 || volume(client) != 7)
		User::Leave(KErrCorrupt);
	TSetTime stop = reinterpret_cast<TSetTime>(dll.Lookup(33));
	TGetInstrument get = reinterpret_cast<TGetInstrument>(dll.Lookup(8));
	TSetInstrument set = reinterpret_cast<TSetInstrument>(dll.Lookup(9));
	if (!stop || !get || !set)
		User::Leave(KErrNotSupported);
	play(client);
	CActiveScheduler::Start();
	User::LeaveIfError(observer.iError);
	User::After(240000);
	set(client, 0, 0, 73);
	User::After(60000);
	stop(client, TTimeIntervalMicroSeconds(0));
	CActiveScheduler::Start();
	User::LeaveIfError(observer.iError);
	TInt64 paused = position(client).Int64();
	RDebug::Print(_L("MMF MIDI stopped at %d"), TInt(paused));
	CheckProgramL(get, client, 0, 73, 0);
	if (paused <= 0 || paused > 320000)
		User::Leave(KErrCorrupt);
	play(client);
	CActiveScheduler::Start();
	User::LeaveIfError(observer.iError);
	CActiveScheduler::Start();
	User::LeaveIfError(observer.iError);
	if (observer.iState != 6 || position(client).Int64())
		User::Leave(KErrCorrupt);
	CheckProgramL(get, client, 0, 0, 15488);
	TSetRepeats repeat = reinterpret_cast<TSetRepeats>(dll.Lookup(3));
	TGetInt repeats = reinterpret_cast<TGetInt>(dll.Lookup(47));
	if (!repeat || !repeats)
		User::Leave(KErrNotSupported);
	TGetInt pitch = reinterpret_cast<TGetInt>(dll.Lookup(73));
	TSetPitch setPitch = reinterpret_cast<TSetPitch>(dll.Lookup(25));
	if (!pitch || !setPitch)
		User::Leave(KErrNotSupported);
	if (pitch(client) || setPitch(client, -2400) != -2400 || setPitch(client, 2400) != 2400)
		User::Leave(KErrCorrupt);
	TRAPD(tooLow, setPitch(client, -2401));
	TRAPD(tooHigh, setPitch(client, 2401));
	if (tooLow != KErrNotSupported || tooHigh != KErrNotSupported || pitch(client) != 2400)
		User::Leave(KErrCorrupt);
	setPitch(client, 0);
	RDebug::Print(_L("MMF MIDI repeat setup"));
	repeat(client, 2, TTimeIntervalMicroSeconds(1500000));
	if (repeats(client) != 2)
		User::Leave(KErrCorrupt);
	play(client);
	CActiveScheduler::Start();
	User::LeaveIfError(observer.iError);
	if (setPitch(client, 300) != 300 || pitch(client) != 300)
		User::Leave(KErrCorrupt);
	User::After(1000000);
	stop(client, TTimeIntervalMicroSeconds(0));
	CActiveScheduler::Start();
	User::LeaveIfError(observer.iError);
	if (observer.iState != 6 || repeats(client) || position(client).Int64())
		User::Leave(KErrCorrupt);
	setPitch(client, 0);
	TInt period;
	User::LeaveIfError(UserSvr::HalFunction(EHalGroupKernel, EKernelHalNTickPeriod, &period, NULL));
	TGetInt rate = reinterpret_cast<TGetInt>(dll.Lookup(53));
	TGetInt minRate = reinterpret_cast<TGetInt>(dll.Lookup(61));
	TGetInt maxRate = reinterpret_cast<TGetInt>(dll.Lookup(60));
	TSetLevel setRate = reinterpret_cast<TSetLevel>(dll.Lookup(15));
	if (!rate || !minRate || !maxRate || !setRate)
		User::Leave(KErrNotSupported);
	if (rate(client) != 100000 || minRate(client) != 100 || maxRate(client) != 1000000)
		User::Leave(KErrCorrupt);
	CheckTempoL(dll, create, open, play, position);
	CheckInstrumentsL(dll, create, open, play);
	CheckMessagesL(dll, open, play, stop, position);
	setRate(client, 50000);
	TRAPD(low, setRate(client, 99));
	TRAPD(high, setRate(client, 1000001));
	if (low != KErrArgument || high != KErrArgument || rate(client) != 50000 || duration(client).Int64() != 500000)
		User::Leave(KErrCorrupt);
	repeat(client, 3, TTimeIntervalMicroSeconds(305000));
	play(client);
	CActiveScheduler::Start();
	User::LeaveIfError(observer.iError);
	User::After(350000);
	TInt slow = position(client).Int64();
	setRate(client, 200000);
	TInt changed = position(client).Int64();
	User::After(90000);
	TInt fast = position(client).Int64();
	RDebug::Print(_L("MMF MIDI rate positions %d -> %d -> %d"), slow, changed, fast);
	if (slow < 60000 || slow > 190000 || Abs(changed - slow) > 20000 || Abs(fast - changed - 180000) > 30000)
		User::Leave(KErrCorrupt);
	CActiveScheduler::Start();
	User::LeaveIfError(observer.iError);
	if (observer.iState != 6 || position(client).Int64() || rate(client) != 200000)
		User::Leave(KErrCorrupt);
	setRate(client, 100000);
	repeat(client, 0, TTimeIntervalMicroSeconds(0));
	TSetTime ramp = reinterpret_cast<TSetTime>(dll.Lookup(10));
	if (!ramp)
		User::Leave(KErrNotSupported);
	ramp(client, TTimeIntervalMicroSeconds(300000));
	play(client);
	CActiveScheduler::Start();
	User::LeaveIfError(observer.iError);
	CActiveScheduler::Start();
	User::LeaveIfError(observer.iError);
	ramp(client, TTimeIntervalMicroSeconds(0));
	play(client);
	CActiveScheduler::Start();
	User::LeaveIfError(observer.iError);
	User::After(280000);
	TInt64 before = position(client).Int64();
	TUint32 stopStart = User::NTickCount();
	stop(client, TTimeIntervalMicroSeconds(150000));
	CActiveScheduler::Start();
	User::LeaveIfError(observer.iError);
	TInt stopTime = (User::NTickCount() - stopStart) * period;
	TInt64 after = position(client).Int64();
	RDebug::Print(_L("MMF MIDI fade in %d us at %d -> %d"), stopTime, TInt(before), TInt(after));
	if (observer.iState != 6 || after <= 0 || Abs(after - before) > 10000 || stopTime < 150000 || stopTime > 230000)
		User::Leave(KErrCorrupt);
	seek(client, TTimeIntervalMicroSeconds(0));
	TInt elapsed[2];
	for (TInt i = 0; i < 2; ++i) {
		if (!i)
			repeat(client, 2, TTimeIntervalMicroSeconds(0));
		TUint32 start = User::NTickCount();
		play(client);
		CActiveScheduler::Start();
		User::LeaveIfError(observer.iError);
		if (observer.iState != 2)
			User::Leave(KErrNotReady);
		if (i)
			repeat(client, 2, TTimeIntervalMicroSeconds(305000));
		CActiveScheduler::Start();
		User::LeaveIfError(observer.iError);
		elapsed[i] = (User::NTickCount() - start) * period;
		if (observer.iState != 6 || position(client).Int64())
			User::Leave(KErrCorrupt);
	}
	RDebug::Print(_L("MMF MIDI two passes in %d and %d us"), elapsed[0], elapsed[1]);
	if (elapsed[0] < 1000000 || Abs(elapsed[1] - elapsed[0] - 305000) > 40000)
		User::Leave(KErrTimedOut);
	close(client);
	CActiveScheduler::Start();
	User::LeaveIfError(observer.iError);
	if (observer.iState != 5)
		User::Leave(KErrCorrupt);
	stop(client, TTimeIntervalMicroSeconds(0));
	CActiveScheduler::Start();
	User::LeaveIfError(observer.iError);
	if (observer.iState != 0)
		User::Leave(KErrCorrupt);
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
	RDebug::Print(_L("MMF MIDI regression result %d"), r);
	return r;
}
