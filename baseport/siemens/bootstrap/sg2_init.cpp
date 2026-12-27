#include <pmb8876_init.h>
#include <siemens_boot.h>

// The SDRAM settings of the firmware of all Siemens phones on PMB8876
const TSdramTimings KSdramTimings = {28, 38, 38, 86, 9, 15385};

const TUint32 KEl71DebugBaudRate = 115200;
const TUint32 KPreloaderBaudRate = 1625000;

const TUint32 KStmRmc = 26;
const TUint32 KStmRmc2 = KHwBootFpi2Hz / 1000000 - KStmRmc;

const TUint32 KCpuPageSize = 0x1000;
const TUint32 KRamVerbatim = 1;

static TPmb8876RamBank VerbatimBank(TUint32 aBase, TUint32 aSize) {
	TPmb8876RamBank bank = {aBase | KRamVerbatim, aSize};
	return bank;
}

// preloader89 has already set up the SDRAM and put the image there
TPmb8876BootData* BoardInitialiseHardware(TUint32 aRomAddress) {
	// The preloader stops the watchdog, and a second password access to it would reset the phone.
	bool fromPreloader = aRomAddress >= KHwRamBase;
	if (!fromPreloader)
		Pmb8876StopWatchdog();
	TUint32 ramSize = fromPreloader ? Pmb8876SdramSize() : Pmb8876ProbeSdram();
	while (ramSize == 0)
		;
	TSiemensBootData& boot = *reinterpret_cast<TSiemensBootData*>(KHwRamBase + ramSize - KCpuPageSize);
	boot.iSoc.iRamBanks[0] = VerbatimBank(KHwPhysPageDirectory, KHwPhysRestartPage - KHwPhysPageDirectory);
	boot.iSoc.iRamBanks[1] = VerbatimBank(KHwRamBase, ramSize);
	boot.iSoc.iRamBanks[2].iSize = 0;
	Pmb8876FindFlash(boot.iSoc);

	if (fromPreloader) {
		while (USART_FSTAT(USART0) & USART_FSTAT_TXFFL)
			;
	}
	Pmb8876StartPll();
	Pmb8876SetSdramTimings(KSdramTimings);
	Pmb8876SetFlashTimings(boot.iSoc);
	STM_CLC = (KStmRmc << MOD_CLC_RMC_SHIFT) | (KStmRmc2 << STM_CLC_RMC2_SHIFT);

	if (fromPreloader) {
		USART_CON(USART0) &= ~USART_CON_CON_R;
	} else {
		TUint32 pin = GPIO_PIN(GPIO_DSPOUT1);
		bool needsOutput = (pin & (GPIO_PS | GPIO_DIR)) != (GPIO_PS_MANUAL | GPIO_DIR_OUT);
		if (needsOutput || !(SCU_RST_SR & (SCU_RST_SR_HDRST | SCU_RST_SR_SFTRST)))
			GPIO_PIN(GPIO_DSPOUT1) = GPIO_PS_MANUAL | GPIO_DIR_OUT | GPIO_DATA_HIGH;
	}
	boot.iWatchdogTime = STM_TIM0;
	Pmb8876StartDebugUart(fromPreloader ? KPreloaderBaudRate : KEl71DebugBaudRate);
	return &boot.iSoc;
}
