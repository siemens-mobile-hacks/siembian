#include <kernel/kern_priv.h>
#include <pmb8876_dsp.h>
#include "isi.h"
#include "tone.h"
#include "equalizer.h"
#include "../s60mdaif/mdaif.h"

const TUint8 KResourceMdaif = 0xF3;

enum TMdaifMessage {
	EMdaifBuffersReq = 0x30,
	EMdaifBuffersResp = 0x31,
	EMdaifStreamReq = 0x32,
	EMdaifStreamResp = 0x33,
	EMdaifWriteReq = 0x34,
	EMdaifWriteResp = 0x35,
	EMdaifOpenReq = 0x3B,
	EMdaifOpenResp = 0x3C,
	EMdaifCloseReq = 0x3D,
	EMdaifCloseResp = 0x3E,
	EMdaifRoutesReq = 0x3F,
	EMdaifRoutesResp = 0x40,
	EMdaifGainReq = 0x41,
	EMdaifGainResp = 0x42,
	EMdaifEffectsReq = 0x51,
	EMdaifEffectsResp = 0x52
};

enum TMdaifOperation {
	EMdaifStop = 1,
	EMdaifStart = 2
};

const TUint16 KMdaifRate8000 = 0x0002;
const TUint16 KMdaifRate48000 = 0x0200;
const TInt KMdaifTimeoutMs = 100;
const TInt KMdaifRefillMs = 7;
const TInt KReceiverDrainBlocks = 3;
const TInt KSpeakerPrimeWords = KMdaifBufferSize / sizeof(TInt32);
const TInt KSpeakerPrimeMs = 24;
const TInt KMdaifReceiverBytes = KDspReceiverWords * sizeof(TInt16);
const TInt KMdaifQueueWords = 12 * KDspPcmWords;

const TInt KMdaifRingWords = KMdaifQueueWords + KSpeakerPrimeWords;
__ASSERT_COMPILE(KMdaifRingWords % KDspPcmWords == 0);
__ASSERT_COMPILE(KMdaifRingWords % (2 * KMdaifChannelSamples) == 0);
__ASSERT_COMPILE(KMdaifVoiceBytes == 2 * KMdaifReceiverBytes);

class TMdaifPlayback {
public:
	explicit TMdaifPlayback(TUint aChannel);
	TInt iSlot;
	TMdaifEqualizer iEqualizer;
	TInt Stop(TInt aSlot);
	void HandleTone(const TIsiFrame& aRequest);
	TBool SetReceiverGain(const TUint8* aData, TInt aLength);
	TBool SetRoutes(const TUint8* aData, TInt aLength);
	TInt Start(const TIsiFrame& aRequest);
	static void AudioOpened(TInt aResult);
	TBool Write(const TIsiFrame& aRequest);
	void Unmap(TLinAddr aBase);
private:
	static void Refill(TAny* aSelf);
	static void CheckOwner(TAny* aSelf);
	void CancelRefill();
	TInt WaitForBuffer();
	void CompleteWrite();
	TInt PumpReceiver();
	TInt Pump();
	TBool HasOwner();
	TTone iTone;
	NTimer iTimer;
	TDfc iDfc;
	TDfc iCloseDfc;
	enum TRoute {
		ENoRoute,
		ESpeaker,
		EReceiver
	};
	const TUint iChannel;
	TRoute iRoute;
	TBool iReceiver;
	TBool iReceiverMuted;
	TBool iAttached;
	TBool iOpening;
	TBool iPending;
	TUint32 iPosition;
	TUint32 iSubmitted;
	TInt iOffset;
	TUint32 iStarted;
	TInt iConsecutiveSilence;
	TInt iSilenceBlocks;
	TInt iWrites;
	TInt iWords;
	TUint16 iSamples[KMdaifRingWords];
	TIsiFrame iRequest;
};

static NFastMutex TheMapLock;
static TLinAddr TheBuffers[KMdaifBufferCount];

