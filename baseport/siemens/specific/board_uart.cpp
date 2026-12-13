#include <kernel/kern_priv.h>
#include <pmb8876.h>
#include <siemens_board.h>
#include <pmb8876_uart.h>

TUsartWiring ConfigureUsartPins(TInt aUnit) {
	if (aUnit == 0)
		return EUsartTwoWire;

	GPIO_PIN(GPIO_USART1_RXD) = GPIO_IS_ALT0;
	if (static_cast<SiemensBoard*>(Arch::TheAsic())->iHwid != KHwidEl71) {
		GPIO_PIN(GPIO_USART1_TXD) = GPIO_OS_ALT0;
		return EUsartTwoWire;
	}

	GPIO_PIN(GPIO_IRDA_TX) = GPIO_OS_ALT2;
	GPIO_PIN(GPIO_USART1_RTS) = GPIO_OS_ALT0;
	GPIO_PIN(GPIO_USART1_CTS) = GPIO_IS_ALT0;
	return EUsartRtsCts;
}
