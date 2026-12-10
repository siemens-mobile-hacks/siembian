// PMB8876 (S-Gold2) GPIO platform-specific layer, after template_assp/gpio.cpp: the pins of the GPIO module, one
// GPIO_PIN register each, and their interrupts through the eight external interrupt lines of the SCU.
//
// An interrupt line takes its input from one of a few pins, selected by the pin's input select (IS). Each line
// detects edges only and has no documented debounce time or wake-up control, so level triggers, debounce, wake-up
// and idle configuration are not supported. No GPIO extenders exist on PMB8876 boards.

#include <kernel/kern_priv.h>
#include <assp.h>
#include <drivers/gpio.h>
#include <pmb8876.h>

// GPIO_PIN0 to GPIO_PIN113 (pmb887x-dev lib/data/pmb8876.cfg)
const TInt KGpioPinCount = 114;

const TInt KExtiLineCount = 8;

// The pins an external interrupt line can take its input from, with the input select that routes the pin to the
// line (the SCU:EXTIn functions of the .gpio table of pmb887x-dev lib/data/pmb8876.cfg)
struct TExtiSource {
	TInt iPin;
	TInt iLine;
	TUint32 iInputSelect;
};

static const TExtiSource KExtiSources[] = {
	{GPIO_KP_IN0,			0,	GPIO_IS_ALT2},
	{GPIO_USART1_RTS,		0,	GPIO_IS_ALT3},
	{GPIO_KP_OUT0,			1,	GPIO_IS_ALT2},
	{GPIO_MMCI_DAT1,		1,	GPIO_IS_ALT2},
	{GPIO_USART0_RXD,		2,	GPIO_IS_ALT3},
	{GPIO_I2C_SDA,			2,	GPIO_IS_ALT2},
	{GPIO_USART1_RXD,		3,	GPIO_IS_ALT3},
	{GPIO_I2S2_CLK0,		3,	GPIO_IS_ALT3},
	{GPIO_RF_STR0,			4,	GPIO_IS_ALT1},
	{GPIO_CLKOUT0,			4,	GPIO_IS_ALT3},
	{GPIO_DIF_RD,			4,	GPIO_IS_ALT1},
	{GPIO_T_OUT1,			5,	GPIO_IS_ALT4},
	{GPIO_T_OUT7,			5,	GPIO_IS_ALT4},
	{GPIO_USIF_RXD_MRST,	5,	GPIO_IS_ALT1},
	{GPIO_I2C_SCL,			6,	GPIO_IS_ALT2},
	{GPIO_T_OUT4,			6,	GPIO_IS_ALT4},
	{GPIO_DIF_RESET2,		6,	GPIO_IS_ALT2},
	{GPIO_T_OUT8,			7,	GPIO_IS_ALT4},
};

// The client bound to an external interrupt line, and the input select its pin had before
struct TExtiLine {
	const TExtiSource* iSource;
	TGpioIsr iIsr;
	TAny* iPtr;
	TUint32 iSavedInputSelect;
};

static TExtiLine ExtiLines[KExtiLineCount];

static TLinAddr PinRegister(TInt aPin) {
	return reinterpret_cast<TLinAddr>(&GPIO_PIN(aPin));
}

static TLinAddr ExtiSrcRegister(TInt aLine) {
	switch (aLine) {
		case 0:
			return reinterpret_cast<TLinAddr>(&SCU_EXTI0_SRC);
		case 1:
			return reinterpret_cast<TLinAddr>(&SCU_EXTI1_SRC);
		case 2:
			return reinterpret_cast<TLinAddr>(&SCU_EXTI2_SRC);
		case 3:
			return reinterpret_cast<TLinAddr>(&SCU_EXTI3_SRC);
		case 4:
			return reinterpret_cast<TLinAddr>(&SCU_EXTI4_SRC);
		case 5:
			return reinterpret_cast<TLinAddr>(&SCU_EXTI5_SRC);
		case 6:
			return reinterpret_cast<TLinAddr>(&SCU_EXTI6_SRC);
		default:
			return reinterpret_cast<TLinAddr>(&SCU_EXTI7_SRC);
	}
}

// KErrNone for a pin of the GPIO module; extender pin ids name hardware PMB8876 boards do not have
static TInt CheckPin(TInt aId) {
	if ((aId & 0xFFFF0000) != GPIO::EInternalId)
		return KErrNotSupported;
	if (aId < 0 || aId >= KGpioPinCount)
		return KErrArgument;
	return KErrNone;
}

