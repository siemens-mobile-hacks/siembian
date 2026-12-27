#include "playback.h"
#include "speaker.h"
#include "reverb.h"
#include "../isi/equalizer.h"
#include "resample.h"
#include <e32svr.h>
#include <u32hal.h>
#include "../../siemens/dsp/sound_hal.h"

using namespace Pcm;

const TInt KMaxSources = 5;
const TInt KFrames = KBlockFrames * KBlocks;
const TInt KInputFrames = KBlockFrames / KInterpolation;
const TInt KPrimeFrames = KFrames * 2;
const TInt KMaxInputFrames = (KPrimeFrames * 160 + 146) / 147;
const TInt KMaxPrimeWrites = 6;
const TInt KDecoderFrames = (KMaxPrimeWrites * KFrames * 160 + 146) / 147;

class CSource;

class CMixer : public CServer2, public MRenderer {
public:
	CMixer();
	~CMixer();
	void StartL();
	void Remove(CSource* aSource);
	void ConfigureL(CSource* aSource, TInt aRate);
	void QueuedL(CSource* aSource);
	void UpdateVolume();
	void EffectL(CSource* aSource, const RMessage2& aMessage);
	void RenderL(CSpeaker& aSpeaker, TInt32* aOutput, TUint32 aPosition);
	TUint32 Position(CSource* aSource) const;
	void ReserveToneL(CSource* aSource, const RMessage2& aMessage);
	void ReserveCaptureL(CSource* aSource, const RMessage2& aMessage);
	void Stopped();
	void Failed(CSpeaker& aSpeaker, TInt aError);
private:
	CSession2* NewSessionL(const TVersion& aVersion, const RMessage2& aMessage) const;
	static TInt Shutdown(TAny*);
	struct TEffect {
		RPointerArray<CSource> iClients;
		TMediaEffect iState;
	};
	void PublishEffect(TEffect& aEffect, const TMediaEffect& aState);
	void AdmitTone();
	TEffect iEffects[EEffectCount];
	CReverb* iRoom;
	TBool iRoomDirty;
	TInt iGains[5];
	TMdaifEqualizer iOverlayEqualizer;
	RPointerArray<CSource> iSources;
	mutable TInt iSessions;
	CSpeaker* iSpeaker;
	CSpeaker* iSecondary;
	CSource* iSecondSource;
	CSource* iCapture;
	CSource* iTone;
	CSource* iNextTone;
	CPeriodic* iIdle;
	TInt iHistory[KTaps];
	TInt iMonoCount;
	TInt iRate;
};

class CSource : public CSession2 {
public:
	explicit CSource(CMixer& aMixer) : iMixer(aMixer) {}
	~CSource();
	void Mix(TInt64* aSum, TInt aCount);
	void Direct(TInt32* aOutput);
	void Finish(TInt aError);
	void ScheduleL(TUint32 aPosition);
	void Retire();
private:
	friend class CMixer;
	void ServiceL(const RMessage2& aMessage);
	CMixer& iMixer;
	RMessage2 iRequest;
	RMessage2 iDrain;
	TResampler iConverter;
	void Notify();
	RMessage2 iWatch;
	TEffectChange iChange;
	TEffectType iEffect;
	TInt iSourceRate;
	TBool iConvert;
	TBool iExpandMono;
	TInt iQueueLimit;
	TInt16* iData;
	TInt iOffset;
	TInt iCount;
	TInt iVolume;
	TInt iBalance;
	TBool iFiniteTone;
	TBool iQueued;
	TInt iPrimeWrites;
	TBool iPrebuffer;
	TBool iOverlay;
	TInt iLeft;
	TInt iRight;
	TInt iPacketBytes;
	struct TContribution {
		TUint32 iEnd;
		TInt iFrames;
	};
	enum { KHistory = 32 };
	TContribution iHistory[KHistory];
	TInt iHead;
	TInt iPending;
	TUint iPresented;
	TBool iLast;
	TBool iPaused;
	void Consume(TInt aCount);
	TInt iError;
};

