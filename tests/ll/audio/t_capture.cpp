#include <e32std.h>
#include "audioclient.h"
#include "isichannel.h"
#include "mdaif_api.h"
#include "stopwatch.h"
#include "tap.h"

const TUint8 KResourceAmr = 0xE8;
const TUint8 KResourceMdaif = 0xF3;

enum TMessage {
	EAmrStartReq = 0x1C,
	EAmrData = 0x1D,
	EAmrStopReq = 0x1E,
	EAmrStopResp = 0x1F,
	EStreamReq = 0x32,
	EStreamResp = 0x33,
	EReadReq = 0x36,
	EReadResp = 0x37,
	ERoutesReq = 0x3F,
	ERoutesResp = 0x40,
	ECommonMessage = 0xF0
};

enum TOperation {
	EStop = 1,
	EStart = 2
};

const TInt KOwnerChannel = 61;
const TInt KForeignChannel = 40;
const TInt KCaptureSlot = 3;
const TInt KCaptureBytes = 2560;
const TUint8 KUnwritten = 0xA5;
const TInt KAmrModes = 8;
const TInt KFastestAmrMode = KAmrModes - 1;
const TInt KAmrFirstMode = 3;
const TInt KAmrFrameLength = 52;
const TInt KAmrFrameCount = 13;
const TInt KAmrFrameType = 17;
const TInt KAmrQueueLimit = 8;
const TInt KAmrFrameUs = 20000;
const TInt KCaptureUs = 160000;
const TInt KRateTolerancePercent = 3;
const TInt KStallUs = 400000;
const TInt KChannelQueueLimit = 32;
const TInt KChannelStallUs = 800000;
const TInt KAnswerTimeoutUs = 1000000;

_LIT8(KMicrophoneRoute, "\x00\x12\x00\x01\x00\x05\x00\xff\x00\x00");
_LIT8(KReceiverRoute, "\x00\x04\x00\x01\x00\x0a\x00\xff\x00\x00");
_LIT8(KAmrStop, "\x00\x00\x00\x00\x00\x00");

typedef TBuf8<128> TFrame;

class RMdaifDriver : public RBusLogicalChannel {
public:
	TInt Open() {
		return DoCreate(_L("MdaifDriver"), TVersion(1, 0, 1), KNullUnit, NULL, NULL, EOwnerThread);
	}
	TInt MapCapture() {
		TMdaifMap map = { KMdaifBufferBase + KCaptureSlot * KMdaifBufferSize, KMdaifBufferSize,
			reinterpret_cast<TLinAddr*>(&iRing), 1 };
		return DoControl(EMdaifMap, &map);
	}
	TUint8* iRing;
};

class RRecorder : public RIsiChannel {
public:
	TInt SetRoute(const TDesC8& aRoute);
	TInt StartAmr(TInt aMode);
	TInt ReadAmr(TInt aMode);
	TInt StopAmr();
	TInt ControlPcm(TOperation aOperation);
	TInt ReadPcm(TInt aPosition);
};

static void AppendWord(TDes8& aData, TInt aValue) {
	aData.Append(aValue >> 8);
	aData.Append(aValue & 0xFF);
}

static void CheckRate(TInt aResult, TInt aElapsedUs, TInt aExpectedUs, const char* aName) {
	TInt toleranceUs = aExpectedUs / 100 * KRateTolerancePercent;
	TInt actual = aResult == KErrNone ? aElapsedUs : aResult;
	Tap::InRange(actual, aExpectedUs - toleranceUs, aExpectedUs + toleranceUs, aName);
}

TInt RRecorder::SetRoute(const TDesC8& aRoute) {
	TFrame reply;
	TInt r = Ask(KResourceMdaif, 1, ERoutesReq, aRoute, reply);
	if (r != KErrNone)
		return r;
	return reply[EIsiMessage] == ERoutesResp ? KErrNone : KErrAccessDenied;
}

// An accepted start has no answer of its own: the frames follow.
TInt RRecorder::StartAmr(TInt aMode) {
	TBuf8<6> data;
	AppendWord(data, KAmrFirstMode + aMode);
	AppendWord(data, 0);
	AppendWord(data, 0);
	return Send(KResourceAmr, 2, EAmrStartReq, data);
}