// The external interrupt line bound to the pin; KErrGeneral when the pin has no interrupt bound
static TInt FindBoundLine(TInt aId, TExtiLine*& aLine) {
	TInt r = CheckPin(aId);
	if (r != KErrNone)
		return r;
	for (TInt line = 0; line < KExtiLineCount; ++line) {
		const TExtiSource* source = ExtiLines[line].iSource;
		if (source != NULL && source->iPin == aId) {
			aLine = &ExtiLines[line];
			return KErrNone;
		}
	}
	return KErrGeneral;
}

static TInt LineNumber(const TExtiLine& aLine) {
	return &aLine - ExtiLines;
}

// The lines latch edges: clear the request before the client runs, so an edge during its ISR is not lost
static void ExtiIsr(TAny* aLine) {
	TExtiLine& line = *static_cast<TExtiLine*>(aLine);
	AsspRegister::Modify32(ExtiSrcRegister(LineNumber(line)), 0, MOD_SRC_CLRR);
	if (line.iIsr != NULL)
		(*line.iIsr)(line.iPtr);
}

EXPORT_C TInt GPIO::SetPinMode(TInt aId, TGpioMode aMode) {
	TInt r = CheckPin(aId);
	if (r != KErrNone)
		return r;
	switch (aMode) {
		case EEnabled:
			AsspRegister::Modify32(PinRegister(aId), GPIO_PS, GPIO_PS_MANUAL);
			return KErrNone;
		case EDisabled:
			AsspRegister::Modify32(PinRegister(aId), GPIO_PS, GPIO_PS_ALT);
			return KErrNone;
		default:
			return KErrNotSupported;
	}
}

EXPORT_C TInt GPIO::GetPinMode(TInt aId, TGpioMode& aMode) {
	TInt r = CheckPin(aId);
	if (r != KErrNone)
		return r;
	aMode = (GPIO_PIN(aId) & GPIO_PS) == GPIO_PS_MANUAL ? EEnabled : EDisabled;
	return KErrNone;
}

EXPORT_C TInt GPIO::SetPinDirection(TInt aId, TGpioDirection aDirection) {
	TInt r = CheckPin(aId);
	if (r != KErrNone)
		return r;
	switch (aDirection) {
		case EInput:
			AsspRegister::Modify32(PinRegister(aId), GPIO_DIR | GPIO_ENAQ, GPIO_DIR_IN | GPIO_ENAQ_OUTPUT_ENABLED);
			return KErrNone;
		case EOutput:
			AsspRegister::Modify32(PinRegister(aId), GPIO_DIR | GPIO_ENAQ, GPIO_DIR_OUT | GPIO_ENAQ_OUTPUT_ENABLED);
			return KErrNone;
		default:
			AsspRegister::Modify32(PinRegister(aId), GPIO_ENAQ, GPIO_ENAQ_TRISTATE);
			return KErrNone;
	}
}

EXPORT_C TInt GPIO::GetPinDirection(TInt aId, TGpioDirection& aDirection) {
	TInt r = CheckPin(aId);
	if (r != KErrNone)
		return r;
	TUint32 pin = GPIO_PIN(aId);
	if ((pin & GPIO_ENAQ) == GPIO_ENAQ_TRISTATE)
		aDirection = ETriStated;
	else
		aDirection = (pin & GPIO_DIR) == GPIO_DIR_OUT ? EOutput : EInput;
	return KErrNone;
}

EXPORT_C TInt GPIO::SetPinBias(TInt aId, TGpioBias aBias) {
	TInt r = CheckPin(aId);
	if (r != KErrNone)
		return r;
	TUint32 bias = GPIO_PDPU_NONE;
	if (aBias == EPullDown)
		bias = GPIO_PDPU_PULLDOWN;
	else if (aBias == EPullUp)
		bias = GPIO_PDPU_PULLUP;
	AsspRegister::Modify32(PinRegister(aId), GPIO_PDPU, bias);
	return KErrNone;
}

EXPORT_C TInt GPIO::GetPinBias(TInt aId, TGpioBias& aBias) {
	TInt r = CheckPin(aId);
	if (r != KErrNone)
		return r;
	switch (GPIO_PIN(aId) & GPIO_PDPU) {
		case GPIO_PDPU_PULLDOWN:
			aBias = EPullDown;
			break;
		case GPIO_PDPU_PULLUP:
			aBias = EPullUp;
			break;
		default:
			aBias = ENoDrive;
			break;
	}
	return KErrNone;
}