CSource::~CSource() {
	Finish(KErrCancel);
	iMixer.Remove(this);
	User::Free(iData);
}

void CSource::Finish(TInt aError) {
	iError = aError;
	iCount = 0;
	if (!iRequest.IsNull())
		iRequest.Complete(aError);
	if (!iDrain.IsNull())
		iDrain.Complete(aError);
}

void CSource::Retire() {
	TUint32 position = iMixer.Position(this);
	while (iPending && TInt(position - iHistory[iHead].iEnd) >= 0) {
		iPresented += iHistory[iHead].iFrames;
		iHead = (iHead + 1) % KHistory;
		--iPending;
	}
	if (!iPaused && !iPending && !iCount && (iLast || iPresented) && !iError)
		Finish(KErrUnderflow);
}

void CSource::ScheduleL(TUint32 aPosition) {
	Retire();
	if (!iQueued || iPaused)
		return;
	TBool mono = iPacketBytes == KMonoBytes;
	TInt frames = mono ? iCount : iCount / 2;
	if (frames && !iPresented && !iPending && !iLast) {
		TInt target = mono ? KPrimeFrames / KInterpolation : KPrimeFrames;
		if (iConvert)
			target = iConverter.InputFrames(KPrimeFrames);
		TInt limit = iOverlay ? KMaxPrimeWrites : 1;
		if (frames < target && iPrimeWrites < limit) {
			++iPrimeWrites;
			return;
		}
	}
	TInt step = mono ? KInputFrames : KBlockFrames;
	for (TInt i = 0; i < KBlocks && frames; ++i) {
		if (iPending == KHistory)
			User::Leave(KErrOverflow);
		TContribution& item = iHistory[(iHead + iPending++) % KHistory];
		if (iConvert)
			step = iConverter.InputFrames((i + 1) * KBlockFrames) - iConverter.InputFrames(i * KBlockFrames);
		item.iFrames = Min(step, frames);
		frames -= item.iFrames;
		item.iEnd = aPosition + (i + 1) * 5;
		if ((mono || iConvert) && iLast && !frames)
			item.iEnd += 5;
	}
}

