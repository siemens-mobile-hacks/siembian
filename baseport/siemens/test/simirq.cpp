#include <kernel/kern_priv.h>
#include <assp.h>
#include <pmb8876.h>
#include "../../drivers/isi/simcard.h"

const TUint KPendingEvents = SIM_RIS_OK | SIM_RIS_ERR;

static TInt TestPendingInterrupt(TSimCard& aCard) {
	TInt r = aCard.Open();
	if (r != KErrNone)
		return r;

	if (VIC_CON(VIC_SIM_OK_IRQ)) {
		aCard.Close();
		return 5;
	}

	SIM_ISR = SIM_ISR_OK | SIM_ISR_ERR;
	SIM_IMSC = SIM_IMSC_OK;
	TUint pending = SIM_RIS;
	TUint masked = SIM_MIS;
	aCard.Close();

	if ((pending & KPendingEvents) != KPendingEvents)
		return 1;
	if (!(masked & SIM_MIS_OK))
		return 2;
	if (SIM_RIS & KPendingEvents)
		return 3;
	if (SIM_IMSC || SIM_DMAE || SIM_CON || SIM_IRQEN)
		return 4;

	r = aCard.Open();
	if (r == KErrNone)
		aCard.Close();
	return r;
}

DECLARE_STANDARD_EXTENSION() {
	TSimCard* card = new TSimCard;
	if (!card)
		return KErrNoMemory;
	TInt r = TestPendingInterrupt(*card);
	delete card;
	Kern::Printf("SIM IRQ regression result %d", r);
	return r;
}