TInt RRecorder::ReadAmr(TInt aMode) {
	TFrame frame;
	TInt r = ReceiveWithin(frame, KAnswerTimeoutUs);
	if (r != KErrNone)
		return r;
	if (frame[EIsiMessage] == ECommonMessage)
		return KErrAccessDenied;
	if (frame[EIsiMessage] == EAmrStopResp)
		return KErrEof;
	if (frame.Length() != KAmrFrameLength || frame[EIsiMessage] != EAmrData || frame[KAmrFrameCount + 2] != 1)
		return KErrCorrupt;
	return frame[KAmrFrameType] == ((aMode << 3) | 4) ? KErrNone : KErrCorrupt;
}

// Frames that were on their way come before the answer.
TInt RRecorder::StopAmr() {
	TFrame reply;
	TInt r = Ask(KResourceAmr, 3, EAmrStopReq, KAmrStop, reply);
	for (TInt i = 0; i < KAmrQueueLimit && r == KErrNone && reply[EIsiMessage] == EAmrData; ++i)
		r = ReceiveWithin(reply, KAnswerTimeoutUs);
	if (r != KErrNone)
		return r;
	return reply[EIsiMessage] == EAmrStopResp ? KErrNone : KErrAccessDenied;
}

TInt RRecorder::ControlPcm(TOperation aOperation) {
	TBuf8<14> data;
	AppendWord(data, KCaptureSlot);
	AppendWord(data, aOperation);
	AppendWord(data, 0);
	AppendWord(data, 0);
	AppendWord(data, 2);
	AppendWord(data, 2);
	AppendWord(data, 0);
	TFrame reply;
	TInt r = Ask(KResourceMdaif, 4, EStreamReq, data, reply);
	if (r != KErrNone)
		return r;
	if (reply[EIsiMessage] != EStreamResp)
		return KErrCorrupt;
	return reply[EIsiData + 3] ? KErrAccessDenied : KErrNone;
}

TInt RRecorder::ReadPcm(TInt aPosition) {
	TBuf8<10> data;
	AppendWord(data, KCaptureSlot);
	AppendWord(data, 0);
	AppendWord(data, aPosition);
	AppendWord(data, 1);
	AppendWord(data, 0);
	TFrame reply;
	TInt r = Ask(KResourceMdaif, 5, EReadReq, data, reply);
	if (r != KErrNone)
		return r;
	if (reply[EIsiMessage] == ECommonMessage)
		return KErrAccessDenied;
	if (reply.Length() != EIsiData + 10 || reply[EIsiMessage] != EReadResp)
		return KErrCorrupt;
	TInt next = (reply[EIsiData + 4] << 8) | reply[EIsiData + 5];
	return next == (aPosition + KCaptureBytes) % TInt(KMdaifBufferSize) ? KErrNone : KErrCorrupt;
}

static TInt ReadFrames(RRecorder& aRecorder, TInt aMode, TInt aCount) {
	TInt r = KErrNone;
	for (TInt i = 0; i < aCount && r == KErrNone; ++i)
		r = aRecorder.ReadAmr(aMode);
	return r;
}

static void TestAmrModes(RRecorder& aRecorder) {
	TInt recorded = 0;
	for (TInt mode = 0; mode < KAmrModes; ++mode) {
		TInt r = aRecorder.StartAmr(mode);
		if (r == KErrNone)
			r = ReadFrames(aRecorder, mode, KAmrQueueLimit + 1);
		TInt stop = aRecorder.StopAmr();
		if (r == KErrNone && stop == KErrNone) {
			++recorded;
		} else {
			Tap::Print("    # mode %d: read %d, stop %d\n", mode, r, stop);
		}
	}
	Tap::Equal(recorded, KAmrModes, "record in every AMR mode");
	aRecorder.StartAmr(KAmrModes);
	Tap::Equal(aRecorder.ReadAmr(KAmrModes), KErrAccessDenied, "an unknown AMR mode is refused");

	aRecorder.StartAmr(KFastestAmrMode);
	TInt r = ReadFrames(aRecorder, KFastestAmrMode, 5);
	TStopwatch stopwatch;
	if (r == KErrNone)
		r = ReadFrames(aRecorder, KFastestAmrMode, 50);
	CheckRate(r, stopwatch.ElapsedUs(), 50 * KAmrFrameUs, "an AMR frame comes every 20 ms");
	Tap::Equal(aRecorder.StopAmr(), KErrNone, "stop the AMR capture");
}