void CSource::ServiceL(const RMessage2& aMessage) {
	if (aMessage.Function() >= EOpenMediaEffect && aMessage.Function() <= ECancelMediaEffect) {
		iMixer.EffectL(this, aMessage);
		return;
	}
	if (aMessage.Function() == EPosition) {
		Retire();
		TPckgC<TUint> value(iPresented);
		aMessage.WriteL(0, value);
		aMessage.Complete(KErrNone);
		return;
	}
	if (aMessage.Function() == EPause) {
		iPaused = aMessage.Int0();
		aMessage.Complete(KErrNone);
		return;
	}
	if (aMessage.Function() == EGain) {
		TInt volume = aMessage.Int0();
		TInt balance = aMessage.Int1();
		if (volume < 0 || volume > KMaxVolume || balance < 0 || balance > 100)
			User::Leave(KErrArgument);
		if ((iPacketBytes == KMonoBytes || iExpandMono) && balance != 50)
			User::Leave(KErrNotSupported);
		iVolume = volume;
		iBalance = balance;
		if (iQueued)
			iMixer.UpdateVolume();
		aMessage.Complete(KErrNone);
		return;
	}
	if (aMessage.Function() == ERemove) {
		Finish(KErrCancel);
		aMessage.Complete(KErrNone);
		return;
	}
	if (aMessage.Function() == EReserveTone) {
		iMixer.ReserveToneL(this, aMessage);
		return;
	}
	if (aMessage.Function() == EReserveCapture) {
		iMixer.ReserveCaptureL(this, aMessage);
		return;
	}
	if (aMessage.Function() == EConfigure) {
		if (iPacketBytes)
			User::Leave(KErrInUse);
		TInt rate = aMessage.Int0();
		TInt channels = aMessage.Int1();
		if (channels != 1 && (channels != 2 || rate == ERate8000))
			User::Leave(KErrArgument);
		iPrebuffer = aMessage.Int2() && channels == 2;
		TInt frames = iPrebuffer ? KDecoderFrames : KMaxInputFrames;
		iQueueLimit = rate == ERate8000 ? KMonoBytes : frames * 2 * sizeof(TInt16);
		TInt bytes = rate == ERate8000 ? KMonoBytes : KStereoBytes;
		TInt16* data = static_cast<TInt16*>(User::AllocLC(iQueueLimit + bytes));
		iMixer.ConfigureL(this, rate);
		CleanupStack::Pop(data);
		iData = data;
		iExpandMono = channels == 1 && rate != ERate8000;
		iPacketBytes = bytes;
		iSourceRate = rate;
		aMessage.Complete(KErrNone);
		return;
	}
	if (!iPacketBytes)
		User::Leave(KErrNotReady);
	if (aMessage.Function() == EWaitForDrain) {
		User::LeaveIfError(iError);
		if (!iDrain.IsNull())
			User::Leave(KErrInUse);
		iDrain = aMessage;
		return;
	}
	if (aMessage.Function() != EQueue)
		User::Leave(KErrNotSupported);
	User::LeaveIfError(iError);
	if (!iRequest.IsNull())
		User::Leave(KErrInUse);
	if (iOffset) {
		Mem::Move(iData, iData + iOffset, iCount * sizeof(TInt16));
		iOffset = 0;
	}
	TPtr8 packet(reinterpret_cast<TUint8*>(iData + iCount), iExpandMono ? KMonoBytes : iPacketBytes);
	aMessage.ReadL(0, packet);
	TInt frameBytes = iPacketBytes == KMonoBytes || iExpandMono ? 2 : 4;
	TBool last = aMessage.Int1();
	if ((!packet.Length() && !last) || packet.Length() % frameBytes)
		User::Leave(KErrArgument);
	TInt samples = packet.Length() / sizeof(TInt16);
	if (iExpandMono) {
		TInt16* data = iData + iCount;
		for (TInt i = samples - 1; i >= 0; --i)
			data[2 * i] = data[2 * i + 1] = data[i];
		samples *= 2;
	}
	if (!iQueued && (!iPrebuffer || last || iCount + samples >= KDecoderFrames * 2)) {
		iMixer.QueuedL(this);
		iQueued = ETrue;
		iMixer.UpdateVolume();
	}
	iCount += samples;
	if (last && !iCount && iPending && (iPacketBytes == KMonoBytes || iConvert))
		iHistory[(iHead + iPending - 1) % KHistory].iEnd += 5;
	iLast = last;
	if (!iLast && iCount * TInt(sizeof(TInt16)) <= iQueueLimit)
		aMessage.Complete(KErrNone);
	else
		iRequest = aMessage;
}

void CSource::Mix(TInt64* aSum, TInt aCount) {
	if (iPaused || !iPending)
		return;
	if (iConvert) {
		TInt channels = iPacketBytes == KMonoBytes ? 1 : 2;
		TInt used = iConverter.Mix(aSum, aCount / 2, iData + iOffset, iCount / channels, channels, iLeft, iRight);
		Consume(used * channels);
		return;
	}
	TInt count = Min(iCount, aCount);
	if (iLeft == iRight) {
		Accumulate(aSum, iData + iOffset, count, iLeft);
	} else {
		for (TInt i = 0; i < count; i += 2) {
			aSum[i] += iData[iOffset + i] * iLeft;
			aSum[i + 1] += iData[iOffset + i + 1] * iRight;
		}
	}
	Consume(count);
}

