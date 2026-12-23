#include "audio_decoder.h"

void CAudioDecoder::OpenL(TCodec aCodec, TInt aRate) {
	iFormat = aCodec;
	if (aCodec == EAmr) {
		User::LeaveIfError(iLibrary.Load(_L("AmrToPcm16Codec.dll")));
	} else {
		User::LeaveIfError(iLibrary.Load(_L("Mp3ToPcm16Codec.dll")));
	}
	typedef TAny* (*TNew)();
	TNew create = reinterpret_cast<TNew>(iLibrary.Lookup(aCodec == EAmr ? 2 : 3));
	iDecode = reinterpret_cast<TDecode>(iLibrary.Lookup(aCodec == EAmr ? 3 : 5));
	iDestroy = reinterpret_cast<TCleanupOperation>(iLibrary.Lookup(aCodec == EAmr ? 4 : 10));
	if (!create || !iDecode || !iDestroy)
		User::Leave(KErrNotSupported);
	iCodec = create();
	iRate = aRate == ERate44100 ? 44100 : 48000;
}

CAudioDecoder::~CAudioDecoder() {
	if (iCodec)
		iDestroy(iCodec);
	iLibrary.Close();
}

void CAudioDecoder::Append(const TUint8* aData, TInt aBytes, TBool aLast) {
	iInput.Append(aData, aBytes);
	iLast = aLast;
}

static TInt FrameBytes(const TUint8* aData, TInt aRate) {
	static const TInt rates[] = { 0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 0 };
	if (aData[0] != 0xff || (aData[1] & 0xfe) != 0xfa)
		return 0;
	TInt rate = (aData[2] >> 2) & 3;
	if (rate != (aRate == 44100 ? 0 : 1) || (aData[3] >> 6) == 3)
		return 0;
	TInt bitrate = rates[aData[2] >> 4];
	if (!bitrate)
		return 0;
	return 144000 * bitrate / aRate + ((aData[2] >> 1) & 1);
}

TBool CAudioDecoder::NextAmrL(TPtrC8& aPcm, TBool& aLast) {
	static const TInt sizes[] = { 13, 14, 16, 18, 20, 21, 27, 32, 6, 0, 0, 0, 0, 0, 0, 1 };
	if (!iInput.Length()) {
		aLast = iLast;
		aPcm.Set(KNullDesC8);
		return iLast;
	}
	TInt size = sizes[(iInput[0] >> 3) & 15];
	if (!size || (iInput[0] & 0x83))
		User::Leave(KErrCorrupt);
	if (iInput.Length() < size) {
		if (iLast)
			User::Leave(KErrCorrupt);
		return EFalse;
	}
	TInt input = size;
	TInt output = 320;
	User::LeaveIfError(iDecode(iCodec, iInput.Ptr(), input, iSamples, output));
	if (input != size || output != 320)
		User::Leave(KErrCorrupt);
	iInput.Delete(0, input);
	aPcm.Set(reinterpret_cast<const TUint8*>(iSamples), output);
	aLast = iLast && !iInput.Length();
	return ETrue;
}

TBool CAudioDecoder::NextL(TPtrC8& aPcm, TBool& aLast) {
	if (iFormat == EAmr)
		return NextAmrL(aPcm, aLast);
	const TInt KId3v1Bytes = 128;
	while (!iPending.Length() && iInput.Length() >= 4) {
		if (iInput.Length() <= KId3v1Bytes && iInput.Left(3) == _L8("TAG")) {
			if (!iLast)
				return EFalse;
			if (iInput.Length() != KId3v1Bytes)
				User::Leave(KErrCorrupt);
			iInput.Zero();
			break;
		}
		TInt offset = 0;
		TInt size = 0;
		while (offset + 4 <= iInput.Length()) {
			size = FrameBytes(iInput.Ptr() + offset, iRate);
			TInt next = offset + size;
			if (size && (!offset || next + 4 > iInput.Length() || FrameBytes(iInput.Ptr() + next, iRate)))
				break;
			if (size && iInput.Length() - next <= KId3v1Bytes && iInput.Mid(next, 3) == _L8("TAG"))
				break;
			++offset;
		}
		if (offset)
			iInput.Delete(0, offset);
		if (!size || iInput.Length() < size)
			break;
		TInt input = size;
		TInt output = sizeof(iSamples);
		TInt result = iDecode(iCodec, iInput.Ptr(), input, iSamples, output);
		if (result || input != size || output > TInt(sizeof(iSamples)) || output < 0 || (output & 3))
			User::Leave(KErrCorrupt);
		iInput.Delete(0, input);
		iPending.Set(reinterpret_cast<const TUint8*>(iSamples), output);
	}
	if (!iPending.Length()) {
		if (!iLast)
			return EFalse;
		if (iInput.Length())
			User::Leave(KErrCorrupt);
	}
	TInt count = Min(iPending.Length(), KStereoBytes);
	aPcm.Set(iPending.Left(count));
	iPending.Set(iPending.Mid(count));
	aLast = iLast && !iInput.Length() && !iPending.Length();
	return ETrue;
}
