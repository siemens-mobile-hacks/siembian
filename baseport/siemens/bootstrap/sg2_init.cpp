#include <pmb8876_init.h>
#include BOARD_HEADER

const TUint32 KEl71FlashBusCon = 0x80502600;

const TUint32 KEl71SdramBusCon = 0x30720200;
const TUint32 KEl71SdramRefresh = 0x00000019;
const TUint32 KEl71SdramMode = 0x00000023;
const TUint32 KEl71SdramControl = 0x208D1070;
const TUint32 KEl71SdramAltControl = 0x00891C70;

const TUint32 KEl71DebugBaudRate = 115200;

const TUint32 KStmRmc = 26;
const TUint32 KStmRmc2 = KHwBootFpi2Hz / 1000000 - KStmRmc;

TUint32 BoardInitialiseHardware() {
	Pmb8876StopWatchdog();
	Pmb8876StartFlash(KHwFlashBaseAddr, KHwFlashSize, KEl71FlashBusCon);
	Pmb8876StartSdram(KHwRamBaseAddr, KHwRamSize, KEl71SdramBusCon, KEl71SdramRefresh, KEl71SdramMode,
		KEl71SdramControl, KEl71SdramAltControl);
	Pmb8876StartPll();
	STM_CLC = (KStmRmc << MOD_CLC_RMC_SHIFT) | (KStmRmc2 << STM_CLC_RMC2_SHIFT);
	TUint32 pin = GPIO_PIN(GPIO_DSPOUT1);
	bool needsOutput = (pin & (GPIO_PS | GPIO_DIR)) != (GPIO_PS_MANUAL | GPIO_DIR_OUT);
	if (needsOutput || !(SCU_RST_SR & (SCU_RST_SR_HDRST | SCU_RST_SR_SFTRST)))
		GPIO_PIN(GPIO_DSPOUT1) = GPIO_PS_MANUAL | GPIO_DIR_OUT | GPIO_DATA_HIGH;
	TUint32 watchdogTime = STM_TIM0;
	Pmb8876StartDebugUart(KEl71DebugBaudRate);
	return watchdogTime;
}