void CSource::Direct(TInt32* aOutput) {
	if (iPaused || !iPending)
		return;
	TInt frames = Min(iCount / 2, KFrames);
	const TInt16* data = iData + iOffset;
	for (TInt i = 0; i < frames; ++i) {
		TInt offset = i / KBlockFrames * KBlockFrames * 2 + i % KBlockFrames;
		if (iLeft == KUnity && iRight == KUnity) {
			aOutput[offset] = data[2 * i] * 256;
			aOutput[offset + KBlockFrames] = data[2 * i + 1] * 256;
		} else {
			aOutput[offset] = Pack(data[2 * i] * iLeft);
			aOutput[offset + KBlockFrames] = Pack(data[2 * i + 1] * iRight);
		}
	}
	Consume(frames * 2);
}

void CSource::Consume(TInt count) {
	iCount -= count;
	iOffset += count;
	if (!iLast && iCount * TInt(sizeof(TInt16)) <= iQueueLimit && !iRequest.IsNull())
		iRequest.Complete(KErrNone);
}

CMixer::CMixer() : CServer2(EPriorityStandard) {
}

CMixer::~CMixer() {
	delete iIdle;
	delete iSecondary;
	delete iSpeaker;
	iSources.Close();
	delete iRoom;
	for (TInt i = 0; i < EEffectCount; ++i)
		iEffects[i].iClients.Close();
}

void CMixer::StartL() {
	for (TInt i = 0; i < 5; ++i)
		iGains[i] = 4096;
	for (TInt i = 0; i < EEffectCount; ++i)
		iEffects[i].iState.iWritable = ETrue;
	iEffects[EReverb].iState.iRoom = KDefaultRoom;
	iEffects[EWidening].iState.iWidth = 100;
	iSpeaker = new (ELeave) CSpeaker(*this, EFalse);
	iSecondary = new (ELeave) CSpeaker(*this, ETrue);
	iIdle = CPeriodic::NewL(EPriorityLow);
	CServer2::StartL(KMixerName);
	iIdle->Start(5000000, 5000000, TCallBack(Shutdown, NULL));
}

TInt CMixer::Shutdown(TAny*) {
	CActiveScheduler::Stop();
	return 0;
}

CSession2* CMixer::NewSessionL(const TVersion&, const RMessage2& aMessage) const {
	TSecurityPolicy host(TSecureId(0x101f457f), ECapabilityMultimediaDD, ECapabilityCommDD);
	if (!host.CheckPolicy(aMessage) || aMessage.VendorId() != TVendorId(0x101fb657))
		User::Leave(KErrPermissionDenied);
	CSource* source = new (ELeave) CSource(*const_cast<CMixer*>(this));
	++iSessions;
	iIdle->Cancel();
	return source;
}

// The driver cuts a tone when the playback under it closes. So a tone keeps the speaker open and waits for one
// that is closing already. Tones do not mix: the next one waits for the end of a finite tone.
void CMixer::ReserveToneL(CSource* aSource, const RMessage2& aMessage) {
	if (iNextTone || iCapture || aSource == iTone || aSource->iPacketBytes || (iTone && !iTone->iFiniteTone))
		User::Leave(KErrInUse);
	aSource->iFiniteTone = aMessage.Int0();
	aSource->iRequest = aMessage;
	if (iTone) {
		iNextTone = aSource;
		return;
	}
	iTone = aSource;
	if (!iSpeaker->IsStopping())
		AdmitTone();
}

void CMixer::AdmitTone() {
	if (iTone && !iTone->iRequest.IsNull())
		iTone->iRequest.Complete(KErrNone);
}

void CMixer::ReserveCaptureL(CSource* aSource, const RMessage2& aMessage) {
	if (iCapture || aSource->iPacketBytes || aSource == iTone || aSource == iNextTone)
		User::Leave(KErrInUse);
	if ((iTone && !iTone->iFiniteTone) || (iNextTone && !iNextTone->iFiniteTone))
		User::Leave(KErrInUse);
	for (TInt i = 0; i < iSources.Count(); ++i) {
		CSource& source = *iSources[i];
		if (!source.iError && (!source.iLast || source.iPaused))
			User::Leave(KErrInUse);
	}
	iCapture = aSource;
	iCapture->iRequest = aMessage;
	Stopped();
}