EXPORT_C TInt GPIO::SetPinIdleConfigurationAndState(TInt /*aId*/, TInt /*aConf*/) {
	return KErrNotSupported;
}

EXPORT_C TInt GPIO::GetPinIdleConfigurationAndState(TInt /*aId*/, TInt& /*aConf*/) {
	return KErrNotSupported;
}

// Route the pin to the external interrupt line it can drive, which takes over the pin's input select until
// UnbindInterrupt
EXPORT_C TInt GPIO::BindInterrupt(TInt aId, TGpioIsr aIsr, TAny* aPtr) {
	TInt r = CheckPin(aId);
	if (r != KErrNone)
		return r;
	if (aIsr == NULL)
		return KErrArgument;

	const TExtiSource* source = NULL;
	for (TUint i = 0; i < sizeof(KExtiSources) / sizeof(KExtiSources[0]); ++i) {
		if (KExtiSources[i].iPin == aId) {
			source = &KExtiSources[i];
			break;
		}
	}
	if (source == NULL)
		return KErrNotSupported;

	TExtiLine& line = ExtiLines[source->iLine];
	TInt irq = NKern::DisableAllInterrupts();
	if (line.iSource != NULL) {
		NKern::RestoreInterrupts(irq);
		return KErrInUse;
	}
	line.iSource = source;
	line.iIsr = aIsr;
	line.iPtr = aPtr;
	line.iSavedInputSelect = GPIO_PIN(aId) & GPIO_IS;
	GPIO_PIN(aId) = (GPIO_PIN(aId) & ~GPIO_IS) | source->iInputSelect;
	NKern::RestoreInterrupts(irq);
	return KErrNone;
}

EXPORT_C TInt GPIO::UnbindInterrupt(TInt aId) {
	TExtiLine* line;
	TInt r = FindBoundLine(aId, line);
	if (r != KErrNone)
		return r;

	TInt irq = NKern::DisableAllInterrupts();
	AsspRegister::Write32(ExtiSrcRegister(LineNumber(*line)), MOD_SRC_CLRR);
	GPIO_PIN(aId) = (GPIO_PIN(aId) & ~GPIO_IS) | line->iSavedInputSelect;
	line->iSource = NULL;
	line->iIsr = NULL;
	line->iPtr = NULL;
	NKern::RestoreInterrupts(irq);
	return KErrNone;
}

EXPORT_C TInt GPIO::EnableInterrupt(TInt aId) {
	TExtiLine* line;
	TInt r = FindBoundLine(aId, line);
	if (r != KErrNone)
		return r;
	AsspRegister::Modify32(ExtiSrcRegister(LineNumber(*line)), 0, MOD_SRC_SRE);
	return KErrNone;
}

EXPORT_C TInt GPIO::DisableInterrupt(TInt aId) {
	TExtiLine* line;
	TInt r = FindBoundLine(aId, line);
	if (r != KErrNone)
		return r;
	AsspRegister::Modify32(ExtiSrcRegister(LineNumber(*line)), MOD_SRC_SRE, 0);
	return KErrNone;
}

EXPORT_C TInt GPIO::IsInterruptEnabled(TInt aId, TBool& aEnable) {
	TExtiLine* line;
	TInt r = FindBoundLine(aId, line);
	if (r != KErrNone)
		return r;
	aEnable = (AsspRegister::Read32(ExtiSrcRegister(LineNumber(*line))) & MOD_SRC_SRE) != 0;
	return KErrNone;
}

EXPORT_C TInt GPIO::ClearInterrupt(TInt aId) {
	TExtiLine* line;
	TInt r = FindBoundLine(aId, line);
	if (r != KErrNone)
		return r;
	AsspRegister::Modify32(ExtiSrcRegister(LineNumber(*line)), 0, MOD_SRC_CLRR);
	return KErrNone;
}

EXPORT_C TInt GPIO::GetMaskedInterruptState(TInt aId, TBool& aActive) {
	TExtiLine* line;
	TInt r = FindBoundLine(aId, line);
	if (r != KErrNone)
		return r;
	TUint32 src = AsspRegister::Read32(ExtiSrcRegister(LineNumber(*line)));
	aActive = (src & (MOD_SRC_SRE | MOD_SRC_SRR)) == (MOD_SRC_SRE | MOD_SRC_SRR);
	return KErrNone;
}