class DMdaifServer : public DBase, public MIsiServer {
public:
	virtual void HandleRequest(const TIsiFrame& aRequest);
	DMdaifServer() : iPrimary(0), iSecondary(1) {
	}
	TMdaifPlayback iPrimary;
	TMdaifPlayback iSecondary;
};

static DMdaifServer* TheMdaifServer;

TBool MdaifAccessAllowed(TUint8 aResource, TUint8 aMessage) {
	if (aResource == KResourceTone)
		return Kern::CurrentThreadHasCapability(ECapabilityMultimediaDD, __PLATSEC_DIAGNOSTIC_STRING("Play tone"));
	if (aResource == KResourceMdaif && (aMessage == EMdaifStreamReq || aMessage == EMdaifWriteReq ||
			aMessage == EMdaifRoutesReq || aMessage == EMdaifGainReq || aMessage == EMdaifEffectsReq))
		return Mdaif::CheckAccess(&Kern::CurrentProcess());
	return ETrue;
}

EXPORT_C TInt Mdaif::Map(TInt aSlot, TLinAddr aBase) {
	if (!TheMdaifServer)
		return KErrNotReady;
	if (aSlot < 0 || aSlot >= KMdaifBufferCount)
		return KErrArgument;
	NKern::FMWait(&TheMapLock);
	TInt r = KErrNone;
	if (TheBuffers[aSlot] && TheBuffers[aSlot] != aBase) {
		r = KErrInUse;
	} else {
		TheBuffers[aSlot] = aBase;
	}
	NKern::FMSignal(&TheMapLock);
	return r;
}

EXPORT_C void Mdaif::Unmap(TLinAddr aBase) {
	if (!TheMdaifServer)
		return;
	NKern::FMWait(&TheMapLock);
	TheMdaifServer->iPrimary.Unmap(aBase);
	TheMdaifServer->iSecondary.Unmap(aBase);
	for (TInt i = 0; i < KMdaifBufferCount; ++i) {
		if (TheBuffers[i] == aBase)
			TheBuffers[i] = 0;
	}
	NKern::FMSignal(&TheMapLock);
}

static TUint16 GetUint16(const TUint8* aData) {
	return (aData[0] << 8) | aData[1];
}

static void PutUint32(TUint8* aData, TUint32 aValue) {
	aData[0] = aValue >> 24;
	aData[1] = aValue >> 16;
	aData[2] = aValue >> 8;
	aData[3] = aValue;
}

TMdaifPlayback::TMdaifPlayback(TUint aChannel)
	: iSlot(-1), iDfc(Refill, this, IsiRouter::DfcQ(), 1), iCloseDfc(CheckOwner, this, IsiRouter::DfcQ(), 1), iChannel(aChannel) {
}

void TMdaifPlayback::Unmap(TLinAddr aBase) {
	if (iSlot >= 0 && TheBuffers[iSlot] == aBase) {
		iAttached = EFalse;
		iCloseDfc.Enque();
	}
}

TBool TMdaifPlayback::HasOwner() {
	NKern::FMWait(&TheMapLock);
	TBool attached = iAttached;
	NKern::FMSignal(&TheMapLock);
	return attached;
}

void TMdaifPlayback::CheckOwner(TAny* aSelf) {
	TMdaifPlayback& stream = *static_cast<TMdaifPlayback*>(aSelf);
	if (!stream.HasOwner())
		stream.Stop(stream.iSlot);
}

static void ReplyStream(const TIsiFrame& aRequest, TBool aSuccess) {
	const TUint8* data = aRequest.iData + EIsiData;
	TBuf8<6> reply;
	reply.Append(data, 2);
	reply.Append(0);
	reply.Append(aSuccess ? 0 : 1);
	reply.Append(data + 8, 2);
	IsiRouter::Reply(aRequest, EMdaifStreamResp, reply);
}

