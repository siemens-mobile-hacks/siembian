#ifndef SIMBA_H4_H
#define SIMBA_H4_H

#include <d32comm.h>
#include "events.h"

const TInt KH4QueueCapacity = 32;
const TInt KH4TimeoutUs = 5000000;

class MH4Observer {
public:
	virtual TBool IsPowered() const = 0;
	virtual void TransportFailed(TInt aError) = 0;
};

class CH4Timeout : public CTimer {
public:
	CH4Timeout(MH4Observer& aHci);
	void ConstructL();

private:
	void RunL();
	MH4Observer& iHci;
};

class RH4Uart : public RBusDevComm {
public:
	void OpenL(TInt aUnit, TBps aRate);
	void ConfigureL(TBps aRate);
};

class CH4Decoder : public CBase {
public:
	~CH4Decoder();
	void Reset();
	void ReceiveL(const TDesC8& aBytes, MHciObserver& aObserver);

private:
	enum TPhase { EType, EHeader, EPayload };
	TPhase iPhase;
	TUint8 iType;
	TBuf8<4> iHeader;
	TInt iRemaining;
	RBuf8 iPayload;
};

class CReader : public CActive {
public:
	CReader(MH4Observer& aHci, RBusDevComm& aPort, MHciObserver& aObserver);
	~CReader();
	void Start();

private:
	void Read();
	void DoCancel();
	void RunL();
	TInt RunError(TInt aError);

	MH4Observer& iHci;
	RBusDevComm& iPort;
	MHciObserver& iObserver;
	CH4Decoder iDecoder;
	TBuf8<512> iBytes;
};

class CWriter : public CActive {
public:
	CWriter(MH4Observer& aHci, RBusDevComm& aPort);
	~CWriter();
	void ConstructL();
	void Stop();
	TInt Send(const TDesC8& aPacket);

private:
	void Start();
	void RunL();
	void DoCancel();

	MH4Observer& iHci;
	RBusDevComm& iPort;
	CH4Timeout iTimeout;
	RPointerArray<HBufC8> iQueue;
};

#endif
