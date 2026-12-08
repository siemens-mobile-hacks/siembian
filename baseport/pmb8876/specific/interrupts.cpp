// PMB8876 (S-Gold2) variant: the Interrupt API on the VIC.

#include "pmb8876_priv.h"

__ASSERT_COMPILE(sizeof(SInterruptHandler) == 8);	// Pmb8876Interrupt::IrqDispatch indexes the table

SInterruptHandler Pmb8876Interrupt::Handlers[KPmb8876InterruptCount];

static TBool IsValidInterrupt(TInt aId)
	{
	return aId >= 0 && aId < KPmb8876InterruptCount;
	}

void Pmb8876Interrupt::Init1()
	{
	for (TInt id = 0; id < KPmb8876InterruptCount; ++id)
		{
		Handlers[id].iPtr = (TAny*)id;
		Handlers[id].iIsr = Spurious;
		AsspRegister::Write32(KHwBaseVic + KHoVicCon + id * 4, 0);
		}
	Arm::SetIrqHandler((TLinAddr)IrqDispatch);
	Arm::SetFiqHandler((TLinAddr)FiqDispatch);
	}

void Pmb8876Interrupt::Spurious(TAny* aId)
	{
	Kern::Fault("SpuriousInt", (TInt)aId);
	}

EXPORT_C TInt Interrupt::Bind(TInt anId, TIsr anIsr, TAny* aPtr)
	{
	if (!IsValidInterrupt(anId))
		return KErrArgument;
	SInterruptHandler& handler = Pmb8876Interrupt::Handlers[anId];
	TInt irq = NKern::DisableAllInterrupts();
	TInt r = KErrInUse;
	if (handler.iIsr == Pmb8876Interrupt::Spurious)
		{
		handler.iPtr = aPtr;
		handler.iIsr = anIsr;
		r = KErrNone;
		}
	NKern::RestoreInterrupts(irq);
	return r;
	}

EXPORT_C TInt Interrupt::Unbind(TInt anId)
	{
	if (!IsValidInterrupt(anId))
		return KErrArgument;
	SInterruptHandler& handler = Pmb8876Interrupt::Handlers[anId];
	TInt irq = NKern::DisableAllInterrupts();
	TInt r = KErrGeneral;
	if (handler.iIsr != Pmb8876Interrupt::Spurious)
		{
		AsspRegister::Write32(KHwBaseVic + KHoVicCon + anId * 4, 0);
		handler.iPtr = (TAny*)anId;
		handler.iIsr = Pmb8876Interrupt::Spurious;
		r = KErrNone;
		}
	NKern::RestoreInterrupts(irq);
	return r;
	}

EXPORT_C TInt Interrupt::Enable(TInt anId)
	{
	if (!IsValidInterrupt(anId))
		return KErrArgument;
	if (Pmb8876Interrupt::Handlers[anId].iIsr == Pmb8876Interrupt::Spurious)
		return KErrNotReady;
	AsspRegister::Write32(KHwBaseVic + KHoVicCon + anId * 4, KVicConPriority);
	return KErrNone;
	}

EXPORT_C TInt Interrupt::Disable(TInt anId)
	{
	if (!IsValidInterrupt(anId))
		return KErrArgument;
	AsspRegister::Write32(KHwBaseVic + KHoVicCon + anId * 4, 0);
	return KErrNone;
	}

// The VIC latches nothing: each module clears its own service request
EXPORT_C TInt Interrupt::Clear(TInt anId)
	{
	return IsValidInterrupt(anId) ? KErrNone : KErrArgument;
	}

EXPORT_C TInt Interrupt::SetPriority(TInt /*anId*/, TInt /*aPriority*/)
	{
	return KErrNotSupported;
	}