TInt TMdaifPlayback::Stop(TInt aSlot) {
	if (iSlot < 0 || aSlot != iSlot)
		return KErrNone;
	if (iOpening) {
		iOpening = EFalse;
		ReplyStream(iRequest, EFalse);
	}
	CancelRefill();
	iPending = EFalse;
	iPosition = 0;
	iWords = 0;
	iOffset = 0;
	iEqualizer.Reset();
	iReceiver = EFalse;
	iReceiverMuted = EFalse;
	NKern::FMWait(&TheMapLock);
	iAttached = EFalse;
	iSlot = -1;
	NKern::FMSignal(&TheMapLock);
	iTone.Stop(ETrue);
	TInt r = Pmb8876Dsp::ClosePlayback(iChannel);
	Kern::Printf("Mdaif: %d writes, %u ticks, %d silence blocks, close %d",
		iWrites, NKern::TickCount() - iStarted, iSilenceBlocks, r);
	return r;
}

TBool TMdaifPlayback::SetReceiverGain(const TUint8* aData, TInt aLength) {
	if (!iReceiver || aLength != 26 || GetUint16(aData + 8) != 10)
		return EFalse;
	TUint16 gain = GetUint16(aData + 10);
	TInt exponent = TInt16(GetUint16(aData + 12));
	if (gain == 0x4000 && exponent == 1) {
		iReceiverMuted = EFalse;
	} else if (gain == 0x7000 && exponent == -12) {
		iReceiverMuted = ETrue;
	} else {
		return EFalse;
	}
	return ETrue;
}

TBool TMdaifPlayback::SetRoutes(const TUint8* aData, TInt aLength) {
	TRoute route = ENoRoute;
	for (TInt offset = 0; offset + 2 <= aLength; offset += 6) {
		TUint16 source = GetUint16(aData + offset);
		if (source == 0xff) {
			if ((iSlot >= 0 || TheMdaifServer->iSecondary.iSlot >= 0) && route != iRoute)
				return EFalse;
			iRoute = route;
			return ETrue;
		}
		if (offset + 6 > aLength || GetUint16(aData + offset + 2) != 1)
			return EFalse;
		TUint16 sink = GetUint16(aData + offset + 4);
		if (source == 4 && sink == 10 && route == ENoRoute) {
			route = EReceiver;
		} else if (route != EReceiver && ((source == 12 && sink == 6) || (source == 13 && sink == 7) ||
				(source == 0 && sink == 14) || (source == 1 && sink == 15))) {
			route = ESpeaker;
		} else {
			return EFalse;
		}
	}
	return EFalse;
}

TInt TMdaifPlayback::Start(const TIsiFrame& aRequest) {
	if (iOpening)
		return KErrInUse;
	const TUint8* data = aRequest.iData + EIsiData;
	TBool receiver = iRoute == EReceiver;
	if (receiver && (GetUint16(data + 4) != 0 || GetUint16(data + 8) != KMdaifRate8000))
		return KErrArgument;
	if (!receiver && (GetUint16(data + 4) != 1 || GetUint16(data + 8) != KMdaifRate48000))
		return KErrArgument;
	TInt slot = GetUint16(data);
	if (receiver != (slot == KMdaifVoiceSlot))
		return KErrArgument;
	if (iSlot >= 0 && iSlot != slot)
		return KErrArgument;
	if (Stop(slot) != KErrNone)
		return KErrArgument;
	NKern::FMWait(&TheMapLock);
	if (TheBuffers[slot]) {
		iSlot = slot;
		iAttached = ETrue;
	}
	NKern::FMSignal(&TheMapLock);
	if (iSlot < 0)
		return KErrArgument;
	TInt r = KErrNone;
	if (receiver) {
		if (iTone.IsActive()) {
			CancelRefill();
			iTone.Stop(ETrue);
			r = Pmb8876Dsp::ClosePlayback();
		}
		if (r == KErrNone)
			r = Pmb8876Dsp::OpenReceiver();
	} else if (!iTone.IsActive()) {
		r = Pmb8876Dsp::OpenPlayback(iChannel, 48000);
	}
	iReceiver = receiver;
	iStarted = NKern::TickCount();
	iSubmitted = iStarted;
	iConsecutiveSilence = 0;
	iSilenceBlocks = 0;
	iWrites = 0;
	if (r == KRequestPending) {
		iOpening = ETrue;
		iRequest = aRequest;
		return r;
	}
	if (r == KErrNone)
		return r;
	iReceiver = EFalse;
	NKern::FMWait(&TheMapLock);
	iAttached = EFalse;
	iSlot = -1;
	NKern::FMSignal(&TheMapLock);
	return r;
}

