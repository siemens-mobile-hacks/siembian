#ifndef __ISI_TEST_ISC_H__
#define __ISI_TEST_ISC_H__

#include <e32std.h>

class RIscTest : public RBusLogicalChannel {
public:
	using RBusLogicalChannel::DoControl;

	TInt Create(TInt aChannel) {
		_LIT(KDriver, "IscDriver");
		_LIT(KExtension, "IscDriverExtension");
		if (aChannel < 32)
			return DoCreate(KDriver, TVersion(0, 0, 0), aChannel, NULL, NULL);
		return DoCreate(KExtension, TVersion(0, 0, 0), aChannel - 32, NULL, NULL);
	}

	TInt Open(TInt aChannel) {
		TInt r = Create(aChannel);
		return r == KErrNone ? Attach(aChannel) : r;
	}

	TInt Attach(TInt aChannel) {
		TRequestStatus status = KRequestPending;
		TAny* args[] = {&status, reinterpret_cast<TAny*>(aChannel), NULL};
		TInt r = DoControl(1, args);
		if (r != KErrNone)
			return r;
		User::WaitForRequest(status);
		return status.Int();
	}

	TInt Subscribe(const TDesC8& aIndications) {
		const TDesC8* list = &aIndications;
		return DoControl(23, &list);
	}

	TInt Send(const TDesC8& aRequest) {
		const TDesC8* frame = &aRequest;
		return DoControl(17, &frame);
	}

	TInt Exchange(const TDesC8& aRequest, const TDesC8& aExpected) {
		TInt r = Send(aRequest);
		if (r != KErrNone)
			return r;
		return Receive(aExpected);
	}

	TInt Receive(const TDesC8& aExpected) {
		TBuf8<64> reply;
		TInt r = ReceiveFrame(reply);
		if (r != KErrNone)
			return r;
		return reply == aExpected ? KErrNone : KErrCorrupt;
	}

	TInt ReceiveFrame(TDes8& aReply) {
		TPckgBuf<TUint16> needed;
		TRequestStatus status = KRequestPending;
		TAny* args[] = {&status, &aReply, &needed};
		TInt r = DoControl(4, args);
		if (r != KErrNone)
			return r;
		User::WaitForRequest(status);
		return status.Int();
	}
};

#endif
