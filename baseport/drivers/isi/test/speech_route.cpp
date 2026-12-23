#include "../isi.h"
#include "speech_route.h"

class DSpeechTest : public DBase, public MIsiServer {
	TIsiFrame iOwner;
	TDfc iCheck;
	TInt16 iSamples[KDspCaptureSamples];

	TInt CheckCapture() {
		TInt r = Pmb8876Dsp::ReadCapture(iSamples, KDspCaptureSamples);
		if (r != KErrNone)
			return r;
		TInt mean = 0;
		for (TInt i = 0; i < KDspCaptureSamples; ++i)
			mean += iSamples[i];
		mean /= KDspCaptureSamples;
		TInt crossings = 0;
		TInt peak = 0;
		for (TInt i = 1; i < KDspCaptureSamples; ++i) {
			if (iSamples[i - 1] <= mean && iSamples[i] > mean)
				++crossings;
			peak = Max(peak, Abs(iSamples[i] - mean));
		}
		Kern::Printf("Speech capture peak %d crossings %d", peak, crossings);
		return peak > 20 && crossings >= 77 && crossings <= 83 ? KErrNone : KErrCorrupt;
	}

	static void CheckOwner(TAny* aSelf) {
		DSpeechTest& test = *static_cast<DSpeechTest*>(aSelf);
		if (test.iOwner.iSenderSession && !IsiRouter::IsAttached(test.iOwner)) {
			MdaifSetHandsetSpeech(EFalse);
			test.iOwner.iSenderSession = 0;
		}
	}
public:
	DSpeechTest() : iCheck(CheckOwner, this, IsiRouter::DfcQ(), 1) {
	}

	void SessionClosed(TUint /*aSession*/) {
		iCheck.Enque();
	}

	void HandleRequest(const TIsiFrame& aRequest) {
		CheckOwner(this);
		if (!IsiRouter::IsAttached(aRequest))
			return;
		if (iOwner.iSenderSession && iOwner.iSenderSession != aRequest.iSenderSession) {
			IsiRouter::NotIdentified(aRequest);
			return;
		}
		TInt r = KErrNotSupported;
		switch (aRequest.iData[EIsiMessage]) {
			case ESpeechStart:
				r = MdaifSetHandsetSpeech(ETrue);
				if (r == KErrNone)
					iOwner = aRequest;
				break;
			case ESpeechStop:
				r = MdaifSetHandsetSpeech(EFalse);
				iOwner.iSenderSession = 0;
				break;
			case ESpeechMono:
			case ESpeechStereo:
				if (!iOwner.iSenderSession)
					break;
				r = Pmb8876Dsp::SetPlaybackVolume(0, 10);
				if (r == KErrNone)
					r = Pmb8876Dsp::SetTone(aRequest.iData[EIsiMessage] == ESpeechMono ? 1000 : 1500, 0, 0);
				if (r == KErrNone)
					r = Pmb8876Dsp::OpenSpeechCapture();
				break;
			case ESpeechRead:
				if (iOwner.iSenderSession)
					r = CheckCapture();
				break;
			case ESpeechTryCapture:
				r = Pmb8876Dsp::OpenCapture();
				if (r == KErrNone)
					Pmb8876Dsp::CloseCapture();
				break;
		}
		if (!IsiRouter::Reply(aRequest, 4, TPckgC<TInt>(r)) && iOwner.iSenderSession) {
			MdaifSetHandsetSpeech(EFalse);
			iOwner.iSenderSession = 0;
		}
	}
};

TInt SpeechTestStart() {
	DSpeechTest* test = new DSpeechTest;
	if (!test)
		return KErrNoMemory;
	IsiRouter::Register(0xe7, test);
	return KErrNone;
}