void TMdaifPlayback::AudioOpened(TInt aResult) {
	TMdaifPlayback& stream = TheMdaifServer->iPrimary;
	stream.iOpening = EFalse;
	if (stream.iSlot < 0) {
		TBuf8<2> data;
		data.FillZ(2);
		if (aResult == KErrNone && IsiRouter::IsAttached(stream.iRequest)) {
			stream.iSubmitted = NKern::TickCount();
			stream.iDfc.Enque();
		} else {
			if (aResult == KErrNone)
				Pmb8876Dsp::ClosePlayback();
			stream.iTone.Stop(EFalse);
			data[0] = 1;
		}
		IsiRouter::Reply(stream.iRequest, ETonePlayResp, data);
		return;
	}
	if (!stream.HasOwner() || !IsiRouter::IsAttached(stream.iRequest)) {
		if (aResult == KErrNone)
			Pmb8876Dsp::ClosePlayback();
		aResult = KErrCancel;
	}
	if (aResult != KErrNone) {
		stream.iReceiver = EFalse;
		NKern::FMWait(&TheMapLock);
		stream.iAttached = EFalse;
		stream.iSlot = -1;
		NKern::FMSignal(&TheMapLock);
	}
	ReplyStream(stream.iRequest, aResult == KErrNone);
}

static TInt16 PlanarToPcm16(TInt32 aSample) {
	return Max(-32768, Min(32767, aSample >> 8));
}

TBool TMdaifPlayback::Write(const TIsiFrame& aRequest) {
	const TUint8* data = aRequest.iData + EIsiData;
	if (GetUint16(data) != iSlot || iOpening || iPending)
		return EFalse;
	if (GetUint16(data + 2))
		return EFalse;
	if (GetUint16(data + 8) != (iReceiver ? 0 : 1))
		return EFalse;
	if (GetUint16(data + 10) != (iReceiver ? KMdaifRate8000 : KMdaifRate48000))
		return EFalse;
	TUint32 position = GetUint16(data + 4);
	TInt blockBytes = iReceiver ? KMdaifReceiverBytes : KMdaifBlockBytes;
	TUint32 size = Mdaif::BufferSize(iSlot);
	if (position >= size || position % blockBytes)
		return EFalse;

	TBool priming = iWords && iConsecutiveSilence;
	if (!iReceiver) {
		NKern::FMWait(&TheMapLock);
		if (!iAttached) {
			NKern::FMSignal(&TheMapLock);
			return EFalse;
		}
		const TUint8* buffer = reinterpret_cast<const TUint8*>(TheBuffers[iSlot]) + iSlot * KMdaifBufferSize;
		TInt tail = (iOffset + iWords) % KMdaifRingWords;
		do {
			const TInt32* block = reinterpret_cast<const TInt32*>(buffer + iPosition);
			for (TInt i = 0; i < KMdaifChannelSamples; ++i) {
				iSamples[tail++] = PlanarToPcm16(block[i]);
				iSamples[tail++] = PlanarToPcm16(block[i + KMdaifChannelSamples]);
			}
			iWords += 2 * KMdaifChannelSamples;
			if (tail == KMdaifRingWords)
				tail = 0;
			iPosition += blockBytes;
			if (iPosition == size)
				iPosition = 0;
		} while (iPosition != position);
		NKern::FMSignal(&TheMapLock);
	}
	++iWrites;
	iRequest.iSenderSession = aRequest.iSenderSession;
	memcpy(iRequest.iData, aRequest.iData, KIsiHeaderSize + 6);
	iPending = ETrue;
	CancelRefill();
	if (!priming)
		iSubmitted = NKern::TickCount();
	if (Pump() == KErrNone)
		return ETrue;
	Stop(iSlot);
	return EFalse;
}

