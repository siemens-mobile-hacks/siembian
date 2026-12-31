#ifndef __PMB8876_DIF_H__
#define __PMB8876_DIF_H__

#include <display_panel.h>
#include <pmb8876_clock_client.h>

// How the board wires the panel to the DIF: iChipSelect is the CS bit of DIF_CSREG
struct TDifWiring {
	TUint32 iChipSelect;
	TInt iChipSelectPin;
	TInt iResetPin;
	TInt iFrameSyncPin;
};

// The DIF as an 8-bit parallel bus
class TDifBus : public MDisplayBus {
public:
	void Configure(const TDifWiring& aWiring, const TDisplayBusTiming& aTiming);
	TBool StartFrameTransfer();
	void RequestFrameData();
	TBool EndFrameTransfer();
	virtual void WriteCommand(TUint8 aValue);
	virtual void WriteData(TUint8 aValue);
	virtual void HoldControlLines(TBool aCommandHigh, TBool aReadHigh);
	virtual void ReleaseControlLines();
	virtual void SetReset(TBool aAsserted);
private:
	void WriteByte(TBool aCommand, TUint8 aValue);
private:
	TDifWiring iWiring;
	RPmb8876Clock iClock;
	TBool iWriteFailed;
};

#endif
