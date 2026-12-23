#include <kernel/kern_priv.h>
#include <pmb8876_dsp.h>
#include "midi.h"
#include "midi_channel.h"

// At 88200 ticks/s, 160 samples take 441, 320 or 294 ticks at 32, 44.1 or 48 kHz.
const TInt KMidiTicksPerSecond = 88200;
const TInt KMidiTicksPerSlot = KMidiTicksPerSecond / 200;
const TInt KMidiUnitsPerSlot = KMidiTicksPerSlot * KMidiNormalRate;

class DMidiChannel : public DLogicalChannel {
public:
	DMidiChannel();
	~DMidiChannel();
	TInt DoCreate(TInt aUnit, const TDesC8* aInfo, const TVersion& aVersion);
	void HandleMsg(TMessageBase* aMessage);
private:
	TInt Play(TRequestStatus* aStatus, const TAny* aEvents, const TAny* aStart);
	static void BankReady(TInt aResult);
	static void Opened(TInt aResult);
	static void Refill(TAny* aSelf);
	static void Timeout(TAny* aSelf);
	TInt BeginPass(const TAny* aEvents);
	TInt64 PositionUnits(TUint32 aNow) const;
	void UpdateRate(TInt aRate);
	void Advance(TInt aTicks);
	TInt Fill();
	friend void InterruptMidi(TInt aReason);
	void Finish(TInt aResult);
	DThread* iClient;
	TRequestStatus* iStatus;
	const TAny* iEvents;
	TInt iBytes;
	TInt iOffset;
	TMidiEvent iBuffer[32];
	TInt iIndex;
	TInt iCount;
	TUint32 iStarted;
	TMidiStart iStart;
	TInt iRepeats;
	TInt iPass;
	static const TInt KMessageCount = 64;
	TMidiEvent iMessages[KMessageCount];
	TInt iHead;
	TInt iPending;
	TBool iRetryEvent;
	TInt64 iSilenceTicks;
	TInt64 iGapTicks;
	TInt iSlotTicks;
	TInt64 iScoreUnits;
	TInt64 iClockUnits;
	TInt iRate;
	TInt iPlaybackRate;
	TInt iQuarterUs;
	TInt iBpm;
	TBool iStartedPass;
	TInt64 iRampTicks;
	TInt64 iFadeTicks;
	TInt64 iElapsedTicks;
	TInt iGain;
	TInt iFadeGain;
	TUint32 iLast;
	TInt iDrain;
	TBool iOpen;
	TInt iVolume;
	TInt iBalance;
	TInt iPitchCents;
	TMidiSynth iSynth;
	TUint16 iFrame[KDspMidiFrameWords];
	TDfc iReady;
	TDfc iTimeout;
	NTimer iTimer;
};

static TDfcQue* TheQueue;
static DMidiChannel* ThePlayer;
static TBool TheBankPending;

class DMidiDevice : public DLogicalDevice {
public:
	TInt Install() {
		iVersion = TVersion(1, 0, 0);
		return SetName(&KMidiDevice);
	}
	void GetCaps(TDes8& aCaps) const {
		aCaps.Zero();
	}
	TInt Create(DLogicalChannelBase*& aChannel) {
		aChannel = new DMidiChannel;
		return aChannel ? KErrNone : KErrNoMemory;
	}
};

TInt InstallMidi(TDfcQue* aQueue) {
	DMidiDevice* device = new DMidiDevice;
	if (!device)
		return KErrNoMemory;
	TheQueue = aQueue;
	NKern::ThreadEnterCS();
	TInt r = Kern::InstallLogicalDevice(device);
	NKern::ThreadLeaveCS();
	return r;
}

DMidiChannel::DMidiChannel()
	: iClient(&Kern::CurrentThread()), iRate(KMidiNormalRate), iPlaybackRate(KMidiNormalRate), iQuarterUs(KMidiDefaultUs),
	iVolume(-1), iReady(Refill, this, TheQueue, 1), iTimeout(Timeout, this, TheQueue, 1) {
	iClient->Open();
}

DMidiChannel::~DMidiChannel() {
	iClient->Close(NULL);
}