void CMixer::Stopped() {
	if (!iSpeaker->IsActive())
		AdmitTone();
	if (!iTone && iCapture && !iCapture->iRequest.IsNull() && !iSpeaker->IsActive() && !iSecondary->IsActive())
		iCapture->iRequest.Complete(KErrNone);
}

void CSource::Notify() {
	if (iWatch.IsNull() || (!iChange.iParameters && !iChange.iEnabledChanged && !iChange.iRightsChanged))
		return;
	TPckgC<TEffectChange> packet(iChange);
	TInt error = iWatch.Write(0, packet);
	if (!error) {
		iChange.iParameters = 0;
		iChange.iEnabledChanged = EFalse;
		iChange.iRightsChanged = EFalse;
	}
	iWatch.Complete(error);
}

static TInt TReverb::* const KRoomParameters[] = {
	&TReverb::iDecayHF, &TReverb::iDecayMs, &TReverb::iDensity, &TReverb::iDiffusion,
	&TReverb::iReflectionsDelay, &TReverb::iReflections, &TReverb::iReverbDelay,
	&TReverb::iReverb, &TReverb::iRoomHF, &TReverb::iRoom
};

void CMixer::PublishEffect(TEffect& aEffect, const TMediaEffect& aState) {
	TUint parameters = 0;
	if (&aEffect == &iEffects[EEqualizer] || &aEffect == &iEffects[EBassBoost]) {
		TBool bass = &aEffect == &iEffects[EBassBoost];
		const TMediaEffect& eq = bass ? iEffects[EEqualizer].iState : aState;
		TBool boost = bass ? aState.iEnabled : iEffects[EBassBoost].iState.iEnabled;
		static const TInt gainQ12[] = {
			1029, 1154, 1295, 1453, 1631, 1830, 2053, 2303, 2584, 2900, 3254, 3651, 4096,
			4596, 5157, 5786, 6492, 7284, 8173, 9170, 10289, 11544, 12953, 14533, 16306
		};
		for (TInt i = 0; i < 5; ++i) {
			if (aState.iLevel[i] != aEffect.iState.iLevel[i])
				parameters |= 1u << i;
			TInt level = eq.iEnabled ? eq.iLevel[i] : 0;
			if (!i && boost)
				level = Min(1200, level + 900);
			TInt index = (level + 1200) / 100;
			TInt fraction = (level + 1200) % 100;
			iGains[i] = gainQ12[index];
			if (fraction)
				iGains[i] += (gainQ12[index + 1] - gainQ12[index]) * fraction / 100;
		}
		iOverlayEqualizer.SetGains(iGains);
	} else if (&aEffect == &iEffects[EReverb]) {
		for (TUint i = 0; i < sizeof(KRoomParameters) / sizeof(KRoomParameters[0]); ++i) {
			TInt TReverb::*field = KRoomParameters[i];
			if (aState.iRoom.*field != aEffect.iState.iRoom.*field)
				parameters |= 1u << i;
		}
		if (parameters || aState.iEnabled != aEffect.iState.iEnabled)
			iRoomDirty = ETrue;
		if (!aState.iEnabled) {
			delete iRoom;
			iRoom = NULL;
		}
	} else if (aState.iWidth != aEffect.iState.iWidth) {
		parameters = 1;
	}
	for (TInt i = 0; i < aEffect.iClients.Count(); ++i) {
		TEffectChange& change = aEffect.iClients[i]->iChange;
		TBool writable = !i || aState.iWritable;
		change.iRightsChanged |= change.iState.iWritable != writable;
		change.iEnabledChanged |= aEffect.iState.iEnabled != aState.iEnabled;
		change.iParameters |= parameters;
		change.iState = aState;
		change.iState.iWritable = writable;
		aEffect.iClients[i]->Notify();
	}
	aEffect.iState = aState;
}

