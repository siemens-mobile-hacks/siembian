#include <e32base.h>
#include <e32debug.h>
#include <mp3frames.inc>
#include "../../../drivers/s60devsound/audio_decoder.h"

static void CheckFrameL(const TInt16* aSamples, TInt aRate) {
	for (TInt channel = 0; channel < 2; ++channel) {
		TInt crossings = 0;
		TInt peak = 0;
		for (TInt i = channel + 2; i < 2304; i += 2) {
			if (aSamples[i - 2] <= 0 && aSamples[i] > 0)
				++crossings;
			peak = Max(peak, TInt(aSamples[i]));
		}
		TInt expected = (channel + 1) * 1152000 / aRate;
		if (Abs(crossings - expected) > 1 || peak < 1000)
			User::Leave(KErrCorrupt);
	}
}

static void CheckPacketsL(const TDesC8& aExpected, TInt aBytes) {
	CAudioDecoder* decoder = new (ELeave) CAudioDecoder;
	CleanupStack::PushL(decoder);
	decoder->OpenL(CAudioDecoder::EMp3, ERate44100);
	TBuf8<272> partial;
	partial.FillZ(272);
	decoder->Append(partial.Ptr(), partial.Length(), EFalse);
	TInt consumed = 0;
	TInt produced = 0;
	TBool last = EFalse;
	while (consumed < aBytes) {
		TInt bytes = Min(419, aBytes - consumed);
		decoder->Append(KLow + consumed, bytes, consumed + bytes == aBytes);
		consumed += bytes;
		TPtrC8 pcm;
		while (!last && decoder->NextL(pcm, last)) {
			if (!pcm.Length() || pcm.Length() > KStereoBytes || produced + pcm.Length() > aExpected.Length())
				User::Leave(KErrCorrupt);
			if (pcm != aExpected.Mid(produced, pcm.Length()))
				User::Leave(KErrCorrupt);
			produced += pcm.Length();
		}
	}
	if (!last || produced != aExpected.Length())
		User::Leave(KErrCorrupt);
	CleanupStack::PopAndDestroy(decoder);

	decoder = new (ELeave) CAudioDecoder;
	CleanupStack::PushL(decoder);
	decoder->OpenL(CAudioDecoder::EMp3, ERate44100);
	TInt first = 144 * 128000 / 44100 + ((KLow[2] >> 1) & 1);
	decoder->Append(partial.Ptr(), 1, EFalse);
	decoder->Append(KLow, first, EFalse);
	partial.Replace(0, 3, _L8("TAG"));
	decoder->Append(partial.Ptr(), 128, ETrue);
	produced = 0;
	last = EFalse;
	while (!last) {
		TPtrC8 pcm;
		if (!decoder->NextL(pcm, last) || produced + pcm.Length() > 4608 || pcm != aExpected.Mid(produced, pcm.Length()))
			User::Leave(KErrCorrupt);
		produced += pcm.Length();
	}
	if (produced != 4608)
		User::Leave(KErrCorrupt);
	CleanupStack::PopAndDestroy(decoder);
}

static void DecodeL() {
	RLibrary dll;
	User::LeaveIfError(dll.Load(_L("Mp3ToPcm16Codec.dll")));
	CleanupClosePushL(dll);
	typedef TAny* (*TNew)();
	typedef void (*TReset)(TAny*);
	typedef TInt (*TDecode)(TAny*, const TUint8*, TInt&, TInt16*, TInt&);
	TNew create = reinterpret_cast<TNew>(dll.Lookup(3));
	TReset reset = reinterpret_cast<TReset>(dll.Lookup(4));
	TDecode decode = reinterpret_cast<TDecode>(dll.Lookup(5));
	TCleanupOperation destroy = reinterpret_cast<TCleanupOperation>(dll.Lookup(10));
	if (!create || !reset || !decode || !destroy)
		User::Leave(KErrNotSupported);
	TAny* decoder = create();
	CleanupStack::PushL(TCleanupItem(destroy, decoder));
	HBufC8* pcm = HBufC8::NewMaxLC(4608);
	TInt16* samples = reinterpret_cast<TInt16*>(const_cast<TUint8*>(pcm->Ptr()));
	HBufC8* reference = HBufC8::NewLC(6 * 4608);
	for (TInt pass = 0; pass < 3; ++pass) {
		const TUint8* data = pass == 1 ? KHigh : KLow;
		TInt bytes = pass == 1 ? sizeof(KHigh) : sizeof(KLow);
		TInt rate = pass == 1 ? 48000 : 44100;
		if (pass)
			reset(decoder);
		TInt offset = 0;
		for (TInt frame = 0; frame < 6; ++frame) {
			if (offset + 4 > bytes)
				User::Leave(KErrUnderflow);
			TInt size = 144 * 128000 / rate + ((data[offset + 2] >> 1) & 1);
			if (offset + size > bytes)
				User::Leave(KErrUnderflow);
			TInt input = size;
			TInt output = 4608;
			TInt result = decode(decoder, data + offset, input, samples, output);
			RDebug::Print(_L("MP3 %d frame %d status %d consumed %d produced %d"), rate, frame, result, input, output);
			if (result || input != size || output != 4608)
				User::Leave(KErrCorrupt);
			if (pass == 0) {
				reference->Des().Append(*pcm);
			} else if (pass == 2 && reference->Mid(frame * 4608, 4608) != *pcm) {
				User::Leave(KErrCorrupt);
			}
			if (frame >= 2)
				CheckFrameL(samples, rate);
			offset += input;
		}
		if (pass == 2)
			CheckPacketsL(*reference, offset);
	}
	CleanupStack::PopAndDestroy(4);
}

GLDEF_C TInt E32Main() {
	CTrapCleanup* cleanup = CTrapCleanup::New();
	if (!cleanup)
		return KErrNoMemory;
	TRAPD(error, DecodeL());
	delete cleanup;
	RDebug::Print(_L("MP3 decoder regression result %d"), error);
	return error;
}