TInt DMidiChannel::DoCreate(TInt /*aUnit*/, const TDesC8* /*aInfo*/, const TVersion& aVersion) {
	if (!Kern::CurrentThreadHasCapability(ECapabilityMultimediaDD, __PLATSEC_DIAGNOSTIC_STRING("Siemens MIDI")))
		return KErrPermissionDenied;
	if (!iDevice->QueryVersionSupported(aVersion))
		return KErrNotSupported;
	SetDfcQ(TheQueue);
	iMsgQ.Receive();
	return KErrNone;
}

void DMidiChannel::HandleMsg(TMessageBase* aMessage) {
	TThreadMessage& msg = *static_cast<TThreadMessage*>(aMessage);
	TInt id = msg.iValue;
	if (id == TInt(ECloseMsg)) {
		Finish(KErrCancel);
		msg.Complete(KErrNone, EFalse);
		return;
	}
	if (msg.Client() != iClient) {
		msg.Complete(KErrAccessDenied, ETrue);
		return;
	}
	if (id == KMaxTInt) {
		Finish(KErrCancel);
	} else if (id == EMidiRate) {
		TInt rate = msg.Int0();
		if (rate < KMidiMinRate || rate > KMidiMaxRate) {
			msg.Complete(KErrArgument, ETrue);
			return;
		}
		UpdateRate(rate);
		msg.Complete(KErrNone, ETrue);
		return;
	} else if (id == EMidiGetTempo) {
		msg.Complete(iBpm || msg.Int0() ? iBpm : MidiBpm(iQuarterUs), ETrue);
		return;
	} else if (id == EMidiTempo) {
		TInt bpm = msg.Int0();
		TInt us = msg.Int1();
		if ((bpm && (bpm < 4 || bpm > 2048)) || us < 0 || us > 0xffffff) {
			msg.Complete(KErrArgument, ETrue);
			return;
		}
		if (us)
			iQuarterUs = us;
		iBpm = bpm;
		UpdateRate(iPlaybackRate);
		msg.Complete(KErrNone, ETrue);
		return;
	} else if (id == EMidiPitch) {
		TInt cents = msg.Int0();
		if (cents < -KMidiMaxPitchCents || cents > KMidiMaxPitchCents) {
			msg.Complete(KErrNotSupported, ETrue);
			return;
		}
		iPitchCents = cents;
		msg.Complete(KErrNone, ETrue);
		return;
	} else if (id == EMidiBalance) {
		TInt balance = msg.Int0();
		if (balance < -100 || balance > 100) {
			msg.Complete(KErrArgument, ETrue);
			return;
		}
		iBalance = balance;
		msg.Complete(KErrNone, ETrue);
		return;
	} else if (id == EMidiVolume) {
		TInt volume = msg.Int0();
		if (volume < 0 || volume > 15) {
			msg.Complete(KErrArgument, ETrue);
			return;
		}
		TInt r = iOpen ? DspSetMidiVolume(volume) : KErrNone;
		if (r == KErrNone)
			iVolume = volume;
		msg.Complete(r, ETrue);
		return;
	} else if (id == EMidiRepeats || id == EMidiRamp || id == EMidiFade) {
		TInt64 delay;
		TInt r = Kern::ThreadRawRead(iClient, msg.Ptr1(), &delay, sizeof(delay));
		if (r == KErrNone && (msg.Int0() < 0 || delay < 0))
			r = KErrArgument;
		if (r == KErrNone) {
			TInt64 ticks = (delay / 5000) * KMidiTicksPerSlot + ((delay % 5000) * KMidiTicksPerSlot + 2500) / 5000;
			if (id == EMidiRepeats) {
				iRepeats = msg.Int0();
				iSilenceTicks = ticks;
			} else if (id == EMidiRamp) {
				iRampTicks = ticks;
			} else if (ThePlayer != this || !iStartedPass || iDrain || !ticks) {
				r = KErrNotReady;
			} else {
				iFadeGain = iGain;
				iFadeTicks = ticks;
				iElapsedTicks = 0;
			}
		}
		msg.Complete(r, ETrue);
		return;
	} else if (id == EMidiPass) {
		msg.Complete(iPass, ETrue);
		return;
	} else if (id == EMidiMessage) {
		if (ThePlayer != this || iDrain || iFadeTicks) {
			msg.Complete(KErrNotReady, ETrue);
			return;
		}
		if (iPending == KMessageCount) {
			msg.Complete(KErrOverflow, ETrue);
			return;
		}
		TMidiEvent& event = iMessages[(iHead + iPending) % KMessageCount];
		TInt r = Kern::ThreadRawRead(iClient, msg.Ptr0(), &event, sizeof(event));
		if (r != KErrNone) {
			msg.Complete(r, ETrue);
			return;
		}
		if (event.iStatus < 0x80 || event.iStatus >= 0xf0 || event.iFirst >= 128 || event.iSecond >= 128) {
			msg.Complete(KErrArgument, ETrue);
			return;
		}
		++iPending;
		msg.Complete(iPass, ETrue);
		return;
	} else if (id == EMidiPosition) {
		TInt64 position = 0;
		if (ThePlayer == this) {
			position = iStart.iPosition;
			if (iStartedPass)
				position += PositionUnits(NKern::TickCount()) / KMidiUnitsPerSlot;
		}
		msg.Complete(TInt(Min(position, TInt64(KMaxTInt))), ETrue);
		return;
	} else if (id < 0) {
		TRequestStatus* status = static_cast<TRequestStatus*>(msg.Ptr0());
		TInt r = id == ~0 ? Play(status, msg.Ptr1(), msg.Ptr2()) : KErrNotSupported;
		if (r != KErrNone)
			Kern::RequestComplete(iClient, status, r);
	} else {
		msg.Complete(KErrNotSupported, ETrue);
		return;
	}
	msg.Complete(KErrNone, ETrue);
}

