#include <pmb8876_init.h>
#include BOARD_HEADER

const TUint32 KFlashChipSize = 0x04000000;
const TUint32 KEl71FlashBusCon = 0x80502600;

#ifdef SIMBA_RAM_BOOT
const TUint32 KEl71DebugBaudRate = 1625000;
#else
const TUint32 KEl71SdramBusCon = 0x30720200;
const TUint32 KEl71SdramRefresh = 0x00000019;
const TUint32 KEl71SdramMode = 0x00000023;
const TUint32 KEl71SdramControl = 0x208D1070;
const TUint32 KEl71SdramAltControl = 0x00891C70;

const TUint32 KEl71DebugBaudRate = 115200;
#endif

const TUint32 KStmRmc = 26;
const TUint32 KStmRmc2 = KHwBootFpi2Hz / 1000000 - KStmRmc;

TUint32 BoardInitialiseHardware() {
#ifndef SIMBA_RAM_BOOT
	Pmb8876StopWatchdog();
#endif
	Pmb8876StartFlash(0, KHwFlashBaseAddr, KFlashChipSize, KEl71FlashBusCon);
	if (KHwFlashSize > KFlashChipSize)
		Pmb8876StartFlash(2, KHwFlashBaseAddr + KFlashChipSize, KFlashChipSize, KEl71FlashBusCon);
#ifdef SIMBA_RAM_BOOT
	Pmb8876WriteDebugChar(USART0, 'S');
	TUint32 timings = EBU_SDRMCON_CRP | EBU_SDRMCON_CRCD | EBU_SDRMCON_CRC | EBU_SDRMCON_CRCE;
	EBU_SDRMCON(0) = (EBU_SDRMCON(0) & ~timings) | (0x00D7A870 & timings);
	EBU_SDRMREF(0) = (EBU_SDRMREF(0) & ~EBU_SDRMREF_REFRESHC) | 0x19;
	while (USART_FSTAT(USART0) & USART_FSTAT_TXFFL)
		;
#else
	Pmb8876StartSdram(KHwRamBaseAddr, KHwRamSize, KEl71SdramBusCon, KEl71SdramRefresh, KEl71SdramMode,
		KEl71SdramControl, KEl71SdramAltControl);
#endif
	Pmb8876StartPll();
	STM_CLC = (KStmRmc << MOD_CLC_RMC_SHIFT) | (KStmRmc2 << STM_CLC_RMC2_SHIFT);
#ifndef SIMBA_RAM_BOOT
	TUint32 pin = GPIO_PIN(GPIO_DSPOUT1);
	bool needsOutput = (pin & (GPIO_PS | GPIO_DIR)) != (GPIO_PS_MANUAL | GPIO_DIR_OUT);
	if (needsOutput || !(SCU_RST_SR & (SCU_RST_SR_HDRST | SCU_RST_SR_SFTRST)))
		GPIO_PIN(GPIO_DSPOUT1) = GPIO_PS_MANUAL | GPIO_DIR_OUT | GPIO_DATA_HIGH;
#else
	USART_CON(USART0) &= ~USART_CON_CON_R;
#endif
	TUint32 watchdogTime = STM_TIM0;
	Pmb8876StartDebugUart(KEl71DebugBaudRate);
#ifdef SIMBA_RAM_BOOT
	Pmb8876WriteDebugChar(USART0, 'R');
	Pmb8876WriteDebugChar(USART0, '\n');
#endif
	return watchdogTime;
}
