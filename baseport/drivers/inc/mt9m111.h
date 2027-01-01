#ifndef __MT9M111_H__
#define __MT9M111_H__

#include <camera_hardware.h>

// Not a register: a pause of iValue milliseconds
const TUint16 KMt9m111Delay = 0xffff;

// The high byte of iRegister is its page
struct TMt9m111Setting {
	TUint16 iRegister;
	TUint16 iValue;
};

struct TMt9m111Module {
	const TMt9m111Setting* iSettings;
	TInt iCount;
	TCameraFrameSize iFrameSize;
};

class TMt9m111 : public MCameraSensor {
public:
	explicit TMt9m111(const TMt9m111Module& aModule);
	virtual const TCameraFrameSize& FrameSize() const;
	virtual TInt StartSetup(MCameraBus& aBus);
	virtual TInt ContinueSetup(MCameraBus& aBus, TInt& aDelayMs);
	virtual TInt ShowColorBars(MCameraBus& aBus);
private:
	TInt SelectPage(MCameraBus& aBus, TUint8 aPage);
	TInt Write(MCameraBus& aBus, const TMt9m111Setting& aSetting);
private:
	const TMt9m111Module& iModule;
	TInt iIndex;
	TInt iPage;
};

#endif
