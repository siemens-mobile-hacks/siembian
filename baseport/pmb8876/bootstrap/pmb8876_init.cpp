#include "pmb8876_init.h"

const TUint32 KUsartFdvScale = 512;
const TUint32 KUsartBgMax = 8192;
const TUint32 KUsartTxFifoSize = 8;

// Each change of the watchdog needs a password access, which repeats WDTREL, WDTPW and ENDINIT and puts the
// WDTCON1 IR/DR bits in WDTHPW0, then a modify access; the new WDTCON1 takes effect when ENDINIT is set again.
void Pmb8876StopWatchdog() {
	TUint32 keep = SCU_WDTCON0 & (SCU_WDTCON0_WDTREL | SCU_WDTCON0_WDTPW | SCU_WDTCON0_ENDINIT);
	SCU_WDTCON0 = keep | SCU_WDTCON0_WDTHPW1;
	keep &= ~SCU_WDTCON0_ENDINIT;
	SCU_WDTCON0 = keep | SCU_WDTCON0_WDTHPW1 | SCU_WDTCON0_WDTLCK;
	SCU_WDTCON1 = SCU_WDTCON1_WDTDR;
	SCU_WDTCON0 = keep | SCU_WDTCON0_WDTHPW1 | SCU_WDTCON1_WDTDR;
	SCU_WDTCON0 = keep | SCU_WDTCON0_WDTHPW1 | SCU_WDTCON0_WDTLCK | SCU_WDTCON0_ENDINIT;
}

// CLK48M_CLKSEL 1 has no name in the register header
void Pmb8876StartPll() {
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

void Pmb8876StartDebugUart(TUint32 aBaudRate) {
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

void Pmb8876WriteDebugChar(TUint32 aUsart, TUint32 aChar) {
	while (((USART_FSTAT(aUsart) & USART_FSTAT_TXFFL) >> USART_FSTAT_TXFFL_SHIFT) >= KUsartTxFifoSize)
		;
	USART_TXB(aUsart) = aChar;
}