void TMdaifPlayback::HandleTone(const TIsiFrame& aRequest) {
	TBuf8<2> data;
	data.FillZ(2);
	switch (aRequest.iData[EIsiMessage]) {
		case ETonePlayReq: {
			TBool accepted = !iOpening && !iReceiver && iTone.Start(aRequest);
			if (accepted && iSlot < 0) {
				TInt r = Pmb8876Dsp::OpenPlayback();
				if (r == KRequestPending) {
					iOpening = ETrue;
					iRequest = aRequest;
					return;
				}
				if (r != KErrNone) {
					iTone.Stop(EFalse);
					accepted = EFalse;
				}
			}
			if (accepted) {
				CancelRefill();
				iSubmitted = NKern::TickCount();
				iDfc.Enque();
			}
			data[0] = accepted ? 0 : 1;
			IsiRouter::Reply(aRequest, ETonePlayResp, data);
			return;
		}
		case EToneStopReq:
			if (aRequest.iLength != KIsiHeaderSize + 2)
				break;
			if (iTone.IsOwner(aRequest) && iSlot < 0) {
				CancelRefill();
				if (iOpening) {
					iOpening = EFalse;
					data[0] = 1;
					IsiRouter::Reply(iRequest, ETonePlayResp, data);
					data[0] = 0;
				}
				if (Pmb8876Dsp::ClosePlayback() != KErrNone)
					data[0] = 1;
			}
			IsiRouter::Reply(aRequest, EToneStopResp, data);
			if (iTone.IsOwner(aRequest))
				iTone.Stop(ETrue);
			return;
	}
	IsiRouter::NotIdentified(aRequest);
}

void TMdaifPlayback::CancelRefill() {
	Pmb8876Dsp::NotifyPlayback(iChannel, NULL);
	iTimer.Cancel();
	iDfc.Cancel();
}

TInt TMdaifPlayback::WaitForBuffer() {
	TUint32 elapsed = NKern::TickCount() - iSubmitted;
	TUint32 timeout = NKern::TimerTicks(KMdaifTimeoutMs);
	if (elapsed >= timeout)
		return KErrTimedOut;
	TInt r = iTimer.OneShot(timeout - elapsed, iDfc);
	if (r == KErrNone)
		Pmb8876Dsp::NotifyPlayback(iChannel, &iDfc);
	return r;
}

void TMdaifPlayback::CompleteWrite() {
	iPending = EFalse;
	TPtrC8 response(iRequest.iData + EIsiData, 6);
	IsiRouter::Reply(iRequest, EMdaifWriteResp, response);
}

