#ifndef __PMB8876_SIM_H__
#define __PMB8876_SIM_H__

#include <kernel/kern_priv.h>
#include <pmb8876_clock_client.h>
#include <drivers/dma.h>

TInt SimBoardSetPower(TBool aOn);

class DPmb8876Sim : public DBase {
public:
	~DPmb8876Sim();
	TInt Open();
	TInt Command(TUint8 aIns, TUint8 aP1, TUint8 aP2, const TDesC8& aSend, TDes8& aReceive);
private:
	RPmb8876Clock iClock;
	static void ReceiveAtr(TAny* aSelf);
	TInt WaitForAtr();
	static void DmaDone(DDmaRequest::TResult aResult, TAny* aSelf);
	static TBool CommandComplete(TAny* aSelf);
	TInt Activate();
	TInt Prepare(DDmaRequest& aRequest, TInt aOffset, TInt aSize, TBool aReceive);
	TBool iBound;
	DSharedIoBuffer* iBuffer;
	TDmaChannel* iChannel;
	DDmaRequest* iTx;
	DDmaRequest* iRx;
	TUint8 iAtr[33];
	volatile TInt iAtrLength;
	volatile TInt iPending;
};

#endif
