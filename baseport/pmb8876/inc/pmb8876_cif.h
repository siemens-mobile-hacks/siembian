#ifndef PMB8876_CIF_H
#define PMB8876_CIF_H

#include <kernel/kern_priv.h>
#include <pmb8876_clock_client.h>

struct TCifRegisters;

class TPmb8876Cif {
public:
	TInt Open(TDfc& aFrame);
	TInt Capture(TInt aWidth, TInt aHeight, TInt aSourceWidth, TInt aSourceHeight);
	TInt Result(TPtrC8& aFrame);
	void Stop();
	void Close();
private:
	RPmb8876Clock iClock;
	static void FrameIsr(TAny* aSelf);
	TInt Allocate(TInt aSize);
	void Release();
	TDfc* iFrame;
	DPlatChunkHw* iMapping;
	volatile TCifRegisters* iRegs;
	DPlatChunkHw* iBuffer;
	TPhysAddr iPhysical;
	TInt iCapacity;
	TInt iBytes;
};

#endif
