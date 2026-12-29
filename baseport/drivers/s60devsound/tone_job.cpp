#include "tone_job.h"
#include "../isi/tonesequence.h"

__ASSERT_COMPILE(KMaxVolume == KToneMaxVolume);
const TInt KMaxFrequencyHz = 22050;
const TInt KMaxKeyUs = 2550000;
const TInt KMaxSequenceBytes = 2008;

CToneJob::~CToneJob() {
	iTimer.Close();
	iStream.Close();
	iReservation.Close();
}

TToneNote& CToneJob::AddNoteL(TInt aFirstHz, TInt aSecondHz, TInt aDurationMs) {
	if (iCount == KToneMaxNotes)
		User::Leave(KErrTooBig);
	TToneNote& note = iNotes[iCount++];
	note.iFirstHz = aFirstHz;
	note.iSecondHz = aSecondHz;
	note.iDurationMs = aDurationMs;
	note.iLoopNotes = 0;
	note.iLoopCount = 0;
	return note;
}

void CToneJob::SetToneL(TInt aFirst, TInt aSecond, TInt64 aDuration) {
	if (aFirst <= 0 || aFirst >= KMaxFrequencyHz || aSecond < 0 || aSecond >= KMaxFrequencyHz)
		User::Leave(KErrArgument);
	if (aDuration <= 0)
		User::Leave(KErrArgument);
	TInt64 ms = (aDuration + 999) / 1000;
	TInt64 full = ms / KToneMaxMs;
	if (full > KToneLoopEndless)
		User::Leave(KErrArgument);
	if (full) {
		TToneNote& note = AddNoteL(aFirst, aSecond, KToneMaxMs);
		if (full > 1) {
			note.iLoopNotes = 1;
			note.iLoopCount = full - 1;
		}
	}
	TInt rest = ms % KToneMaxMs;
	if (rest)
		AddNoteL(aFirst, aSecond, rest);
}

void CToneJob::AddKeyL(TInt aFirstHz, TInt aSecondHz, TInt aDurationUs) {
	if (aDurationUs < 0 || aDurationUs > KMaxKeyUs)
		User::Leave(KErrArgument);
	if (aDurationUs)
		AddNoteL(aFirstHz, aSecondHz, (aDurationUs + 999) / 1000);
}

void CToneJob::SetDigitsL(const RMessage2& aMessage, const TDtmfLengths& aLengths) {
	TBuf<320> digits;
	aMessage.ReadL(2, digits);
	if (!digits.Length() || aLengths.iOn <= 0)
		User::Leave(KErrArgument);
	for (TInt i = 0; i < digits.Length(); ++i) {
		TChar digit(digits[i]);
		digit.UpperCase();
		if (digit == ',') {
			AddKeyL(0, 0, aLengths.iPause);
			continue;
		}
		TInt first;
		TInt second;
		if (!ToneSequence::FindKey(digit, first, second))
			User::Leave(KErrArgument);
		AddKeyL(first, second, aLengths.iOn);
		AddKeyL(0, 0, aLengths.iOff);
	}
	if (!iCount)
		User::Leave(KErrArgument);
}

void CToneJob::SetSequenceL(const RMessage2& aMessage) {
	HBufC8* buffer = HBufC8::NewLC(KMaxSequenceBytes);
	TPtr8 sequence(buffer->Des());
	aMessage.ReadL(1, sequence);
	iCount = User::LeaveIfError(ToneSequence::Decode(sequence, iNotes, KToneMaxNotes));
	CleanupStack::PopAndDestroy(buffer);
}

TBool CToneJob::IsFinite() const {
	if (iRepeats < 0)
		return EFalse;
	for (TInt i = 0; i < iCount; ++i) {
		if (iNotes[i].iDurationMs == KToneEndless || iNotes[i].iLoopCount == KToneLoopEndless)
			return EFalse;
	}
	return ETrue;
}

// The driver repeats notes without a gap. The loops of the driver do not nest, so notes with loops of their own play
// again from here.
void CToneJob::RepeatNotes() {
	TInt silenceMs = iSilence / 1000;
	TInt pause = silenceMs ? 1 : 0;
	if (!iRepeats || iRepeats >= KToneLoopEndless || iSilence > KToneMaxMs * 1000 || 2 * iCount + pause > KToneMaxNotes)
		return;
	for (TInt i = 0; i < iCount; ++i) {
		if (iNotes[i].iLoopNotes || iNotes[i].iDurationMs == KToneEndless)
			return;
	}
	TInt count = iCount;
	if (pause) {
		TToneNote silence = { 0, 0, silenceMs, 0, 0 };
		iNotes[iCount++] = silence;
	}
	Mem::Copy(iNotes + iCount, iNotes, count * sizeof(TToneNote));
	iCount += count;
	if (iRepeats != 1) {
		TToneNote& last = iNotes[iCount - 1];
		last.iLoopNotes = count + pause;
		last.iLoopCount = iRepeats < 0 ? KToneLoopEndless : iRepeats - 1;
	}
	iRepeats = 0;
}

void CToneJob::SetVolume(TInt aVolume) {
	iVolume = aVolume;
	if (iState == EPlaying)
		iStream.SetToneVolume(aVolume);
}

void CToneJob::Play(TRequestStatus& aStatus) {
	TToneSetup setup = { iNotes, iCount, iVolume };
	iState = EPlaying;
	iStream.PlayTone(setup, aStatus);
}

void CToneJob::StartL(TRequestStatus& aStatus, TInt aVolume) {
	TBool finite = IsFinite();
	RepeatNotes();
	if (iRepeats && iSilence)
		User::LeaveIfError(iTimer.CreateLocal());
	User::LeaveIfError(iStream.Open());
	iVolume = aVolume;
	iState = EReserve;
	iReservation.ReserveToneL(finite, aStatus);
}

void CToneJob::Cancel() {
	switch (iState) {
		case EReserve:
			iReservation.Stop();
			break;
		case EPlaying:
			iStream.Stop();
			break;
		case EGap:
			iTimer.Cancel();
			break;
	}
}

void CToneJob::Pause(TRequestStatus& aStatus) {
	TInt interval = iRemaining > KMaxTInt ? KMaxTInt : TInt(iRemaining);
	iRemaining -= interval;
	iState = EGap;
	iTimer.After(aStatus, interval);
}

// Returns EFalse at the end of the tone
TBool CToneJob::ContinueL(TRequestStatus& aStatus) {
	if (iState == EPlaying) {
		if (!iRepeats)
			return EFalse;
		if (iRepeats > 0)
			--iRepeats;
		iRemaining = iSilence;
	}
	if (iRemaining) {
		Pause(aStatus);
	} else {
		Play(aStatus);
	}
	return ETrue;
}