EXPORT_C TInt GPIO::GetRawInterruptState(TInt aId, TBool& aActive) {
	TExtiLine* line;
	TInt r = FindBoundLine(aId, line);
	if (r != KErrNone)
		return r;
	aActive = (AsspRegister::Read32(ExtiSrcRegister(LineNumber(*line))) & MOD_SRC_SRR) != 0;
	return KErrNone;
}

EXPORT_C TInt GPIO::SetInterruptTrigger(TInt aId, TGpioDetectionTrigger aTrigger) {
	TExtiLine* line;
	TInt r = FindBoundLine(aId, line);
	if (r != KErrNone)
		return r;

	TUint32 edge;
	switch (aTrigger) {
		case EEdgeFalling:
			edge = SCU_EXTI_EDGE_EXT0_FALLING;
			break;
		case EEdgeRising:
			edge = SCU_EXTI_EDGE_EXT0_RISING;
			break;
		case EEdgeBoth:
			edge = SCU_EXTI_EDGE_EXT0_ANY;
			break;
		default:
			return KErrNotSupported;
	}
	TUint shift = LineNumber(*line) * SCU_EXTI_EDGE_EXT1_SHIFT;
	AsspRegister::Modify32(reinterpret_cast<TLinAddr>(&SCU_EXTI_EDGE), SCU_EXTI_EDGE_EXT0 << shift, edge << shift);
	return KErrNone;
}

EXPORT_C TInt GPIO::EnableWakeup(TInt /*aId*/) {
	return KErrNotSupported;
}

EXPORT_C TInt GPIO::DisableWakeup(TInt /*aId*/) {
	return KErrNotSupported;
}

EXPORT_C TInt GPIO::IsWakeupEnabled(TInt /*aId*/, TBool& /*aEnable*/) {
	return KErrNotSupported;
}

EXPORT_C TInt GPIO::SetWakeupTrigger(TInt /*aId*/, TGpioDetectionTrigger /*aTrigger*/) {
	return KErrNotSupported;
}

EXPORT_C TInt GPIO::SetDebounceTime(TInt /*aId*/, TInt /*aTime*/) {
	return KErrNotSupported;
}

EXPORT_C TInt GPIO::GetDebounceTime(TInt /*aId*/, TInt& /*aTime*/) {
	return KErrNotSupported;
}

EXPORT_C TInt GPIO::GetInputState(TInt aId, TGpioState& aState) {
	TInt r = CheckPin(aId);
	if (r != KErrNone)
		return r;
	aState = (GPIO_PIN(aId) & GPIO_DATA) == GPIO_DATA_HIGH ? EHigh : ELow;
	return KErrNone;
}

EXPORT_C TInt GPIO::SetOutputState(TInt aId, TGpioState aState) {
	TInt r = CheckPin(aId);
	if (r != KErrNone)
		return r;
	if (aState == EIdleState)
		return KErrNotSupported;
	AsspRegister::Modify32(PinRegister(aId), GPIO_DATA, aState == EHigh ? GPIO_DATA_HIGH : GPIO_DATA_LOW);
	return KErrNone;
}

EXPORT_C TInt GPIO::GetOutputState(TInt aId, TGpioState& aState) {
	return GetInputState(aId, aState);
}

// The asynchronous forms serve GPIO extenders behind a bus; the pins of the GPIO module answer synchronously
EXPORT_C TInt GPIO::GetInputState(TInt /*aId*/, TGpioCallback* /*aCb*/) {
	return KErrNotSupported;
}

EXPORT_C TInt GPIO::SetOutputState(TInt /*aId*/, TGpioState /*aState*/, TGpioCallback* /*aCb*/) {
	return KErrNotSupported;
}

EXPORT_C TInt GPIO::StaticExtension(TInt /*aId*/, TInt /*aCmd*/, TAny* /*aArg1*/, TAny* /*aArg2*/) {
	return KErrNotSupported;
}

// Bind every external interrupt line to its dispatcher; a line requests interrupts once a client enables it
DECLARE_STANDARD_EXTENSION() {
	for (TInt line = 0; line < KExtiLineCount; ++line) {
		AsspRegister::Write32(ExtiSrcRegister(line), MOD_SRC_CLRR);
		TInt r = Interrupt::Bind(VIC_SCU_EXTI0_IRQ + line, ExtiIsr, &ExtiLines[line]);
		if (r < 0)
			return r;
		r = Interrupt::Enable(VIC_SCU_EXTI0_IRQ + line);
		if (r != KErrNone)
			return r;
	}
	return KErrNone;
}
