#ifndef __SIEMENS_SLIDER_H__
#define __SIEMENS_SLIDER_H__

#include <kernel/kernel.h>

// The slider contact: its pin is low while the slider is open
class DSlider : public DBase {
public:
	DSlider(TInt aOpenPin);
	TInt Create();
	void Enable();
	void Disable();
	TUint32 State() const;
private:
	static void Isr(TAny* aPtr);
	static void ReportDfcFn(TAny* aPtr);
	TInt ReadOpen(TBool& aOpen) const;
	void Report();
private:
	TInt iOpenPin;
	TUint32 iState;
	TDfc iReportDfc;
};

#endif