static void TestAmrOwner(RRecorder& aOwner, RRecorder& aForeign) {
	aOwner.StartAmr(KFastestAmrMode);
	Tap::Equal(aOwner.ReadAmr(KFastestAmrMode), KErrNone, "the owner records");
	Tap::Equal(aForeign.StopAmr(), KErrAccessDenied, "a foreign stop is refused");
	aForeign.StartAmr(0);
	Tap::Equal(aForeign.ReadAmr(0), KErrAccessDenied, "a foreign start is refused");
	Tap::Equal(aForeign.SetRoute(KReceiverRoute), KErrAccessDenied, "the route of a running capture stays");
	Tap::Equal(ReadFrames(aOwner, KFastestAmrMode, KAmrQueueLimit), KErrNone, "the owner still records");

	aOwner.Close();
	Tap::Equal(aOwner.Open(KOwnerChannel), KErrNone, "open the channel of the owner again");
	aOwner.StartAmr(0);
	Tap::Equal(ReadFrames(aOwner, 0, KAmrQueueLimit), KErrNone, "the new session gets only its own frames");
	Tap::Equal(aOwner.StopAmr(), KErrNone, "stop the new session");
}

static void TestAmrStall(RRecorder& aRecorder) {
	aRecorder.StartAmr(KFastestAmrMode);
	User::After(KStallUs);
	Tap::Equal(ReadFrames(aRecorder, KFastestAmrMode, KAmrQueueLimit), KErrNone, "a slow reader gets the queued frames");
	Tap::Equal(aRecorder.ReadAmr(KFastestAmrMode), KErrEof, "the capture tells that it stopped");
	aRecorder.StartAmr(KFastestAmrMode);
	Tap::Equal(ReadFrames(aRecorder, KFastestAmrMode, KAmrQueueLimit), KErrNone, "record after the stall");
	Tap::Equal(aRecorder.StopAmr(), KErrNone, "stop after the stall");
}

static TInt ReadBlocks(RRecorder& aRecorder, TInt& aPosition, TInt aCount) {
	TInt r = KErrNone;
	for (TInt i = 0; i < aCount && r == KErrNone; ++i) {
		r = aRecorder.ReadPcm(aPosition);
		aPosition = (aPosition + KCaptureBytes) % KMdaifBufferSize;
	}
	return r;
}

static TBool IsWritten(const TUint8* aBlock) {
	for (TInt i = 0; i < KCaptureBytes; ++i) {
		if (aBlock[i] != KUnwritten)
			return ETrue;
	}
	return EFalse;
}

static void TestPcm(RMdaifDriver& aDriver, RRecorder& aOwner, RRecorder& aForeign) {
	Tap::Equal(aOwner.ControlPcm(EStart), KErrAccessDenied, "no PCM capture without a buffer");
	TInt r = aDriver.MapCapture();
	Tap::Equal(r, KErrNone, "map the capture buffer");
	if (r != KErrNone)
		return;
	Mem::Fill(aDriver.iRing, KMdaifBufferSize, KUnwritten);
	Tap::Equal(aOwner.ControlPcm(EStart), KErrNone, "start the PCM capture");
	Tap::Equal(aForeign.ReadPcm(0), KErrAccessDenied, "a foreign read is refused");
	Tap::Equal(aForeign.ControlPcm(EStop), KErrAccessDenied, "a foreign PCM stop is refused");

	TInt position = 0;
	r = ReadBlocks(aOwner, position, 1);
	Tap::Check(IsWritten(aDriver.iRing), "a read fills its block of the buffer");
	Tap::Check(!IsWritten(aDriver.iRing + KCaptureBytes), "a read leaves the next block alone");
	TStopwatch stopwatch;
	if (r == KErrNone)
		r = ReadBlocks(aOwner, position, 7);
	CheckRate(r, stopwatch.ElapsedUs(), 7 * KCaptureUs, "PCM comes at 8 kHz");
	position = (position + KCaptureBytes) % KMdaifBufferSize;
	Tap::Equal(aOwner.ReadPcm(position), KErrAccessDenied, "a skipped block is refused");
	Tap::Equal(aOwner.ControlPcm(EStop), KErrNone, "stop the PCM capture");
	Tap::Equal(aOwner.ReadPcm(0), KErrAccessDenied, "no data after the stop");
}

static TInt ReadChannel(RAudioClient& aChannel, TInt aCount, TInt aBytes) {
	TBuf8<KCaptureBytes> data;
	TInt r = KErrNone;
	for (TInt i = 0; i < aCount && r == KErrNone; ++i) {
		r = aChannel.ReadCapture(data);
		if (r == KErrNone && data.Length() != aBytes)
			r = KErrCorrupt;
	}
	return r;
}