TInt TMdaifPlayback::PumpReceiver() {
	if (!Pmb8876Dsp::PlaybackReady())
		return WaitForBuffer();
	if (!iPending) {
		TInt r = Pmb8876Dsp::WritePlayback(NULL, 0);
		if (r != KErrNone)
			return r;
		++iSilenceBlocks;
		if (++iConsecutiveSilence == KReceiverDrainBlocks)
			return KErrNone;
		iSubmitted = NKern::TickCount();
		return WaitForBuffer();
	}

	NKern::FMWait(&TheMapLock);
	if (!iAttached) {
		NKern::FMSignal(&TheMapLock);
		return KErrCancel;
	}
	const TUint16* input = reinterpret_cast<const TUint16*>(TheBuffers[iSlot] + iSlot * KMdaifBufferSize + iPosition);
	TInt r = Pmb8876Dsp::PreparePlayback(0, input, iReceiverMuted ? 0 : KDspReceiverWords);
	NKern::FMSignal(&TheMapLock);
	if (r != KErrNone)
		return r;
	iConsecutiveSilence = 0;
	iPosition = (iPosition + KMdaifReceiverBytes) % KMdaifVoiceBytes;
	r = Pmb8876Dsp::PublishPlayback(0);
	if (r != KErrNone)
		return r;
	iSubmitted = NKern::TickCount();
	r = WaitForBuffer();
	if (r == KErrNone && iPosition == GetUint16(iRequest.iData + EIsiData + 4))
		CompleteWrite();
	return r;
}

TInt TMdaifPlayback::Pump() {
	if (iReceiver)
		return PumpReceiver();
	if (iConsecutiveSilence && iPending && iWords <= KSpeakerPrimeWords && !iTone.IsActive()) {
		TUint32 elapsed = NKern::TickCount() - iSubmitted;
		TUint32 timeout = NKern::TimerTicks(KSpeakerPrimeMs);
		if (elapsed < timeout) {
			TInt r = iTimer.OneShot(timeout - elapsed, iDfc);
			if (r == KErrNone)
				CompleteWrite();
			return r;
		}
	}
	if (iWords >= KDspPcmWords || !iPending) {
		if (!Pmb8876Dsp::PlaybackReady(iChannel))
			return WaitForBuffer();

		TInt words = Min(iWords, KDspPcmWords);
		TUint16* buffer = iSamples + iOffset;
		iEqualizer.Process(buffer, words);
		TInt output = words;
		if (iTone.IsActive()) {
			output = KDspPcmWords;
			memclr(buffer + words, (output - words) * sizeof(TUint16));
			iTone.Mix(buffer, output);
			if (iSlot < 0 && !iTone.IsActive())
				return KErrNone;
		}
		TInt r = Pmb8876Dsp::WritePlayback(iChannel, buffer, output);
		if (r != KErrNone)
			return r;
		if (!output) {
			++iSilenceBlocks;
			++iConsecutiveSilence;
			return KErrNone;
		}

		iConsecutiveSilence = 0;
		iSubmitted = NKern::TickCount();
		iWords -= words;
		iOffset += words;
		if (!iWords || iOffset == KMdaifRingWords)
			iOffset = 0;
		if (iWords >= KMdaifQueueWords || !iPending)
			return WaitForBuffer();
	}

	TInt r = iWords >= KDspPcmWords ? WaitForBuffer() : iTimer.OneShot(NKern::TimerTicks(KMdaifRefillMs), iDfc);
	if (r == KErrNone && iPending)
		CompleteWrite();
	return r;
}

void TMdaifPlayback::Refill(TAny* aSelf) {
	TMdaifPlayback& stream = *static_cast<TMdaifPlayback*>(aSelf);
	stream.CancelRefill();
	if (stream.iSlot >= 0 && !stream.HasOwner()) {
		stream.Stop(stream.iSlot);
		return;
	}
	TInt r = stream.Pump();
	if (stream.iSlot < 0 && (r != KErrNone || !stream.iTone.IsActive())) {
		stream.iTone.Stop(ETrue);
		Pmb8876Dsp::ClosePlayback();
		return;
	}
	if (r != KErrNone) {
		Kern::Printf("MDAIF playback failed %d at %d", r, stream.iOffset);
		if (stream.iPending)
			IsiRouter::NotIdentified(stream.iRequest);
		stream.Stop(stream.iSlot);
	}
}

