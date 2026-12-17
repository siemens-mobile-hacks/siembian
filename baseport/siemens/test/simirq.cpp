#include <kernel/kern_priv.h>
#include <assp.h>
#include <pmb8876.h>
#include "../../drivers/isi/simcard.h"

const TUint KPendingEvents = SIM_RIS_OK | SIM_RIS_ERR;
const TInt KSimDmaChannel = 0;

struct TReceiveProbe {
	volatile TUint32 iFirst;
	volatile TUint32 iLast;
};

static TUint32 ReceiveDestination() {
	if (!(DMAC_CH_CONFIG(KSimDmaChannel) & DMAC_CH_CONFIG_ENABLE))
		return 0;
	if (DMAC_CH_SRC_ADDR(KSimDmaChannel) != KHwPhysSimRx)
		return 0;
	return DMAC_CH_DST_ADDR(KSimDmaChannel);
}

static void SampleReceive(TAny* aPtr) {
	TReceiveProbe& probe = *static_cast<TReceiveProbe*>(aPtr);
	probe.iFirst = ReceiveDestination();
}

static void StopReceive(TAny* aPtr) {
	TReceiveProbe& probe = *static_cast<TReceiveProbe*>(aPtr);
	probe.iLast = ReceiveDestination();
	if (probe.iLast)
		SIM_CON &= ~SIM_CON_UARTON;
}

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
	return KErrNone;
}

static TInt TestReceiveTimeout(TSimCard& aCard) {
	if (aCard.SelectRecords(ESms) != 20)
		return 6;

	TReceiveProbe probe = {};
	NTimer sample(SampleReceive, &probe);
	NTimer stop(StopReceive, &probe);
	TBuf8<KSimSmsSize> record;
	TInt r = sample.OneShot(NKern::TimerTicks(30));
	if (r != KErrNone)
		return r;
	r = stop.OneShot(NKern::TimerTicks(75));
	if (r != KErrNone) {
		sample.Cancel();
		return r;
	}
	TUint32 start = STM_TIM0;
	r = aCard.ReadRecord(1, record);
	TUint32 elapsed = STM_TIM0 - start;
	stop.Cancel();
	sample.Cancel();
	if (!probe.iFirst || probe.iLast <= probe.iFirst)
		return 7;
	TUint32 advanced = probe.iLast - probe.iFirst;
	Kern::Printf("SIM DMA advanced %u bytes, read result %d after %u us", advanced, r, elapsed);
	if (advanced >= KSimSmsSize)
		return 7;
	if (r != KErrTimedOut || record.Length())
		return 8;
	if (SIM_DMAE || (DMAC_CH_CONFIG(KSimDmaChannel) & DMAC_CH_CONFIG_ENABLE))
		return 9;
	if ((DMAC_RAW_TC_STATUS & DMAC_RAW_TC_STATUS_CH0) || (DMAC_RAW_ERR_STATUS & DMAC_RAW_ERR_STATUS_CH0))
		return 10;

	r = aCard.Open();
	if (r != KErrNone)
		return r;
	if (aCard.SelectRecords(ESms) != 20 || aCard.ReadRecord(1, record))
		return 11;
	TBuf8<KSimSmsSize> erased;
	erased.Fill(0xFF, KSimSmsSize);
	erased[0] = 0;
	return record == erased ? KErrNone : 12;
}

DECLARE_STANDARD_EXTENSION() {
	TSimCard* card = new TSimCard;
	if (!card)
		return KErrNoMemory;
	TInt r = TestPendingInterrupt(*card);
	if (r == KErrNone)
		r = card->Open();
	if (r == KErrNone) {
		r = TestReceiveTimeout(*card);
		card->Close();
	}
	delete card;
	Kern::Printf("SIM IRQ regression result %d", r);
	return r;
}
