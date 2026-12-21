#include <pasic.h>
#include <pmb8876_sim.h>

const TInt KSimSupplyOn = 10;

TInt SimBoardSetPower(TBool aOn) {
	return Pasic::SetVoltage(EPasicVsimregA, aOn ? KSimSupplyOn : 0);
}