static void ReplyBuffers(const TIsiFrame& aRequest) {
	TBuf8<2 + 8 * KMdaifBufferCount> data;
	data.FillZ(data.MaxLength());
	for (TInt i = 0; i < KMdaifBufferCount; ++i) {
		PutUint32(&data[2 + 4 * i], i * KMdaifBufferSize);
		PutUint32(&data[2 + 4 * (KMdaifBufferCount + i)], Mdaif::BufferSize(i));
	}
	IsiRouter::Reply(aRequest, EMdaifBuffersResp, data);
}

void DMdaifServer::HandleRequest(const TIsiFrame& aRequest) {
	if (aRequest.iData[EIsiResource] == KResourceTone) {
		iPrimary.HandleTone(aRequest);
		return;
	}
	const TUint8* data = aRequest.iData + EIsiData;
	TInt length = aRequest.iLength - KIsiHeaderSize;
	TBuf8<6> reply;
	switch (aRequest.iData[EIsiMessage]) {
		case EMdaifBuffersReq:
			if (length != 6)
				break;
			ReplyBuffers(aRequest);
			return;
		case EMdaifStreamReq: {
			if (length != 14)
				break;
			TUint16 slot = GetUint16(data);
			if (slot >= KMdaifBufferCount)
				break;
			TBool secondary = iSecondary.iSlot == slot || (iPrimary.iSlot >= 0 && iPrimary.iSlot != slot);
			TMdaifPlayback& playback = secondary ? iSecondary : iPrimary;
			TUint16 operation = GetUint16(data + 2);
			if (operation == EMdaifStop) {
				ReplyStream(aRequest, playback.Stop(slot) == KErrNone);
			} else if (operation == EMdaifStart) {
				TInt r = playback.Start(aRequest);
				if (r != KRequestPending)
					ReplyStream(aRequest, r == KErrNone);
			} else {
				break;
			}
			return;
		}
		case EMdaifWriteReq: {
			if (length != 14)
				break;
			TUint16 slot = GetUint16(data);
			TMdaifPlayback& playback = iSecondary.iSlot == slot ? iSecondary : iPrimary;
			if (slot < KMdaifBufferCount && playback.Write(aRequest))
				return;
			break;
		}
		case EMdaifOpenReq:
			if (length < 10 || GetUint16(data + 8) > (length - 10) / 2)
				break;
			reply.FillZ(4);
			reply[0] = data[0];
			reply[1] = data[1];
			IsiRouter::Reply(aRequest, EMdaifOpenResp, reply);
			return;
		case EMdaifCloseReq:
			if (length != 6)
				break;
			reply.FillZ(4);
			reply[0] = data[0];
			reply[1] = data[1];
			IsiRouter::Reply(aRequest, EMdaifCloseResp, reply);
			return;
		case EMdaifRoutesReq:
			if (!iPrimary.SetRoutes(data, length))
				break;
			reply.FillZ(2);
			IsiRouter::Reply(aRequest, EMdaifRoutesResp, reply);
			return;
		case EMdaifGainReq:
			if (!iPrimary.SetReceiverGain(data, length))
				break;
			reply.FillZ(2);
			IsiRouter::Reply(aRequest, EMdaifGainResp, reply);
			return;
		case EMdaifEffectsReq:
			if (!iPrimary.iEqualizer.Configure(data, length))
				break;
			reply.FillZ(2);
			IsiRouter::Reply(aRequest, EMdaifEffectsResp, reply);
			return;
	}
	IsiRouter::NotIdentified(aRequest);
}

TInt MdaifStart() {
	TheMdaifServer = new DMdaifServer;
	if (TheMdaifServer == NULL)
		return KErrNoMemory;
	TInt r = Pmb8876Dsp::InitAudio(IsiRouter::DfcQ(), TMdaifPlayback::AudioOpened);
	if (r != KErrNone) {
		delete TheMdaifServer;
		TheMdaifServer = NULL;
		return r;
	}
	IsiRouter::Register(KResourceMdaif, TheMdaifServer);
	IsiRouter::Register(KResourceTone, TheMdaifServer);
	return KErrNone;
}
