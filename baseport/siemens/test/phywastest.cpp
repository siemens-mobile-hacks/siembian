#include <kernel/kern_priv.h>
#include <accessory.h>

class DPhyWasTest : public DBase {
public:
	DPhyWasTest();
	TDfc iFirst;
private:
	static void First(TAny* aSelf);
	static void Late(TAny* aSelf);
	static void Cancelled(TAny* aSelf);
	TDfc iLate;
	TDfc iCancelled;
	TBool iStarted;
	TBool iRemoved;
};

DPhyWasTest::DPhyWasTest()
	: iFirst(First, this, Kern::DfcQue0(), 2), iLate(Late, this, Kern::DfcQue0(), 1),
	  iCancelled(Cancelled, this, Kern::DfcQue0(), 1) {
}

void DPhyWasTest::First(TAny* aSelf) {
	DPhyWasTest& self = *static_cast<DPhyWasTest*>(aSelf);
	TPhyWasState state = PhyWas::State();
	if (state.iAccessory == EWiredStereo && !self.iStarted) {
		self.iStarted = ETrue;
		if (PhyWas::Subscribe(self.iLate) != KErrNone || PhyWas::Subscribe(self.iLate) != KErrAlreadyExists)
			Kern::Fault("Late subscriber", 1);
		if (PhyWas::Subscribe(self.iCancelled) != KErrNone)
			Kern::Fault("Cancel subscribe", 2);
		PhyWas::Unsubscribe(self.iCancelled);
	}
	if (self.iRemoved && state.iAccessory == EWiredMono) {
		PhyWas::Unsubscribe(self.iFirst);
		Kern::Printf("Observer mono");
	}
}

void DPhyWasTest::Late(TAny* aSelf) {
	DPhyWasTest& self = *static_cast<DPhyWasTest*>(aSelf);
	TPhyWasState state = PhyWas::State();
	if (self.iRemoved || state.iButtonDown)
		Kern::Fault("Unexpected state", 3);
	if (state.iAccessory == EWiredStereo) {
		Kern::Printf("Observer stereo");
	} else if (state.iAccessory == EWiredNone) {
		PhyWas::Unsubscribe(self.iLate);
		self.iRemoved = ETrue;
		Kern::Printf("Observer removed");
	} else {
		Kern::Fault("Unexpected cable", 4);
	}
}

void DPhyWasTest::Cancelled(TAny*) {
	Kern::Fault("Cancelled ran", 5);
}

DECLARE_STANDARD_EXTENSION() {
	DPhyWasTest* test = new DPhyWasTest;
	if (!test)
		return KErrNoMemory;
	TInt r = PhyWas::Subscribe(test->iFirst);
	if (r != KErrNone)
		delete test;
	return r;
}
