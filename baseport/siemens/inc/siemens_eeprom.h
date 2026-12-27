#ifndef __SIEMENS_EEPROM_H__
#define __SIEMENS_EEPROM_H__

#include <e32cmn.h>
#include <pmb8876_boot.h>

// The EEPROM of Siemens phones: calibration and settings blocks the phone firmware keeps in the NOR flash. Read
// only: Symbian never writes it. Block ids below 5000 are in EELITE, the others in EEFULL. Each block has a version
// byte that tells its layout.
class SiemensEeprom {
public:
	static void Init();
	IMPORT_C static TInt ReadBlock(TInt aId, TDes8& aData, TInt& aVersion);
	// The end of the flash from aStart on that neither the EEPROM nor the firmware's log EXIT uses
	IMPORT_C static TInt FindFreeFlash(const TPmb8876FlashChip& aChip, TUint32 aStart, TUint32& aEnd);
};

#endif
