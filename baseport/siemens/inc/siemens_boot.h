#ifndef __SIEMENS_BOOT_H__
#define __SIEMENS_BOOT_H__

#include <pmb8876_boot.h>

struct TSiemensBootData {
	TPmb8876BootData iSoc;
	TUint32 iWatchdogTime;
};

#endif
