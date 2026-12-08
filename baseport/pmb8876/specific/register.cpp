// PMB8876 (S-Gold2) variant: the read-modify-write register accesses of AsspRegister, which assp.h leaves to
// the base port, as template_assp/register.cpp implements them.

#include <assp.h>

TUint64 DoRead64(TLinAddr aAddr);
void DoWrite64(TLinAddr aAddr, TUint64 aValue);

EXPORT_C void AsspRegister::Modify8(TLinAddr aAddr, TUint8 aClearMask, TUint8 aSetMask)
	{
	TInt irq = NKern::DisableAllInterrupts();
	TUint8 value = *(volatile TUint8*)aAddr;
	*(volatile TUint8*)aAddr = (value & ~aClearMask) | aSetMask;
	NKern::RestoreInterrupts(irq);
	}

EXPORT_C void AsspRegister::Modify16(TLinAddr aAddr, TUint16 aClearMask, TUint16 aSetMask)
	{
	TInt irq = NKern::DisableAllInterrupts();
	TUint16 value = *(volatile TUint16*)aAddr;
	*(volatile TUint16*)aAddr = (value & ~aClearMask) | aSetMask;
	NKern::RestoreInterrupts(irq);
	}

EXPORT_C void AsspRegister::Modify32(TLinAddr aAddr, TUint32 aClearMask, TUint32 aSetMask)
	{
	TInt irq = NKern::DisableAllInterrupts();
	TUint32 value = *(volatile TUint32*)aAddr;
	*(volatile TUint32*)aAddr = (value & ~aClearMask) | aSetMask;
	NKern::RestoreInterrupts(irq);
	}

EXPORT_C TUint64 AsspRegister::Read64(TLinAddr aAddr)
	{
	TInt irq = NKern::DisableAllInterrupts();
	TUint64 value = DoRead64(aAddr);
	NKern::RestoreInterrupts(irq);
	return value;
	}

EXPORT_C void AsspRegister::Write64(TLinAddr aAddr, TUint64 aValue)
	{
	TInt irq = NKern::DisableAllInterrupts();
	DoWrite64(aAddr, aValue);
	NKern::RestoreInterrupts(irq);
	}

EXPORT_C void AsspRegister::Modify64(TLinAddr aAddr, TUint64 aClearMask, TUint64 aSetMask)
	{
	TInt irq = NKern::DisableAllInterrupts();
	TUint64 value = DoRead64(aAddr);
	DoWrite64(aAddr, (value & ~aClearMask) | aSetMask);
	NKern::RestoreInterrupts(irq);
	}
