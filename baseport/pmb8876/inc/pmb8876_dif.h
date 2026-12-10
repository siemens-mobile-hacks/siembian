#ifndef __PMB8876_DIF_H__
#define __PMB8876_DIF_H__

#include <display_panel.h>

// The DIF as a parallel display bus on CS1: bytes by PIO, frames by DMA from TxdAddress()
class TDifBus : public MDisplayBus {
public:
	void Configure(const TDisplayBusTiming& aTiming);
	void StartFrameTransfer();
	void RequestFrameData();
	void EndFrameTransfer();
	virtual void WriteCommand(TUint8 aValue);
	virtual void WriteData(TUint8 aValue);
	virtual void HoldControlLines(TBool aCommandHigh, TBool aReadHigh);
	virtual void ReleaseControlLines();
	virtual void SetReset(TBool aAsserted);
private:
	static void WriteByte(TBool aCommand, TUint8 aValue);
};

#endif
