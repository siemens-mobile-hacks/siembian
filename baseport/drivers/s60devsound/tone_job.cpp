#include "tone_job.h"
#include "../isi/tone_protocol.h"
#include <e32svr.h>
#include <u32hal.h>
#include "../../siemens/dsp/sound_hal.h"

__ASSERT_COMPILE(KMaxVolume == KSimbaToneMaxVolume);
const TInt KSequenceOffset = 40;
const TInt KMaxToneUs = 255 * 255 * 1000;

_LIT8(KStopTone, "\x00\x00\x6c\x77\x06\x00\x00\x25\x01\x07\x00\x00");

_LIT8(KTone, "\x00\x00\x6c\x77\x00\x00\x00\x25\x00\x01\x00\x02\x00\x00\x00\x14"
	"\x06\x06\x00\x00\x00\xff\x00\x00\x00\x80\x00\x03\xfe\x00\x00\x00"
	"\x01\x00\x00\x00\x00\x00\x01\x00");

CToneJob::~CToneJob() {
	iTimer.Close();
	iIsc.Close();
	iReservation.Close();
}

void CToneJob::Begin(TInt aUnit) {
	iPacket.Copy(KTone);
	iPacket.Append(0x11);
	iPacket.Append(aUnit);
}

void CToneJob::SetToneL(TInt aFirst, TInt aSecond, TInt64 aDuration) {
	if (aFirst <= 0 || aFirst >= 22050 || aSecond < 0 || aSecond >= 22050)
		User::Leave(KErrArgument);
	if (aDuration <= 0)
		User::Leave(KErrArgument);
	TInt unit = 1;
	TInt ticks = 0;
	if (aDuration > KMaxToneUs) {
		iHold = aDuration;
	} else {
		TInt ms = (TInt(aDuration) + 999) / 1000;
		unit = (ms + 254) / 255;
		ticks = (ms + unit - 1) / unit;
	}
	Begin(unit);
	iPacket.Append(0x12);
	iPacket.Append(aFirst & 255);
	iPacket.Append(aFirst >> 8);
	iPacket.Append(aSecond & 255);
	iPacket.Append(aSecond >> 8);
	if (aSecond) {
		iPacket[39] = 0x13;
		iPacket.Append(0);
		iPacket.Append(0);
		iPacket.Append(0x41);
		iPacket.Append(ticks);
	}
	iPacket.Append(aSecond ? 0x42 : 0x41);
	iPacket.Append(ticks);
}

void CToneJob::AppendDigitL(TUint8 aDigit, TInt aDuration) {
	if (aDuration < 0 || aDuration > 2550000)
		User::Leave(KErrArgument);
	if (!aDuration)
		return;
	iPacket.Append(4);
	iPacket.Append(aDigit);
	iPacket.Append((aDuration + 9999) / 10000);
}

void CToneJob::SetDigitsL(const RMessage2& aMessage, const TDtmfLengths& aLengths) {
	TBuf<320> digits;
	aMessage.ReadL(2, digits);
	if (!digits.Length() || aLengths.iOn <= 0)
		User::Leave(KErrArgument);
	Begin(10);
	iPacket.Append(0x0f);
	_LIT(KDigits, "123A456B789C*0#D");
	for (TInt i = 0; i < digits.Length(); ++i) {
		TChar digit(digits[i]);
		digit.UpperCase();
		if (digit == ',') {
			AppendDigitL(0, aLengths.iPause);
		} else {
			if (KDigits().Locate(digit) < 0)
				User::Leave(KErrArgument);
			AppendDigitL(digit, aLengths.iOn);
			AppendDigitL(0, aLengths.iOff);
		}
	}
	iPacket.Append(0x10);
}

void CToneJob::SetSequenceL(const RMessage2& aMessage) {
	iPacket.Copy(KTone);
	TPtr8 sequence(&iPacket[39], iPacket.MaxLength() - 39);
	aMessage.ReadL(1, sequence);
	if (sequence.Length() < 6 || sequence[1] != 0x11 || sequence[sequence.Length() - 1] != 0x0b)
		User::Leave(KErrArgument);
	iFinite = iFinite && IsFiniteToneSequence(sequence.Ptr() + 1, sequence.Length() - 1);
	iPacket.SetLength(39 + sequence.Length() - 1);
	if (!iRepeats || iRepeats > 254 || sequence[0] || iSilence > 2550000 || iSilence % 10000)
		return;
	TInt end = iPacket.Length();
	if (iPacket[end - 1] == 0x07)
		--end;
	TInt length = end - KSequenceOffset;
	if (length < 4 || length % 2 || end + length + 8 > iPacket.MaxLength())
		return;
	for (TInt pos = KSequenceOffset + 2; pos < end; pos += 2) {
		if (iPacket[pos] < 0x40 || !iPacket[pos + 1])
			return;
	}
	iPacket.SetLength(end);
	iPacket.Append(0x05);
	iPacket.Append(iRepeats < 0 ? 255 : iRepeats);
	if (iSilence) {
		iPacket.Append(0x11);
		iPacket.Append(10);
		iPacket.Append(0x40);
		iPacket.Append(TInt(iSilence / 10000));
	}
	iPacket.Append(iPacket.Ptr() + KSequenceOffset, length);
	iPacket.Append(0x06);
	iRepeats = 0;
}

