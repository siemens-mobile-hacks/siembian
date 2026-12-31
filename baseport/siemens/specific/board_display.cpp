#include <kernel/kernel.h>
#include <pmb8876.h>
#include <pmb8876_display.h>
#include <siemens_board.h>
#include <jbt6k71.h>
#include <pd161971a.h>

const TUint32 KGpioOutput = GPIO_PS_MANUAL | GPIO_DIR_OUT;
const TUint32 KGpioInput = GPIO_PS_MANUAL | GPIO_DIR_IN;
const TUint32 KGpioDifAlt = GPIO_IS_ALT0 | GPIO_OS_ALT0 | GPIO_PS_ALT;
const TInt KPanelProbeSettleMs = 19;

static const TDifWiring KPanelWiring = {DIF_CSREG_CS1, GPIO_DIF_CS1, GPIO_DIF_RESET1, GPIO_DIF_RESET2};

static TJbt6k71 ThePanelJbt6k71;
static TPd161971a ThePanelPd161971a;

// The panels differ in which lines of the DIF connector are bridged to CS1: the firmware drives CD, D0 and D1
// in turn and reads back CS1
static TBool Cs1FollowsLine(TInt aLine) {
	TBool follows = ETrue;
	for (TInt level = 0; level <= 1; ++level) {
		GPIO_PIN(aLine) = KGpioOutput | (level ? GPIO_DATA_HIGH : GPIO_DATA_LOW);
		NKern::Sleep(NKern::TimerTicks(KPanelProbeSettleMs));
		TBool high = (GPIO_PIN(GPIO_DIF_CS1) & GPIO_DATA) == GPIO_DATA_HIGH;
		follows = follows && high == (level == 1);
	}
	return follows;
}

static TSiemensPanel DetectPanel(TSiemensPanel aPanelWithCdBridge, TInt& aSubvariant) {
	GPIO_PIN(GPIO_DIF_CS1) = KGpioOutput | GPIO_DATA_LOW;
	GPIO_PIN(GPIO_DIF_CS1) = KGpioInput;
	GPIO_PIN(GPIO_DIF_D0) = KGpioDifAlt;
	GPIO_PIN(GPIO_DIF_D1) = KGpioDifAlt | GPIO_PDPU_PULLDOWN;
	TBool followsCd = Cs1FollowsLine(GPIO_DIF_CD);
	GPIO_PIN(GPIO_DIF_CD) = KGpioInput;
	TBool followsD0 = Cs1FollowsLine(GPIO_DIF_D0);
	GPIO_PIN(GPIO_DIF_D0) = KGpioDifAlt;
	TBool followsD1 = Cs1FollowsLine(GPIO_DIF_D1);
	GPIO_PIN(GPIO_DIF_CS1) = KGpioDifAlt;
	GPIO_PIN(GPIO_DIF_CD) = KGpioDifAlt;
	GPIO_PIN(GPIO_DIF_D0) = KGpioDifAlt;
	GPIO_PIN(GPIO_DIF_D1) = KGpioDifAlt;

	if (followsCd) {
		aSubvariant = (followsD0 ? 0 : 2) + (followsD1 ? 0 : 1);
		return aPanelWithCdBridge;
	}
	if (followsD0 && followsD1) {
		aSubvariant = 3;
		return EPanelPd161971a;
	}
	aSubvariant = followsD0 ? 2 : (followsD1 ? 0 : 1);
	return EPanelJbt6k71;
}

const TDifWiring& DisplayBoardWiring() {
	return KPanelWiring;
}

MDisplayPanel* DisplayBoardPanel() {
	GPIO_PIN(GPIO_DIF_VD) = GPIO_PS_MANUAL;
	GPIO_PIN(GPIO_DIF_RESET2) = KGpioInput;
	const TSiemensModel& model = *static_cast<SiemensBoard*>(Arch::TheAsic())->iModel;
	TInt subvariant;
	TSiemensPanel panel = DetectPanel(model.iPanelWithCdBridge, subvariant);
	Kern::Printf("LCD: panel type %d, subvariant %d", panel, subvariant);
	switch (panel) {
		case EPanelJbt6k71:
			return &ThePanelJbt6k71;
		case EPanelPd161971a:
			return &ThePanelPd161971a;
		default:
			return NULL;
	}
}