void CMixer::EffectL(CSource* aSource, const RMessage2& aMessage) {
	if (aMessage.Function() == EOpenMediaEffect) {
		TInt type = aMessage.Int1();
		if (type < 0 || type >= EEffectCount)
			User::Leave(KErrArgument);
		if (type != aSource->iEffect && iEffects[aSource->iEffect].iClients.Find(aSource) >= 0)
			User::Leave(KErrInUse);
		aSource->iEffect = TEffectType(type);
	}
	TEffect& effect = iEffects[aSource->iEffect];
	TInt index = effect.iClients.Find(aSource);
	if (aMessage.Function() == EOpenMediaEffect) {
		if (index == KErrNotFound) {
			index = effect.iClients.Count();
			effect.iClients.AppendL(aSource);
			aSource->iChange.iState = effect.iState;
			aSource->iChange.iState.iWritable = !index || effect.iState.iWritable;
		}
		TPckgC<TMediaEffect> packet(aSource->iChange.iState);
		aMessage.WriteL(0, packet);
	} else if (index == KErrNotFound) {
		User::Leave(KErrNotReady);
	} else if (aMessage.Function() == EWatchMediaEffect) {
		if (!aSource->iWatch.IsNull())
			User::Leave(KErrInUse);
		aSource->iWatch = aMessage;
		aSource->Notify();
		return;
	} else if (aMessage.Function() == ECancelMediaEffect) {
		if (!aSource->iWatch.IsNull())
			aSource->iWatch.Complete(KErrCancel);
	} else {
		if (!aSource->iChange.iState.iWritable)
			User::Leave(KErrAccessDenied);
		TPckgBuf<TMediaEffect> packet;
		aMessage.ReadL(0, packet);
		if (packet.Length() != sizeof(TMediaEffect) || (packet().iEnabled != 0 && packet().iEnabled != 1))
			User::Leave(KErrArgument);
		for (TInt i = 0; i < 5; ++i)
			if (packet().iLevel[i] < -1200 || packet().iLevel[i] > 1200)
				User::Leave(KErrArgument);
		if (aSource->iEffect == EReverb) {
			if (!CReverb::Valid(packet().iRoom))
				User::Leave(KErrArgument);
			TReverb room = KDefaultRoom;
			for (TUint i = 0; i < sizeof(KRoomParameters) / sizeof(KRoomParameters[0]); ++i) {
				TInt TReverb::*field = KRoomParameters[i];
				room.*field = packet().iRoom.*field;
			}
			packet().iRoom = room;
			if (packet().iEnabled && !iRoom)
				iRoom = new (ELeave) CReverb;
		}
		packet().iWritable = EFalse;
		PublishEffect(effect, packet());
	}
	aMessage.Complete(KErrNone);
}

void CMixer::Remove(CSource* aSource) {
	if (!aSource->iWatch.IsNull())
		aSource->iWatch.Complete(KErrCancel);
	TEffect& effect = iEffects[aSource->iEffect];
	TInt index = effect.iClients.Find(aSource);
	if (index != KErrNotFound) {
		effect.iClients.Remove(index);
		if (!effect.iClients.Count()) {
			TMediaEffect flat = {};
			flat.iWritable = ETrue;
			if (aSource->iEffect == EWidening)
				flat.iWidth = 100;
			if (aSource->iEffect == EReverb)
				flat.iRoom = KDefaultRoom;
			PublishEffect(effect, flat);
		} else if (!index) {
			PublishEffect(effect, effect.iState);
		}
	}
	if (aSource == iNextTone)
		iNextTone = NULL;
	if (aSource == iTone) {
		iTone = iNextTone;
		iNextTone = NULL;
		if (!iSources.Count() && !iTone)
			iSpeaker->Stop();
		Stopped();
	}
	if (aSource == iCapture)
		iCapture = NULL;
	index = iSources.Find(aSource);
	if (index != KErrNotFound) {
		iSources.Remove(index);
		UpdateVolume();
		if (aSource == iSecondSource) {
			iSecondSource = NULL;
			iSecondary->Stop();
		}
		if (!iSources.Count() && !iTone)
			iSpeaker->Stop();
		if (!aSource->iConvert && aSource->iPacketBytes == KMonoBytes && !--iMonoCount)
			Mem::FillZ(iHistory, sizeof(iHistory));
	}
	if (!--iSessions)
		iIdle->Start(1000000, 1000000, TCallBack(Shutdown, NULL));
}

