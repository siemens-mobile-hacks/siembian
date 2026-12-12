#include <kernel/kernel.h>
#include <siemens_board.h>
#include <pmb8876_dsp.h>

static const TUint8 KDsp0800[] = {
#include <el71-dsp-0800.inc>
};
static const TUint8 KDsp0801[] = {
#include <el71-dsp-0801.inc>
};

TBool DspBoardSupported() {
	return static_cast<SiemensBoard*>(Arch::TheAsic())->iHwid == 0x28;
}

TPtrC8 DspBoardFirmware(TUint16 aMask) {
	switch (aMask) {
		case 0x0800:
			return TPtrC8(KDsp0800, sizeof(KDsp0800));
		case 0x0801:
			return TPtrC8(KDsp0801, sizeof(KDsp0801));
	}
	return TPtrC8();
}