void CToneJob::SetVolumeL(TInt aVolume) {
	if (aVolume == iVolume)
		return;
	if (iState == EStart || iState == EPlaying || iState == EHolding) {
		TBuf8<12> packet(KStopTone);
		packet[9] = ESimbaToneVolume;
		packet[10] = aVolume;
		const TDesC8* frame = &packet;
		User::LeaveIfError(iIsc.DoControl(RAudioIsc::ESend, &frame));
	}
	iVolume = aVolume;
}

void CToneJob::PlayL(TRequestStatus& aStatus) {
	iPacket[9] = ESimbaTonePlay;
	iPacket[10] = iVolume;
	iState = EStart;
	iIsc.ReceiveL(aStatus, &iPacket);
}

void CToneJob::StartL(TRequestStatus& aStatus, TInt aVolume) {
	iPacket.Append(0x0b);
	TInt length = iPacket.Length() - KSequenceOffset + 1;
	iPacket[36] = length >> 8;
	iPacket[37] = length & 255;
	while (iPacket.Length() % 4)
		iPacket.Append(0);
	TInt block = iPacket.Length() - 32;
	iPacket[34] = block >> 8;
	iPacket[35] = block & 255;
	iPacket[4] = (iPacket.Length() - 6) & 255;
	iPacket[5] = (iPacket.Length() - 6) >> 8;
	if (iHold || (iRepeats && iSilence))
		User::LeaveIfError(iTimer.CreateLocal());
	iVolume = aVolume;
	iState = EReserve;
	iReservation.ReserveToneL(iFinite, aStatus);
}

void CToneJob::OpenL(TRequestStatus& aStatus) {
	iIsc.AttachL(KSimbaToneChannel);
	iStandalone = UserSvr::HalFunction(EHalGroupSound, KSoundHalSpeakerRateHz, NULL, NULL) <= 0;
	if (iStandalone) {
		iState = EOpen;
		iIsc.ReceiveL(aStatus, &KOpen());
	} else {
		PlayL(aStatus);
	}
}

void CToneJob::Cancel() {
	if (iState == EReserve) {
		iReservation.Stop();
	} else if (iState == EGap || iState == EHolding) {
		iTimer.Cancel();
	} else {
		iIsc.DoControl(RAudioIsc::ECancelReceive);
	}
}

TBool CToneJob::ContinueL(TRequestStatus& aStatus) {
	static const TUint8 replies[] = { 1, 0x15, 0x15, 2, 9, 0x15, 8 };
	if (iState < EGap && (iIsc.iReply.Length() < 12 || iIsc.iReply[9] != replies[iState]))
		User::Leave(KErrCorrupt);
	if (iState == EStart && iHold && !iIsc.iReply[10]) {
		iRemaining = iHold;
		iState = EHolding;
	}
	if (iState == EPlaying && iRepeats) {
		if (iRepeats > 0)
			--iRepeats;
		iRemaining = iSilence;
		iState = EGap;
	}
	switch (iState) {
		case EReserve:
			OpenL(aStatus);
			break;
		case EOpen: {
			TBuf8<28> packet(KVolume);
			packet[21] = KMaxVolume;
			iState = EVolume;
			iIsc.ReceiveL(aStatus, &packet);
			break;
		}
		case EVolume:
			iState = EEnable;
			iIsc.ReceiveL(aStatus, &KEnable());
			break;
		case EEnable:
			PlayL(aStatus);
			break;
		case EStart:
		case EStopping:
			if (iIsc.iReply[10])
				User::Leave(KErrInUse);
			iState = EPlaying;
			iIsc.ReceiveL(aStatus);
			break;
		case EHolding:
		case EGap:
			if (iRemaining) {
				TInt interval = iRemaining > KMaxTInt ? KMaxTInt : TInt(iRemaining);
				iRemaining -= interval;
				iTimer.After(aStatus, interval);
			} else if (iState == EHolding) {
				iState = EStopping;
				iIsc.ReceiveL(aStatus, &KStopTone());
			} else {
				PlayL(aStatus);
			}
			break;
		case EPlaying: {
			if (!iStandalone || UserSvr::HalFunction(EHalGroupSound, KSoundHalSpeakerRateHz, NULL, NULL) > 0)
				return EFalse;
			TBuf8<28> packet(KEnable);
			packet[21] = 0;
			iState = EDisable;
			iIsc.ReceiveL(aStatus, &packet);
			break;
		}
		case EDisable:
			return EFalse;
	}
	return ETrue;
}