TInt DMidiChannel::BeginPass(const TAny* aEvents) {
	TInt bytes = Kern::ThreadGetDesLength(iClient, aEvents);
	if (bytes < 0)
		return bytes;
	if (!bytes || bytes % sizeof(TMidiEvent))
		return KErrArgument;
	iBytes = bytes;
	iEvents = aEvents;
	iOffset = 0;
	iCount = 0;
	iIndex = 0;
	iLast = 0;
	return KErrNone;
}

TInt DMidiChannel::Play(TRequestStatus* aStatus, const TAny* aEvents, const TAny* aStart) {
	if (ThePlayer)
		return KErrInUse;
	TInt result = BeginPass(aEvents);
	if (result != KErrNone)
		return result;
	iStart.iSong = static_cast<const TDesC8*>(aEvents);
	iStart.iPosition = 0;
	if (aStart) {
		TInt r = Kern::ThreadRawRead(iClient, aStart, &iStart, sizeof(iStart));
		if (r != KErrNone)
			return r;
	}
	if (!TheBankPending) {
		TInt r = Pmb8876Dsp::LoadMidiBank(TheQueue, BankReady);
		if (r != KErrNone && r != KRequestPending)
			return r;
		TheBankPending = r == KRequestPending;
	}
	ThePlayer = this;
	iStatus = aStatus;
	iDrain = 0;
	iScoreUnits = 0;
	iGapTicks = 0;
	iStartedPass = EFalse;
	iPass = 1;
	iHead = 0;
	iPending = 0;
	iRetryEvent = EFalse;
	iFadeTicks = 0;
	iElapsedTicks = 0;
	iGain = 15;
	if (!TheBankPending)
		BankReady(KErrNone);
	return KErrNone;
}

void DMidiChannel::BankReady(TInt aResult) {
	TheBankPending = EFalse;
	if (!ThePlayer)
		return;
	if (aResult == KErrNone) {
		aResult = DspOpenMidi(Opened, ThePlayer->iVolume);
		ThePlayer->iOpen = aResult == KErrNone || aResult == KRequestPending;
	}
	if (aResult != KRequestPending)
		Opened(aResult);
}

