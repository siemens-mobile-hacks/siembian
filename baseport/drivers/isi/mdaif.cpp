#include <kernel/kern_priv.h>
#include <pmb8876_dsp.h>
#include "isi.h"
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
	EMdaifEffectsReq = 0x51,
	EMdaifEffectsResp = 0x52
};

enum TMdaifOperation {
	EMdaifStop = 1,
	EMdaifStart = 2
};

const TUint16 KMdaifRate48000 = 0x0200;
const TInt KMdaifTimeoutMs = 100;
const TInt KMdaifRefillMs = 7;
const TInt KMdaifQueueWords = 12 * KDspPcmWords;

class TMdaifPlayback {
public:
	TMdaifPlayback();
	TInt Stop(TInt aSlot);
	TBool Start(const TUint8* aData);
	TBool Write(const TIsiFrame& aRequest);
	TInt Map(TInt aSlot, TLinAddr aBase);
	void Unmap(TLinAddr aBase);
private:
	static void Poll(TAny* aSelf);
	static void CheckOwner(TAny* aSelf);
	TInt Pump();
	TBool HasOwner();
	NTimer iTimer;
	TDfc iDfc;
	TDfc iCloseDfc;
	NFastMutex iLock;
	TLinAddr iBuffers[KMdaifBufferCount];
	TInt iSlot;
	TBool iAttached;
	TBool iPending;
	TUint32 iPosition;
	TUint32 iSubmitted;
	TInt iOffset;
	TUint32 iStarted;
	TInt iSilenceBlocks;
	TInt iWrites;
	TInt iWords;
	TUint16 iSamples[KMdaifBufferSize / sizeof(TInt32) + KMdaifQueueWords];
	TIsiFrame iRequest;
};

class DMdaifServer : public DBase, public MIsiServer {
public:
	virtual void HandleRequest(const TIsiFrame& aRequest);
	TMdaifPlayback iPlayback;
};

static DMdaifServer* TheMdaifServer;

TBool MdaifAccessAllowed(TUint8 aResource, TUint8 aMessage) {
	if (aResource == KResourceMdaif && (aMessage == EMdaifStreamReq || aMessage == EMdaifWriteReq))
		return Mdaif::CheckAccess(&Kern::CurrentProcess());
	return ETrue;
}

EXPORT_C TInt Mdaif::Map(TInt aSlot, TLinAddr aBase) {
	if (!TheMdaifServer)
		return KErrNotReady;
	if (aSlot < 0 || aSlot >= KMdaifBufferCount)
		return KErrArgument;
	return TheMdaifServer->iPlayback.Map(aSlot, aBase);
}

