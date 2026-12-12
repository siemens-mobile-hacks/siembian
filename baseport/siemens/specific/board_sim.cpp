#include <pasic.h>
#include <pmb8876_sim.h>

const TInt KSimSupplyOn = 10;

TInt SimBoardSetPower(TBool aOn) {
	return Pasic::SetVoltage(EPasicVaudregA, aOn ? KSimSupplyOn : 0);
}
