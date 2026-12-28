#ifndef __ISI_H__
#define __ISI_H__

#include <kernel/kernel.h>
#include <accessory.h>
#include <pmb8876_dsp.h>

// ISI messages between the S60 user side and the modem as the ISC channels carry them (Nokia ISA frame):
// [0] media, [1] receiver device, [2] sender device, [3] resource, [4..5] length of the rest after byte 5 (little-endian
// inside Symbian), [6] receiver object, [7] sender object, [8] transaction id, [9] message id, [10..] data
const TInt KIsiMaxEndpoints = 64;
const TInt KIsiMaxFrame = 2048;
const TInt KIsiHeaderSize = 10;

enum TIsiFrameOffset {
	EIsiMedia = 0,
	EIsiReceiverDevice = 1,
	EIsiSenderDevice = 2,
	EIsiResource = 3,
	EIsiLength = 4,
	EIsiReceiverObject = 6,
	EIsiSenderObject = 7,
	EIsiTransaction = 8,
	EIsiMessage = 9,
	EIsiData = 10
};

// The device and the object are the address that the sender gave: a program on the computer behind the Phonet link
struct TIsiSender {
	TUint iSession;
	TUint iProcess;
	TUint8 iDevice;
	TUint8 iObject;
};

struct TIsiFrame {
	TIsiFrame* iNext;
	TInt iLength;
	TUint8 iData[KIsiMaxFrame];
	TIsiSender iSender;
};

// A channel the router delivers to: Deliver runs in the router's thread and takes the frame
class MIsiEndpoint {
public:
	virtual void Deliver(TIsiFrame* aFrame) = 0;
	virtual TBool CanQueue(TInt aLimit) = 0;
};

// The telephony services wait for the SIM card, so they have their own thread: the router's thread also refills audio
enum TIsiThread {
	EIsiRouterThread,
	EIsiTelephonyThread
};

// The modem side for one resource, run in the thread given to Register; IsiRouter::DfcQ runs its timers in that thread
class MIsiServer {
public:
	virtual void HandleRequest(const TIsiFrame& aRequest) = 0;
	// Runs on the closing thread under the router mutex, serialized with reply commits.
	virtual void SessionClosed(TUint /*aSession*/) {}
};

typedef void (*TIsiCommit)(const TIsiFrame& aRequest);

enum TIsiDelivery {
	EIsiEveryEvent,
	EIsiOncePerSubscription,
	EIsiNewSession
};

// The ISI router of the modem model
class IsiRouter {
public:
	static TInt Attach(MIsiEndpoint* aEndpoint, TInt aObject, const TDesC8* aServedResources);
	static void Detach(MIsiEndpoint* aEndpoint);
	static TInt Subscribe(MIsiEndpoint* aEndpoint, const TDesC8& aIndications);
	static TInt Send(MIsiEndpoint* aEndpoint, const TDesC8& aFrame);
	static void Register(TUint8 aResource, MIsiServer* aServer, TIsiThread aThread = EIsiRouterThread);
	// Commit runs under the router mutex after session validation, before waking the receiver.
	static TBool Reply(const TIsiFrame& aRequest, TUint8 aMessage, const TDesC8& aData, TIsiCommit aCommit = NULL);
	static TBool NotifySender(const TIsiFrame& aRequest, TUint8 aResource, TUint8 aTransaction, TUint8 aMessage, const TDesC8& aData, TInt aQueueLimit = 0);
	static void NotIdentified(const TIsiFrame& aRequest);
	static void Indicate(TUint8 aResource, TUint8 aMessage, const TDesC8& aData, TIsiDelivery aDelivery = EIsiEveryEvent);
	static TBool IsAttached(const TIsiFrame& aRequest);
	static void Free(TIsiFrame* aFrame);
	static TDfcQue* DfcQ(TIsiThread aThread = EIsiRouterThread);
};

// The ISC channel devices and the servers of the modem model, started with the router
TInt IscInstallDevices();
TInt MtcStart();
TBool MtcIsRfActive();
TInt NameServiceStart();
TInt PhoneInfoStart();
TInt TimeStart();
TInt EnergyStart();
TInt LightsStart();
TInt AccessoryStart();
TInt AudioStart();
TInt MdaifStart();
TInt MdaifSetHandsetSpeech(TBool aActive);
TBool MdaifUsesReceiver(TUint aSession);
void AudioAccessoryChanged(TWiredAccessory aAccessory);
void MdaifRoutesChanged(TDspMediaOutput aOutput, TDspCaptureInput aInput);
TInt SimStart();
TBool SimIsPresent();
const TDesC8& SimEmergencyNumbers();
TInt CallStart();
TInt SelfTestStart();
TInt NetworkStart();

#endif
