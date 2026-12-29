#ifndef __OV9650_H__
#define __OV9650_H__

#include <camera_hardware.h>

// Not a register: a pause of iValue milliseconds
const TUint8 KOv9650Delay = 0xff;

struct TOv9650Setting {
	TUint8 iRegister;
	TUint8 iValue;
};

struct TOv9650Module {
	const TOv9650Setting* iSettings;
	TInt iCount;
	TCameraFrameSize iFrameSize;
};

class TOv9650 : public MCameraSensor {
public:
	explicit TOv9650(const TOv9650Module& aModule);
	virtual const TCameraFrameSize& FrameSize() const;
	virtual TInt StartSetup(MCameraBus& aBus);
	virtual TInt ContinueSetup(MCameraBus& aBus, TInt& aDelayMs);
	virtual TInt ShowColorBars(MCameraBus& aBus);
private:
	const TOv9650Module& iModule;
	TInt iIndex;
};

#endif