static void TestChannelAmr(RAudioClient& aChannel) {
	static const TInt KFrameBytes[KAmrModes] = { 13, 14, 16, 18, 20, 21, 27, 32 };
	Tap::Equal(aChannel.StartCapture(KAmrModes), KErrArgument, "the channel refuses an unknown AMR mode");
	TInt recorded = 0;
	for (TInt mode = 0; mode < KAmrModes; ++mode) {
		TInt r = aChannel.StartCapture(mode);
		if (r == KErrNone)
			r = ReadChannel(aChannel, KAmrQueueLimit, KFrameBytes[mode]);
		TInt stop = aChannel.Stop();
		if (r == KErrNone && stop == KErrNone) {
			++recorded;
		} else {
			Tap::Print("    # mode %d: read %d, stop %d\n", mode, r, stop);
		}
	}
	Tap::Equal(recorded, KAmrModes, "the channel records in every AMR mode");

	aChannel.StartCapture(KFastestAmrMode);
	User::After(KChannelStallUs);
	Tap::Equal(ReadChannel(aChannel, KAmrQueueLimit, KFrameBytes[KFastestAmrMode]), KErrNone,
		"a slow reader of the channel gets the queued frames");
	Tap::Equal(ReadChannel(aChannel, KChannelQueueLimit, KFrameBytes[KFastestAmrMode]), KErrAbort,
		"the channel tells that the capture has a gap");
	aChannel.Stop();
}

static void TestChannelPcm(RAudioClient& aChannel, RRecorder& aRecorder) {
	Tap::Equal(aChannel.StartCapture(KAudioCapturePcm), KErrNone, "the channel starts a PCM capture");
	TInt r = ReadChannel(aChannel, 1, KCaptureBytes);
	TStopwatch stopwatch;
	if (r == KErrNone)
		r = ReadChannel(aChannel, 7, KCaptureBytes);
	CheckRate(r, stopwatch.ElapsedUs(), 7 * KCaptureUs, "PCM of the channel comes at 8 kHz");
	aRecorder.StartAmr(0);
	Tap::Equal(aRecorder.ReadAmr(0), KErrAccessDenied, "S60 gets no capture next to the channel");
}

// The channel closes with a read on its way
static void TestChannelClose(RAudioClient& aChannel, RRecorder& aRecorder) {
	TBuf8<KCaptureBytes> data;
	TRequestStatus status;
	aChannel.RAudioStream::ReadCapture(data, status);
	aChannel.Close();
	User::WaitForRequest(status);
	Tap::Check(status == KErrCancel || status == KErrNone, "the close ends the read");
	aRecorder.StartAmr(0);
	Tap::Equal(ReadFrames(aRecorder, 0, KAmrQueueLimit), KErrNone, "a closed channel frees the microphone");
	Tap::Equal(aRecorder.StopAmr(), KErrNone, "stop the capture of S60");
}

static void TestChannel(RRecorder& aRecorder) {
	RAudioClient channel;
	TInt r = channel.Open();
	Tap::Equal(r, KErrNone, "open an audio channel");
	if (r != KErrNone)
		return;
	TestChannelAmr(channel);
	TestChannelPcm(channel, aRecorder);
	TestChannelClose(channel, aRecorder);
}

GLDEF_C TInt E32Main() {
	TInt r = User::LoadLogicalDevice(_L("AAMdaifDriver.ldd"));
	Tap::Check(r == KErrNone || r == KErrAlreadyExists, "load the driver");
	RMdaifDriver driver;
	RRecorder owner;
	RRecorder foreign;
	r = driver.Open();
	if (r == KErrNone)
		r = owner.Open(KOwnerChannel);
	if (r == KErrNone)
		r = foreign.Open(KForeignChannel);
	Tap::Equal(r, KErrNone, "open the driver and the sessions");
	if (r != KErrNone)
		return Tap::Finish();

	owner.StartAmr(0);
	Tap::Equal(owner.ReadAmr(0), KErrAccessDenied, "no capture without a microphone route");
	Tap::Equal(owner.SetRoute(KMicrophoneRoute), KErrNone, "select the microphone");
	TestAmrModes(owner);
	TestAmrOwner(owner, foreign);
	TestAmrStall(owner);
	TestPcm(driver, owner, foreign);
	TestChannel(owner);
	foreign.Close();
	owner.Close();
	driver.Close();
	return Tap::Finish();
}