EXPORT_C void Mdaif::Unmap(TLinAddr aBase) {
	if (TheMdaifServer)
		TheMdaifServer->iPlayback.Unmap(aBase);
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

TMdaifPlayback::TMdaifPlayback()
	: iDfc(Poll, this, IsiRouter::DfcQ(), 1), iCloseDfc(CheckOwner, this, IsiRouter::DfcQ(), 1), iSlot(-1) {
}

TInt TMdaifPlayback::Map(TInt aSlot, TLinAddr aBase) {
	NKern::FMWait(&iLock);
	TInt r = KErrNone;
	if (iBuffers[aSlot] && iBuffers[aSlot] != aBase) {
		r = KErrInUse;
	} else {
		iBuffers[aSlot] = aBase;
	}
	NKern::FMSignal(&iLock);
	return r;
}

void TMdaifPlayback::Unmap(TLinAddr aBase) {
	TBool close = EFalse;
	NKern::FMWait(&iLock);
	for (TInt i = 0; i < KMdaifBufferCount; ++i) {
		if (iBuffers[i] == aBase) {
			iBuffers[i] = 0;
			if (iSlot == i) {
				iAttached = EFalse;
				close = ETrue;
			}
		}
	}
	NKern::FMSignal(&iLock);
	if (close)
		iCloseDfc.Enque();
}

TBool TMdaifPlayback::HasOwner() {
	NKern::FMWait(&iLock);
	TBool attached = iAttached;
	NKern::FMSignal(&iLock);
	return attached;
}

void TMdaifPlayback::CheckOwner(TAny* aSelf) {
	TMdaifPlayback& stream = *static_cast<TMdaifPlayback*>(aSelf);
	if (!stream.HasOwner())
		stream.Stop(stream.iSlot);
}

TInt TMdaifPlayback::Stop(TInt aSlot) {
	if (iSlot < 0 || aSlot != iSlot)
		return KErrNone;
	iTimer.Cancel();
	iDfc.Cancel();
	iPending = EFalse;
	iPosition = 0;
	iWords = 0;
	iOffset = 0;
	NKern::FMWait(&iLock);
	iAttached = EFalse;
	iSlot = -1;
	NKern::FMSignal(&iLock);
	TInt r = Pmb8876Dsp::ClosePlayback();
	Kern::Printf("Mdaif: %d writes, %u ticks, %d silence blocks, close %d",
		iWrites, NKern::TickCount() - iStarted, iSilenceBlocks, r);
	return r;
}

TBool TMdaifPlayback::Start(const TUint8* aData) {
	if (GetUint16(aData + 4) != 1 || GetUint16(aData + 8) != KMdaifRate48000)
		return EFalse;
	TInt slot = GetUint16(aData);
	if (iSlot >= 0 && iSlot != slot)
		return EFalse;
	if (Stop(slot) != KErrNone)
		return EFalse;
	NKern::FMWait(&iLock);
	if (iBuffers[slot]) {
		iSlot = slot;
		iAttached = ETrue;
	}
	NKern::FMSignal(&iLock);
	if (iSlot < 0)
		return EFalse;
	TInt r = Pmb8876Dsp::OpenPlayback();
	iStarted = NKern::TickCount();
	iSilenceBlocks = 0;
	iWrites = 0;
	if (r == KErrNone)
		return ETrue;
	NKern::FMWait(&iLock);
	iAttached = EFalse;
	iSlot = -1;
	NKern::FMSignal(&iLock);
	return EFalse;
}

TBool TMdaifPlayback::Write(const TIsiFrame& aRequest) {
	const TUint8* data = aRequest.iData + EIsiData;
	if (GetUint16(data) != iSlot || iPending)
		return EFalse;
	if (GetUint16(data + 2) || GetUint16(data + 8) != 1 || GetUint16(data + 10) != KMdaifRate48000)
		return EFalse;
	TUint32 position = GetUint16(data + 4);
	if (position >= KMdaifBufferSize || position % KMdaifBlockBytes)
		return EFalse;

	NKern::FMWait(&iLock);
	if (!iAttached) {
		NKern::FMSignal(&iLock);
		return EFalse;
	}
	const TUint8* buffer = reinterpret_cast<const TUint8*>(iBuffers[iSlot]) + iSlot * KMdaifBufferSize;
	do {
		const TInt32* block = reinterpret_cast<const TInt32*>(buffer + iPosition);
		for (TInt i = 0; i < KMdaifChannelSamples; ++i) {
			TInt left = block[i] >> 8;
			TInt right = block[i + KMdaifChannelSamples] >> 8;
			iSamples[iWords++] = left;
			iSamples[iWords++] = right;
		}
		iPosition += KMdaifBlockBytes;
		if (iPosition == KMdaifBufferSize)
			iPosition = 0;
	} while (iPosition != position);
	NKern::FMSignal(&iLock);
	++iWrites;
	iRequest.iSenderSession = aRequest.iSenderSession;
	memcpy(iRequest.iData, aRequest.iData, KIsiHeaderSize + 6);
	iPending = ETrue;
	iTimer.Cancel();
	iDfc.Cancel();
	iSubmitted = NKern::TickCount();
	if (Pump() == KErrNone)
		return ETrue;
	Stop(iSlot);
	return EFalse;
}

TInt TMdaifPlayback::Pump() {
	TInt remaining = iWords - iOffset;
	if (remaining >= KDspPcmWords || !iPending) {
		if (!Pmb8876Dsp::PlaybackReady()) {
			if (NKern::TickCount() - iSubmitted >= TUint32(NKern::TimerTicks(KMdaifTimeoutMs)))
				return KErrTimedOut;
			return iTimer.OneShot(1, iDfc);
		}

		TInt words = Min(remaining, KDspPcmWords);
		TInt r = Pmb8876Dsp::WritePlayback(iSamples + iOffset, words);
		if (r != KErrNone)
			return r;
		if (!words) {
			++iSilenceBlocks;
			return KErrNone;
		}

		iSubmitted = NKern::TickCount();
		iOffset += words;
		remaining -= words;
		if (remaining >= KMdaifQueueWords || (!iPending && remaining >= KDspPcmWords))
			return iTimer.OneShot(1, iDfc);
	}

	if (remaining)
		memmove(iSamples, iSamples + iOffset, remaining * sizeof(TUint16));
	iWords = remaining;
	iOffset = 0;
	TInt r = iTimer.OneShot(remaining >= KDspPcmWords ? 1 : NKern::TimerTicks(KMdaifRefillMs), iDfc);
	if (r == KErrNone && iPending) {
		iPending = EFalse;
		TPtrC8 response(iRequest.iData + EIsiData, 6);
		IsiRouter::Reply(iRequest, EMdaifWriteResp, response);
	}
	return r;
}

void TMdaifPlayback::Poll(TAny* aSelf) {
	TMdaifPlayback& stream = *static_cast<TMdaifPlayback*>(aSelf);
	if (!stream.HasOwner()) {
		stream.Stop(stream.iSlot);
		return;
	}
	TInt r = stream.Pump();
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
		PutUint32(&data[2 + 4 * (KMdaifBufferCount + i)], KMdaifBufferSize);
	}
	IsiRouter::Reply(aRequest, EMdaifBuffersResp, data);
}

void DMdaifServer::HandleRequest(const TIsiFrame& aRequest) {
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
			TUint16 operation = GetUint16(data + 2);
			reply.Append(data, 2);
			reply.Append(0);
			if (operation == EMdaifStop) {
				reply.Append(iPlayback.Stop(slot) == KErrNone ? 0 : 1);
			} else if (operation == EMdaifStart) {
				reply.Append(iPlayback.Start(data) ? 0 : 1);
			} else {
				break;
			}
			reply.Append(data + 8, 2);
			IsiRouter::Reply(aRequest, EMdaifStreamResp, reply);
			return;
		}
		case EMdaifWriteReq: {
			if (length != 14)
				break;
			TUint16 slot = GetUint16(data);
			if (slot < KMdaifBufferCount && iPlayback.Write(aRequest))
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
		case EMdaifRoutesReq: {
			TInt offset = 0;
			while (offset + 2 <= length && GetUint16(data + offset) != 0xFF)
				offset += 6;
			if (offset + 2 > length)
				break;
			reply.FillZ(2);
			IsiRouter::Reply(aRequest, EMdaifRoutesResp, reply);
			return;
		}
		case EMdaifEffectsReq:
			if (length < 6 || GetUint16(data + 4) > (length - 6) / 4)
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
	IsiRouter::Register(KResourceMdaif, TheMdaifServer);
	return KErrNone;
}