void DMidiChannel::Opened(TInt aResult) {
	if (aResult == KErrNone) {
		TInt rateHz = DspMidiRateHz();
		ThePlayer->iSynth.Reset(rateHz);
		ThePlayer->iSlotTicks = 160 * KMidiTicksPerSecond / rateHz;
		Refill(ThePlayer);
	} else {
		ThePlayer->iOpen = EFalse;
		ThePlayer->Finish(aResult);
	}
}

TInt64 DMidiChannel::PositionUnits(TUint32 aNow) const {
	TInt64 scaledUs = TInt64(aNow - iStarted) * NK_TICK_NUMERATOR_US;
	TInt64 ticks = scaledUs * KMidiTicksPerSlot / (5000 * NK_TICK_DENOMINATOR);
	if (ticks > (iScoreUnits - iClockUnits) / iRate)
		return iScoreUnits;
	return iClockUnits + ticks * iRate;
}

void DMidiChannel::UpdateRate(TInt aRate) {
	iPlaybackRate = aRate;
	if (iBpm) {
		TInt64 scaled = TInt64(aRate) * iBpm * iQuarterUs;
		aRate = Max(1, TInt((scaled + 30000000) / 60000000));
	}
	if (ThePlayer == this && iStartedPass && aRate != iRate) {
		TUint32 now = NKern::TickCount();
		iClockUnits = PositionUnits(now);
		iStarted = now;
	}
	iRate = aRate;
}

void DMidiChannel::Advance(TInt aTicks) {
	if (iGapTicks) {
		TInt silence = Min(iGapTicks, TInt64(aTicks));
		iGapTicks -= silence;
		aTicks -= silence;
	}
	iScoreUnits += TInt64(aTicks) * iRate;
}

TInt DMidiChannel::Fill() {
	TInt events = 0;
	TInt frame = iSlotTicks * (KDspMidiFrameWords / 64);
	if (iFadeTicks) {
		iElapsedTicks += frame;
		TUint64 left = Max(TInt64(0), iFadeTicks - iElapsedTicks);
		iGain = (iFadeGain * left + iFadeTicks / 2) / iFadeTicks;
	} else if (iElapsedTicks < iRampTicks) {
		iGain = (15 * TUint64(iElapsedTicks) + iRampTicks / 2) / iRampTicks;
	} else {
		iGain = 15;
	}
	TInt volume = DspMidiVoiceGain() && iVolume >= 0 ? iVolume : 15;
	if (!iFadeTicks)
		iElapsedTicks += frame;
	for (TInt i = 0; i < KDspMidiFrameWords; i += 64, Advance(iSlotTicks)) {
		iSynth.StartSlot(iFrame + i, (volume * iGain + 7) / 15, iBalance, iPitchCents);
		if (iFadeTicks || iGapTicks)
			continue;
		if (!iStartedPass) {
			iStarted = NKern::TickCount();
			iClockUnits = 0;
			iStartedPass = ETrue;
		}
		while (events < 256) {
			if (iPending && !iRetryEvent) {
				const TMidiEvent& message = iMessages[iHead];
				TInt r = iSynth.Event(message.iStatus, message.iFirst, message.iSecond);
				if (r == KErrOverflow)
					break;
				if (r != KErrNone)
					return r;
				iHead = (iHead + 1) % KMessageCount;
				--iPending;
				++events;
				continue;
			}
			if (iIndex == iCount) {
				if (iOffset == iBytes)
					break;
				TInt bytes = Min(iBytes - iOffset, TInt(sizeof(iBuffer)));
				TPtr8 chunk(reinterpret_cast<TUint8*>(iBuffer), bytes);
				TInt r = Kern::ThreadDesRead(iClient, iEvents, chunk, iOffset, KTruncateToMaxLength);
				if (r != KErrNone)
					return r;
				if (chunk.Length() != bytes)
					return KErrBadDescriptor;
				iOffset += bytes;
				iCount = bytes / sizeof(TMidiEvent);
				iIndex = 0;
			}
			const TMidiEvent& event = iBuffer[iIndex];
			if (event.iSlot < iLast || (event.iStatus != KMidiTempoEvent && event.iReserved))
				return KErrArgument;
			TInt64 due = TInt64(event.iSlot) * KMidiUnitsPerSlot;
			if (due > iScoreUnits)
				break;
			if (event.iStatus == 0xff && event.iFirst == 0x2f && !event.iSecond) {
				if (iIndex + 1 != iCount || iOffset != iBytes)
					return KErrArgument;
				if (iPass >= iRepeats) {
					++iIndex;
					break;
				}
				if (!iSynth.EndPass())
					break;
				TInt64 excess = (iScoreUnits - due) % (TInt64(iSlotTicks) * iRate);
				TInt r = BeginPass(iStart.iSong);
				if (r != KErrNone)
					return r;
				excess = excess * iPlaybackRate / iRate;
				iBpm = 0;
				iQuarterUs = KMidiDefaultUs;
				iRate = iPlaybackRate;
				++iPass;
				++events;
				iStart.iPosition = 0;
				TInt silence = Min(iSilenceTicks, excess / iRate);
				iGapTicks = iSilenceTicks - silence;
				iScoreUnits = excess - TInt64(silence) * iRate;
				iStartedPass = !iGapTicks;
				if (iGapTicks)
					break;
				iClockUnits = 0;
				iStarted = NKern::TickCount();
				continue;
			}
			TInt r = KErrNone;
			if (event.IsPattern()) {
				if (!iSynth.EndPass())
					break;
			} else if (event.iStatus != KMidiTempoEvent) {
				r = iSynth.Event(event.iStatus, event.iFirst, event.iSecond);
			}
			iRetryEvent = r == KErrOverflow;
			if (iRetryEvent)
				break;
			if (r != KErrNone)
				return r;
			if (event.IsPattern() || event.iStatus == KMidiTempoEvent) {
				TInt us = event.IsPattern() ? KMidiDefaultUs : event.QuarterUs();
				if (!us)
					return KErrArgument;
				iQuarterUs = us;
				if (event.iSlot && iBpm) {
					TInt64 excess = iScoreUnits - due;
					iScoreUnits = due + (excess / iRate) * iPlaybackRate + (excess % iRate) * iPlaybackRate / iRate;
					iBpm = 0;
					UpdateRate(iPlaybackRate);
				}
			}
			++events;
			iLast = event.iSlot;
			++iIndex;
		}
	}
	if (iFadeTicks && iElapsedTicks >= iFadeTicks)
		iDrain = 4;
	else if (iOffset == iBytes && iIndex == iCount)
		iDrain = 1;
	return KErrNone;
}

