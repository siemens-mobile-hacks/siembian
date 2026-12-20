#ifndef PMB8876_I2C_H
#define PMB8876_I2C_H

#include <drivers/iic.h>

struct TPmb8876I2cPin {
	TUint32 iId;
	TUint32 iMode;
};

struct TPmb8876I2cConfig : public TConfigI2cV01 {
	TPmb8876I2cPin iClock;
	TPmb8876I2cPin iData;
};

#endif
