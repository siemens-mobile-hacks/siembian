#include <kernel/kern_priv.h>
#include <assp.h>
#include <pmb8876.h>
#include <pmb8876_usart.h>

static void ErrorIsr(TAny* aDfc) {
	USART_ICR(USART0) = USART_ICR_ERR;
	TUint32 con = USART_CON(USART0);
	USART_WHBCON(USART0) = USART_WHBCON_CLRFE | USART_WHBCON_CLROE;
	if (con & USART_CON_FE)
		static_cast<TDfc*>(aDfc)->Add();
}

EXPORT_C TInt Pmb8876Usart::BindBreak(TDfc& aDfc) {
	TInt r = Interrupt::Bind(VIC_USART0_ERR_IRQ, ErrorIsr, &aDfc);
	if (r != KErrNone)
		return r;
	r = Interrupt::Enable(VIC_USART0_ERR_IRQ);
	if (r != KErrNone)
		Interrupt::Unbind(VIC_USART0_ERR_IRQ);
	return r;
}

EXPORT_C void Pmb8876Usart::EnableBreak(TBool aEnable) {
	TLinAddr mask = reinterpret_cast<TLinAddr>(&USART_IMSC(USART0));
	if (!aEnable) {
		AsspRegister::Modify32(mask, USART_IMSC_ERR, 0);
		return;
	}
	AsspRegister::Modify32(reinterpret_cast<TLinAddr>(&USART_CON(USART0)), 0, USART_CON_FEN);
	USART_WHBCON(USART0) = USART_WHBCON_CLRFE | USART_WHBCON_CLROE;
	USART_ICR(USART0) = USART_ICR_ERR;
	AsspRegister::Modify32(mask, 0, USART_IMSC_ERR);
}
