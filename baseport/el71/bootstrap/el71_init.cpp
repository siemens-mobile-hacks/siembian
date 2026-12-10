// BenQ-Siemens EL71 bootstrap: the board's hardware set-up in C++, called by InitialiseHardware (pmb8876.s). The
// values are those the EL71 firmware writes; BOARD_HEADER (tools/board.sh) gives the RAM.

#include <pmb8876_init.h>
#include BOARD_HEADER

// Flash on CS0 with four clock cycles per command phase (CMULT 4), as the firmware's boot code sets it before the
// clocks go up
const TUint32 KEl71FlashBusCon = 0x80502600;

// SDRAM on CS1 (firmware FUN_a0002578): bus, refresh, mode and the control words of the two chip geometries
const TUint32 KEl71SdramBusCon = 0x30720200;
const TUint32 KEl71SdramRefresh = 0x00000019;
const TUint32 KEl71SdramMode = 0x00000023;
const TUint32 KEl71SdramControl = 0x208D1070;
const TUint32 KEl71SdramAltControl = 0x00891C70;

const TUint32 KEl71DebugBaudRate = 115200;

// The PMIC resets the phone unless its watchdog input PM_WADOG toggles. The preloader leaves it a driven output
// whose level must not change here (pmb887x-dev lib/wdt.c); drive it high when nothing drives it yet.
const TUint32 KEl71GpioPmWadog = GPIO_DSPOUT1;

void BoardInitialiseHardware()
	{
	Pmb8876StopWatchdog();
	if ((GPIO_PIN(KEl71GpioPmWadog) & (GPIO_PS | GPIO_DIR)) != (GPIO_PS_MANUAL | GPIO_DIR_OUT))
		GPIO_PIN(KEl71GpioPmWadog) = GPIO_PS_MANUAL | GPIO_DIR_OUT | GPIO_DATA_HIGH;
	EBU_BUSCON(0) = KEl71FlashBusCon;
	Pmb8876StartSdram(KHwRamBaseAddr, KHwRamSize, KEl71SdramBusCon, KEl71SdramRefresh, KEl71SdramMode,
		KEl71SdramControl, KEl71SdramAltControl);
	Pmb8876StartPll();
	Pmb8876StartDebugUart(KEl71DebugBaudRate);
	}
