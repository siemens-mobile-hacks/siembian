#include "../isi.h"
#include <pmb8876_dsp.h>

class DSpeechTest : public DBase, public MIsiServer {
	TIsiFrame iOwner;
	TDfc iCheck;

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
			case 1:
				r = MdaifSetHandsetSpeech(ETrue);
				if (r == KErrNone)
					iOwner = aRequest;
				break;
			case 2:
				r = MdaifSetHandsetSpeech(EFalse);
				iOwner.iSenderSession = 0;
				break;
			case 3:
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
