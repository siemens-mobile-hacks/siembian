#include "ebu.h"

const TUint32 KSdramChipSelect = 1;
const TUint32 KFirstAddressBit = 2;
const TUint32 KMaxAddressBits = 26;
const TUint32 KBankBits = 2;
const TUint32 KBankMaskBaseBit = 19;
const TUint32 KMinAddressBits = KBankMaskBaseBit + KBankBits + 1;
const TUint32 KColumnWidths = 4;
const TUint32 KTag = 0x5DA7C0DE;

const TUint32 KMinClocks = 2;
const TUint32 KMinRasClocks = 1;
const TUint32 KRfcExtension = 8;
const TUint32 KRefreshUnit = 64;
// 15 us at the slowest EBU clock, 26 MHz
const TUint32 KProbeRefresh = 6;
const TUint32 KProbeMode = EBU_SDRMOD_CASLAT_3 | EBU_SDRMOD_BURSTL_8;
const TUint32 KSlowestTimings = EBU_SDRMCON_CRAS | EBU_SDRMCON_CRSC | EBU_SDRMCON_CRP | EBU_SDRMCON_CRCD |
	EBU_SDRMCON_CRC | EBU_SDRMCON_CRCE;
const TUint32 KPowerUpSequence = 7 << EBU_SDRMCON_CRFSH_SHIFT;
const TUint32 KGeometry = EBU_SDRMCON_AWIDTH | EBU_SDRMCON_PAGEM | EBU_SDRMCON_BANKM;

static void WaitReady() {
	while (EBU_SDRSTAT(0) & EBU_SDRSTAT_SDRM_BUSY)
		;
}

static void Configure(TUint32 aAddressBits, TUint32 aGeometry) {
	EBU_ADDRSEL(KSdramChipSelect) = EbuAddrSel(KHwRamBase, aAddressBits);
	EBU_SDRMCON(0) = KSlowestTimings | KPowerUpSequence | aGeometry;
	EBU_SDRMOD(0) = KProbeMode;
	WaitReady();
}

// The number of address bits that select different words: a missing address line makes two tags share a word
static TUint32 CountAddressBits() {
	volatile TUint32* sdram = reinterpret_cast<volatile TUint32*>(KHwRamBase);
	sdram[0] = KTag;
	for (TUint32 bits = KFirstAddressBit; bits < KMaxAddressBits; ++bits) {
		sdram[(1u << bits) / sizeof(TUint32)] = KTag ^ (1u << bits);
		if (sdram[0] != KTag)
			return bits;
		for (TUint32 bit = KFirstAddressBit; bit <= bits; ++bit) {
			if (sdram[(1u << bit) / sizeof(TUint32)] != (KTag ^ (1u << bit)))
				return bits;
		}
	}
	return KMaxAddressBits;
}

// TC11IB User's Manual, EBU: AWIDTH n makes address bits 0 to n + 7 the column, PAGEM n compares the page from bit
// n + 8, and BANKM n compares the bank from bit 19 + n. The banks are the two highest address bits
TUint32 Pmb8876ProbeSdram() {
	EBU_CON &= ~(EBU_CON_BUSCLK | EBU_CON_SDCMSEL);
	EBU_BUSCON(KSdramChipSelect) = EBU_BUSCON_AGEN_SDRAM_0 | EBU_BUSCON_PORTW_16BIT | EBU_BUSCON_BCGEN_DQM |
		EBU_BUSCON_AALIGN;
	EBU_SDRMREF(0) = KProbeRefresh << EBU_SDRMREF_REFRESHC_SHIFT;

	TUint32 addressBits = 0;
	TUint32 columnWidth = 0;
	for (TUint32 width = 0; width < KColumnWidths; ++width) {
		Configure(KMaxAddressBits, width << EBU_SDRMCON_AWIDTH_SHIFT);
		TUint32 bits = CountAddressBits();
		if (bits > addressBits) {
			addressBits = bits;
			columnWidth = width;
		}
	}
	if (addressBits < KMinAddressBits)
		return 0;

	TUint32 bankMask = addressBits - KBankBits - KBankMaskBaseBit;
	Configure(addressBits, (columnWidth << EBU_SDRMCON_AWIDTH_SHIFT) | (columnWidth << EBU_SDRMCON_PAGEM_SHIFT) |
		(bankMask << EBU_SDRMCON_BANKM_SHIFT));
	return 1u << addressBits;
}

TUint32 Pmb8876SdramSize() {
	TUint32 mask = (EBU_ADDRSEL(KSdramChipSelect) & EBU_ADDRSEL_MASK) >> EBU_ADDRSEL_MASK_SHIFT;
	return 1u << (27 - mask);
}

// The contents survive: the mode register, whose write starts the power-up sequence, is only written to change it
void Pmb8876SetSdramTimings(const TSdramTimings& aTimings) {
	TUint32 rcd = NsToClocks(aTimings.iRcdNs, KHwEbuHz) - KMinClocks;
	TUint32 rp = NsToClocks(aTimings.iRpNs, KHwEbuHz) - KMinClocks;
	TUint32 rfc = NsToClocks(aTimings.iRfcNs, KHwEbuHz) - KMinClocks;
	TUint32 ras = NsToClocks(aTimings.iRasNs, KHwEbuHz) - KMinRasClocks;
	TUint32 casLatency = NsToClocks(aTimings.iClNs, KHwEbuHz);
	TUint32 refresh = static_cast<TUint32>(static_cast<TUint64>(aTimings.iRefreshNs) * KHwEbuHz / KNsPerSecond) /
		KRefreshUnit;

	EBU_SDRMCON(0) = (EBU_SDRMCON(0) & KGeometry) | KPowerUpSequence | (ras << EBU_SDRMCON_CRAS_SHIFT) |
		(rp << EBU_SDRMCON_CRP_SHIFT) | (rcd << EBU_SDRMCON_CRCD_SHIFT) |
		((rfc % KRfcExtension) << EBU_SDRMCON_CRC_SHIFT) | (rfc >= KRfcExtension ? EBU_SDRMCON_CRCE : 0);
	EBU_SDRMREF(0) = refresh << EBU_SDRMREF_REFRESHC_SHIFT;
	TUint32 mode = (casLatency << EBU_SDRMOD_CASLAT_SHIFT) | EBU_SDRMOD_BURSTL_8;
	if ((EBU_SDRMOD(0) & (EBU_SDRMOD_CASLAT | EBU_SDRMOD_BTYP | EBU_SDRMOD_BURSTL)) != mode) {
		EBU_SDRMOD(0) = mode;
		WaitReady();
	}
}
