#ifndef __ISICHANNEL_H__
#define __ISICHANNEL_H__

#include <e32std.h>

enum TIsiOffset {
	EIsiResource = 3,
	EIsiReceiverObject = 6,
	EIsiSenderObject = 7,
	EIsiTransaction = 8,
	EIsiMessage = 9,
	EIsiData = 10
};

// A channel of the ISC driver, the way IscApi.dll of S60 uses it.
class RIsiChannel : public RBusLogicalChannel {
public:
	TInt Open(TInt aChannel, const TDesC8& aServedResources = KNullDesC8);
	TInt Send(TUint8 aResource, TUint8 aTransaction, TUint8 aMessage, const TDesC8& aData);
	TInt Receive(TRequestStatus& aStatus, TDes8& aFrame);
	void CancelReceive();
	TInt Subscribe(const TDesC8& aIndications);
	TInt NeededLength() const;
	// Waits for one frame; KErrTimedOut leaves no request behind.
	TInt ReceiveWithin(TDes8& aFrame, TInt aTimeoutUs);
	// The end of a frame from the given byte, or nothing if the frame is shorter.
	static TPtrC8 Tail(const TDesC8& aFrame, TInt aOffset);
	TInt Ask(TUint8 aResource, TUint8 aTransaction, TUint8 aMessage, const TDesC8& aData, TDes8& aReply);
private:
	TPckgBuf<TUint16> iNeeded;
};

#endif
