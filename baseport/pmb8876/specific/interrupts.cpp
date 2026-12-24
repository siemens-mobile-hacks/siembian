#include "pmb8876_priv.h"
#include <kernel/cache.h>

__ASSERT_COMPILE(sizeof(SInterruptHandler) == 8);	// Pmb8876Interrupt::IrqDispatch indexes the table

__ASSERT_COMPILE(VIC_IRQ_COUNT * sizeof(SInterruptHandler) <= KHwLinSeparation / 2);
SInterruptHandler* const Pmb8876Interrupt::Handlers = reinterpret_cast<SInterruptHandler*>(KIrqHandlers);
extern "C" const TUint8 FiqDispatch[];
extern "C" const TUint8 IrqDispatchEnd[];

static TBool IsValidInterrupt(TInt aId) {
	return aId >= 0 && aId < VIC_IRQ_COUNT;
}

void Pmb8876Interrupt::Init1() {
	for (TInt id = 0; id < VIC_IRQ_COUNT; ++id) {
		Handlers[id].iPtr = (TAny*)id;
		Handlers[id].iIsr = Spurious;
		VIC_CON(id) = 0;
	}
	const TUint8* code = reinterpret_cast<const TUint8*>(&IrqDispatch);
	TInt size = IrqDispatchEnd - code;
	if (size <= 0 || TUint(size) > KIrqHandlers - KHwIrqPage)
		Kern::Fault("IrqCode", size);
	memcpy(reinterpret_cast<TAny*>(KHwIrqPage), code, size);
	Cache::IMB_Range(KHwIrqPage, size);
	Arm::SetIrqHandler(KHwIrqPage);
	Arm::SetFiqHandler(KHwIrqPage + (FiqDispatch - code));
}

void Pmb8876Interrupt::Spurious(TAny* aId) {
	Kern::Fault("SpuriousInt", (TInt)aId);
}

EXPORT_C TInt Interrupt::Bind(TInt anId, TIsr anIsr, TAny* aPtr) {
	if (!IsValidInterrupt(anId))
		return KErrArgument;
	SInterruptHandler& handler = Pmb8876Interrupt::Handlers[anId];
	TInt irq = NKern::DisableAllInterrupts();
	TInt r = KErrInUse;
	if (handler.iIsr == Pmb8876Interrupt::Spurious) {
		handler.iPtr = aPtr;
		handler.iIsr = anIsr;
		r = KErrNone;
	}
	NKern::RestoreInterrupts(irq);
	return r;
}

EXPORT_C TInt Interrupt::Unbind(TInt anId) {
	if (!IsValidInterrupt(anId))
		return KErrArgument;
	SInterruptHandler& handler = Pmb8876Interrupt::Handlers[anId];
	TInt irq = NKern::DisableAllInterrupts();
	TInt r = KErrGeneral;
	if (handler.iIsr != Pmb8876Interrupt::Spurious) {
		VIC_CON(anId) = 0;
		handler.iPtr = (TAny*)anId;
		handler.iIsr = Pmb8876Interrupt::Spurious;
		r = KErrNone;
	}
	NKern::RestoreInterrupts(irq);
	return r;
}

EXPORT_C TInt Interrupt::Enable(TInt anId) {
	if (!IsValidInterrupt(anId))
		return KErrArgument;
	if (Pmb8876Interrupt::Handlers[anId].iIsr == Pmb8876Interrupt::Spurious)
		return KErrNotReady;
	TUint32 priority = KVicConPriorityLowest;
	if (anId == VIC_TPU_INT0_IRQ) {
		priority = KTpuFramePriority;
	} else if (anId == VIC_SCCU_WAKE_IRQ) {
		priority = 11;
	}
	VIC_CON(anId) = priority;
	return KErrNone;
}

EXPORT_C TInt Interrupt::Disable(TInt anId) {
	if (!IsValidInterrupt(anId))
		return KErrArgument;
	VIC_CON(anId) = 0;
	return KErrNone;
}

// The VIC latches nothing: each module clears its own service request
EXPORT_C TInt Interrupt::Clear(TInt anId) {
	return IsValidInterrupt(anId) ? KErrNone : KErrArgument;
}

EXPORT_C TInt Interrupt::SetPriority(TInt /*anId*/, TInt /*aPriority*/) {
	return KErrNotSupported;
}
