// PMB8876 (S-Gold2) ASSP bootstrap: hardware set-up in C++, see pmb8876_init.h.

#include "pmb8876_init.h"

// USART baud rate generator: BG + 1 counts down FPI1 / 16, the fractional divider passes FDV of 512 pulses
// (pmb887x-dev lib/usart.c)
const TUint32 KUsartFdvScale = 512;
const TUint32 KUsartBgMax = 8192;
const TUint32 KUsartTxFifoSize = 8;

// Each change of the watchdog needs a password access, which repeats WDTREL, WDTPW and ENDINIT and puts the
// WDTCON1 IR/DR bits in WDTHPW0, then a modify access; the new WDTCON1 takes effect when ENDINIT is set again.
void Pmb8876StopWatchdog()
	{
	TUint32 keep = SCU_WDTCON0 & (SCU_WDTCON0_WDTREL | SCU_WDTCON0_WDTPW | SCU_WDTCON0_ENDINIT);
	SCU_WDTCON0 = keep | SCU_WDTCON0_WDTHPW1;
	keep &= ~SCU_WDTCON0_ENDINIT;
	SCU_WDTCON0 = keep | SCU_WDTCON0_WDTHPW1 | SCU_WDTCON0_WDTLCK;
	SCU_WDTCON1 = SCU_WDTCON1_WDTDR;
	SCU_WDTCON0 = keep | SCU_WDTCON0_WDTHPW1 | SCU_WDTCON1_WDTDR;
	SCU_WDTCON0 = keep | SCU_WDTCON0_WDTHPW1 | SCU_WDTCON0_WDTLCK | SCU_WDTCON0_ENDINIT;
	}

// The window of an EBU chip select is 2^(27 - MASK) bytes
static TUint32 EbuAddrSelMask(TUint32 aSize)
	{
	TUint32 mask = 27;
	while (aSize > 1)
		{
		aSize >>= 1;
		mask--;
		}
	return mask;
	}

// SDRAM on CS1 as the EL71 firmware brings it up (FUN_a0002578 in its cgu_initialize_early): when the first word
// does not survive a write 0x200 bytes further on, the chip has the other geometry and needs aAltControl
void Pmb8876StartSdram(TUint32 aBase, TUint32 aSize, TUint32 aBusCon, TUint32 aRefresh, TUint32 aMode,
	TUint32 aControl, TUint32 aAltControl)
	{
	EBU_CON |= EBU_CON_SDCMSEL | EBU_CON_BUSCLK_LMB_DIV2;
	EBU_ADDRSEL(1) = aBase | (EbuAddrSelMask(aSize) << EBU_ADDRSEL_MASK_SHIFT) | EBU_ADDRSEL_REGENAB;
	EBU_BUSCON(1) = aBusCon;
	EBU_SDRMREF(0) = aRefresh;
	EBU_SDRMCON(0) = aControl;
	EBU_SDRMOD(0) = aMode;

	volatile TUint16* sdram = reinterpret_cast<volatile TUint16*>(aBase);
	sdram[0] = 0x5555;
	sdram[0x100] = 0xCAFE;
	if (sdram[0] != 0x5555)
		EBU_SDRMCON(0) = aAltControl;
	}

// The boot clock profile of the EL71 firmware (cgu_initialize_early), pmb8876_clock.h: the PLL at
// 26 MHz * (NDIV 3 + 1), powered up and locked before its bypass is removed; AHB, CPU, EBU and FPI2 from the PLL,
// fSYS, FPI1 and AHB_PER at half of it, the DSP clock off. CLK48M_CLKSEL 1 is the firmware's value, unnamed in
// the register header.
void Pmb8876StartPll()
	{
	TUint32 osc = CGU_OSC;
	CGU_OSC = osc & ~CGU_OSC_PLL_POWER_UP;
	osc &= ~(CGU_OSC_PLL_POWER_UP | CGU_OSC_NDIV | CGU_OSC_MDIV);
	osc |= 3 << CGU_OSC_NDIV_SHIFT;
	CGU_OSC = osc;
	CGU_OSC = osc | CGU_OSC_PLL_POWER_UP;
	while (!(CGU_STAT & CGU_STAT_LOCK))
		;
	CGU_OSC = osc | CGU_OSC_PLL_POWER_UP | CGU_OSC_PLL_BYPASS_N;

	CGU_CON1 = CGU_CON1_FPI1_CLKSEL_PLL_DIV_2 | CGU_CON1_FSYS_CLKSEL_PLL | CGU_CON1_AHB_CLKSEL_PLL |
		CGU_CON1_FPI2_CLKSEL_PLL;
	CGU_CON2 = CGU_CON2_DSP_CLKSEL_DISABLE | CGU_CON2_EBU_CLKSEL_PLL | (1 << CGU_CON2_CPU_DIV_SHIFT) |
		(1 << CGU_CON2_CLK48M_CLKSEL_SHIFT) | CGU_CON2_MS_CLKSEL_DISABLE_01;
	CGU_CON3 = CGU_CON3_AHB_PER_CLKSEL_PLL_DIV_2;
	}

// USART0 at aBaudRate, 8N1, FIFOs on, from FPI1 of the boot clock profile
void Pmb8876StartDebugUart(TUint32 aBaudRate)
	{
	TUint32 maxBaudRate = KHwFpi1Hz / 16;
	TUint32 divider = maxBaudRate / aBaudRate;
	if (divider > KUsartBgMax)
		divider = KUsartBgMax;
	TUint32 fraction = static_cast<TUint32>((static_cast<TUint64>(aBaudRate) * divider * KUsartFdvScale +
		maxBaudRate / 2) / maxBaudRate);

	USART_CLC(USART0) = 1 << MOD_CLC_RMC_SHIFT;
	USART_BG(USART0) = divider - 1;
	USART_FDV(USART0) = fraction == KUsartFdvScale ? 0 : fraction;
	USART_CON(USART0) = USART_CON_M_ASYNC_8BIT | USART_CON_STP_ONE | USART_CON_REN | USART_CON_FDE |
		USART_CON_CON_R;
	USART_WHBCON(USART0) = USART_WHBCON_SETREN;
	USART_RXFCON(USART0) = USART_RXFCON_RXFEN | USART_RXFCON_RXFFLU;
	USART_TXFCON(USART0) = USART_TXFCON_TXFEN | USART_TXFCON_TXFFLU;
	GPIO_PIN(GPIO_USART0_RXD) = GPIO_IS_ALT0 | GPIO_OS_NONE | GPIO_PS_ALT | GPIO_DIR_IN;
	GPIO_PIN(GPIO_USART0_TXD) = GPIO_IS_NONE | GPIO_OS_ALT0 | GPIO_PS_ALT | GPIO_DIR_IN;
	}

// Wait for room in the transmit FIFO of the USART at aUsart, a physical or linear address, and queue aChar
void Pmb8876WriteDebugChar(TUint32 aUsart, TUint32 aChar)
	{
	while (((USART_FSTAT(aUsart) & USART_FSTAT_TXFFL) >> USART_FSTAT_TXFFL_SHIFT) >= KUsartTxFifoSize)
		;
	USART_TXB(aUsart) = aChar;
	}