void CMixer::ConfigureL(CSource* aSource, TInt aRate) {
	if (iCapture || aSource == iTone || aSource == iNextTone)
		User::Leave(KErrInUse);
	if (aRate != ERate8000 && aRate != ERate32000 && aRate != ERate44100 && aRate != ERate48000)
		User::Leave(KErrNotSupported);
	if (iSources.Count() >= KMaxSources)
		User::Leave(KErrOverflow);
	if (iSpeaker->CanAddStream() && !iSecondary->IsActive() && !iSecondSource) {
		for (TInt i = 0; i < iSources.Count(); ++i) {
			if (iSources[i]->iPresented && !iSources[i]->iError) {
				aSource->iOverlay = ETrue;
				break;
			}
		}
	}
	iSources.AppendL(aSource);
	if (iSources.Count() == 1) {
		iRoomDirty = ETrue;
		TInt rate = UserSvr::HalFunction(EHalGroupSound, KSoundHalSpeakerRateHz, NULL, NULL);
		if (rate == 44100 || rate == 48000) {
			iRate = rate == 44100 ? ERate44100 : ERate48000;
		} else {
			iRate = aRate == ERate44100 ? ERate44100 : ERate48000;
		}
	}
	if (aRate == iRate)
		return;
	if (aRate == ERate8000 && iRate == ERate48000) {
		++iMonoCount;
		return;
	}
	aSource->iConvert = ETrue;
	if (aRate == ERate8000) {
		aSource->iConverter.Configure(80, 441, KPhases441);
	} else if (aRate == ERate32000) {
		if (iRate == ERate44100)
			aSource->iConverter.Configure(320, 441, KPhases441);
		else
			aSource->iConverter.Configure(2, 3, KPhases3);
	} else if (aRate == ERate44100) {
		aSource->iConverter.Configure(147, 160, KPhases160);
	} else {
		aSource->iConverter.Configure(160, 147, KPhases147);
	}
}

void CMixer::UpdateVolume() {
	if (!iSources.Count())
		return;
	TInt peak = 0;
	for (TInt i = 0; i < iSources.Count(); ++i)
		if (iSources[i]->iQueued)
			peak = Max(peak, iSources[i]->iVolume);
	iSpeaker->iVolume = peak;
	for (TInt i = 0; i < iSources.Count(); ++i) {
		CSource& source = *iSources[i];
		if (!source.iQueued)
			continue;
		TInt gain = peak ? source.iVolume * KUnity / peak : 0;
		if (source.iPacketBytes == KMonoBytes || source.iExpandMono)
			gain /= 2;
		source.iLeft = gain * Min(source.iBalance, 50) / 50;
		source.iRight = gain * Min(100 - source.iBalance, 50) / 50;
	}
}

void CMixer::QueuedL(CSource* aSource) {
	if (!iEffects[EEqualizer].iClients.Count() && !iEffects[EWidening].iClients.Count() &&
		!iEffects[EBassBoost].iClients.Count() && !iEffects[EReverb].iClients.Count() &&
		aSource->iOverlay && !aSource->iConvert && aSource->iPacketBytes == KStereoBytes && !iSecondary->IsActive() &&
		!iSecondSource && iSpeaker->CanAddStream()) {
		TRAPD(r, iSecondary->StartL(iRate));
		if (r == KErrNone) {
			iOverlayEqualizer.Reset();
			iOverlayEqualizer.SetGains(iGains);
			iSecondSource = aSource;
			return;
		}
	}
	iSpeaker->StartL(iRate);
}