void DMidiChannel::Refill(TAny* aSelf) {
	DMidiChannel& player = *static_cast<DMidiChannel*>(aSelf);
	player.iTimer.Cancel();
	player.iTimeout.Cancel();
	if (player.iDrain == 6) {
		player.Finish(KErrNone);
		return;
	}
	TInt r = KErrNone;
	if (player.iDrain) {
		TMidiSynth::ReleaseFrame(player.iFrame);
		++player.iDrain;
	} else {
		r = player.Fill();
	}
	if (r == KErrNone)
		r = Pmb8876Dsp::WriteMidi(player.iFrame, &player.iReady);
	if (r == KErrNone)
		r = player.iTimer.OneShot(NKern::TimerTicks(100), player.iTimeout);
	if (r != KErrNone)
		player.Finish(r);
}

void DMidiChannel::Timeout(TAny* aSelf) {
	if (!DspRecoverMidiIrq())
		static_cast<DMidiChannel*>(aSelf)->Finish(KErrTimedOut);
}

void InterruptMidi(TInt aReason) {
	if (ThePlayer)
		ThePlayer->Finish(aReason);
}

void DMidiChannel::Finish(TInt aResult) {
	if (ThePlayer != this)
		return;
	iTimer.Cancel();
	iTimeout.Cancel();
	if (iOpen) {
		TInt r = Pmb8876Dsp::ClosePlayback(Pmb8876Dsp::IsMidiChannel(1) ? 1 : 0);
		if (aResult == KErrNone)
			aResult = r;
		iOpen = EFalse;
	}
	iReady.Cancel();
	ThePlayer = NULL;
	Kern::RequestComplete(iClient, iStatus, aResult);
}
