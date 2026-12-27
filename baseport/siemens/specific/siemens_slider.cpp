#include <kernel/kernel.h>
#include <assp.h>
#include <e32keys.h>
#include <drivers/gpio.h>
#include <drivers/slider.h>
#include <pmb8876.h>
#include "siemens_slider.h"

DSlider::DSlider(TInt aOpenPin)
	: iOpenPin(aOpenPin),
	iReportDfc(ReportDfcFn, this, Kern::DfcQue0(), 1) {
}

TInt DSlider::Create() {
	GPIO_PIN(iOpenPin) = GPIO_PS_MANUAL | GPIO_DIR_IN | GPIO_ENAQ_ON;
	TInt r = GPIO::BindInterrupt(iOpenPin, Isr, this);
	if (r != KErrNone)
		return r;
	r = GPIO::SetInterruptTrigger(iOpenPin, GPIO::EEdgeBoth);
	TBool open = EFalse;
	if (r == KErrNone)
		r = ReadOpen(open);
	if (r != KErrNone) {
		GPIO::UnbindInterrupt(iOpenPin);
		return r;
	}
	iState = open ? KSliderOpen : 0;
	return KErrNone;
}

// A move that came while the slider was disabled is reported now
void DSlider::Enable() {
	GPIO::ClearInterrupt(iOpenPin);
	GPIO::EnableInterrupt(iOpenPin);
	iReportDfc.Enque();
}

void DSlider::Disable() {
	GPIO::DisableInterrupt(iOpenPin);
	iReportDfc.Cancel();
}

TUint32 DSlider::State() const {
	return iState;
}

TInt DSlider::ReadOpen(TBool& aOpen) const {
	GPIO::TGpioState state;
	TInt r = GPIO::GetInputState(iOpenPin, state);
	aOpen = r == KErrNone && state == GPIO::ELow;
	return r;
}

void DSlider::Isr(TAny* aPtr) {
	static_cast<DSlider*>(aPtr)->iReportDfc.Add();
}

void DSlider::ReportDfcFn(TAny* aPtr) {
	static_cast<DSlider*>(aPtr)->Report();
}

void DSlider::Report() {
	TBool open;
	if (ReadOpen(open) != KErrNone)
		return;
	TBool wasOpen = iState & KSliderOpen;
	if (open == wasOpen)
		return;
	++iState;
	TInt code = open ? EStdKeySliderUp : EStdKeySliderDown;
	TRawEvent event;
	event.Set(TRawEvent::EKeyDown, code, 0);
	Kern::AddEvent(event);
	event.Set(TRawEvent::EKeyUp, code, 0);
	Kern::AddEvent(event);
}