void CMixer::Failed(CSpeaker& aSpeaker, TInt aError) {
	Stopped();
	if (&aSpeaker == iSecondary) {
		if (iSecondSource && (iSecondSource->iPending || iSecondSource->iPresented))
			iSecondSource->Finish(aError);
		iSecondSource = NULL;
		return;
	}
	for (TInt i = 0; i < iSources.Count(); ++i)
		iSources[i]->Finish(aError);
	iSecondary->Stop();
}

TUint32 CMixer::Position(CSource* aSource) const {
	return (aSource == iSecondSource ? iSecondary : iSpeaker)->Position();
}

void CMixer::RenderL(CSpeaker& aSpeaker, TInt32* aOutput, TUint32 aPosition) {
	if (&aSpeaker == iSecondary) {
		Mem::FillZ(aOutput, KFrames * 2 * sizeof(TInt32));
		iSecondSource->ScheduleL(aPosition);
		if (iOverlayEqualizer.IsEnabled() && !iSecondSource->iPaused && iSecondSource->iPending) {
			TUint16* data = reinterpret_cast<TUint16*>(iSecondSource->iData + iSecondSource->iOffset);
			iOverlayEqualizer.Process(data, Min(iSecondSource->iCount, 2 * KFrames), iRate == ERate44100, ETrue);
		}
		iSecondSource->Direct(aOutput);
		return;
	}
	AdmitTone();
	for (TInt i = 0; i < 5; ++i)
		aSpeaker.iGains[i] = iGains[i];
	aSpeaker.iWidening = iEffects[EWidening].iState.iEnabled && iEffects[EWidening].iState.iWidth;
	if (iRoom && iRoomDirty) {
		iRoom->Configure(iEffects[EReverb].iState.iRoom, iRate == ERate44100 ? 44100 : 48000);
		iRoomDirty = EFalse;
	}
	CSource* direct = NULL;
	TInt count = 0;
	for (TInt i = 0; i < iSources.Count(); ++i) {
		if (iSources[i] == iSecondSource)
			continue;
		direct = iSources[i];
		direct->ScheduleL(aPosition);
		++count;
	}
	if (!iMonoCount && count <= 1 && (!direct || !direct->iConvert)) {
		Mem::FillZ(aOutput, KFrames * 2 * sizeof(TInt32));
		if (direct)
			direct->Direct(aOutput);
		if (iRoom)
			iRoom->Process(aOutput, KBlocks);
		return;
	}
	for (TInt block = 0; block < KBlocks; ++block) {
		TInt64 mixed[KBlockFrames * 2] = {};
		TInt64 sum[KInputFrames] = {};
		for (TInt i = 0; i < iSources.Count(); ++i) {
			CSource* source = iSources[i];
			if (source == iSecondSource)
				continue;
			if (!source->iConvert && source->iPacketBytes == KMonoBytes) {
				source->Mix(sum, KInputFrames);
			} else {
				source->Mix(mixed, KBlockFrames * 2);
			}
		}
		if (iMonoCount)
			Interpolate(sum, KInputFrames, iHistory, mixed);
		for (TInt frame = 0; frame < KBlockFrames; ++frame) {
			aOutput[frame] = Pack(mixed[2 * frame]);
			aOutput[frame + KBlockFrames] = Pack(mixed[2 * frame + 1]);
		}
		if (iRoom)
			iRoom->Process(aOutput, 1);
		aOutput += KBlockFrames * 2;
	}
}

GLDEF_C TInt E32Main() {
	RThread().SetPriority(EPriorityAbsoluteHigh);
	CTrapCleanup* cleanup = CTrapCleanup::New();
	if (!cleanup) {
		RProcess::Rendezvous(KErrNoMemory);
		return KErrNoMemory;
	}
	CActiveScheduler scheduler;
	CActiveScheduler::Install(&scheduler);
	CMixer* mixer = new CMixer;
	TInt result = KErrNoMemory;
	if (mixer)
		TRAP(result, mixer->StartL());
	RProcess::Rendezvous(result);
	if (!result)
		CActiveScheduler::Start();
	delete mixer;
	CActiveScheduler::Install(NULL);
	delete cleanup;
	return result;
}
