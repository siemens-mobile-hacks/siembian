#ifndef __PMB8876_DIF_H__
#define __PMB8876_DIF_H__

#include <display_panel.h>
#include <pmb8876_clock_client.h>

class TDifBus : public MDisplayBus {
public:
	void Configure(const TDisplayBusTiming& aTiming);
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
	RPmb8876Clock iClock;
	TBool iWriteFailed;
};

#endif
