#include "norflash.h"

const TUint32 KInterruptsMasked = 0xC0;

uint32_t nor_impl_get_time_us() {
	return STM_TIM0;
}

void nor_impl_sleep_us(uint32_t aUs) {
	NorRomSleep(aUs);
}

bool nor_impl_is_code(const nor_die_t* aDie, uint32_t aOffset, uint32_t aSize) {
	const TNorChip& chip = *static_cast<const TNorChip*>(aDie->context);
	TPhysAddr start = chip.iBase + aOffset;
	return start < chip.iRomEnd && chip.iRomStart < start + aSize;
}

void nor_impl_lock(nor_die_t* aDie, bool aMaskInterrupts) {
	TNorChip& chip = *static_cast<TNorChip*>(aDie->context);
	NorRomLock(chip.iLock);
	if (aMaskInterrupts) {
		TUint32 cpsr;
		asm volatile("mrs %0, cpsr" : "=r" (cpsr));
		asm volatile("msr cpsr_c, %0" : : "r" (cpsr | KInterruptsMasked) : "memory");
		chip.iInterrupts = cpsr;
	}
	*chip.iBusCon &= ~EBU_BUSCON_WRITE;
}

void nor_impl_unlock(nor_die_t* aDie, bool aMaskInterrupts) {
	TNorChip& chip = *static_cast<TNorChip*>(aDie->context);
	*chip.iBusCon |= EBU_BUSCON_WRITE;
	if (aMaskInterrupts)
		asm volatile("msr cpsr_c, %0" : : "r" (chip.iInterrupts) : "memory");
	NorRomUnlock(chip.iLock);
}

// The frame interrupt ends the wait at the latest after one tick
bool nor_impl_wait_irq(uint32_t aUs) {
	if (aUs != 0)
		asm volatile("mcr p15, 0, %0, c7, c0, 4" : : "r" (0) : "memory");
	return (VIC_IRQ_CON & VIC_IRQ_CON_PRIORITY) != 0;
}
