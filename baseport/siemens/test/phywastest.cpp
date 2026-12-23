#include <kernel/kern_priv.h>
#include <accessory.h>

struct TCableEvent {
	TWiredAccessory iAccessory;
	TBool iChargerPresent;
};

static const TCableEvent KCableSequence[] = {
	{ EWiredNone, EFalse },
	{ EWiredSerial, EFalse },
	{ EWiredNone, EFalse },
	{ EWiredUsbPowered, EFalse },
	{ EWiredUsbPowered, ETrue },
	{ EWiredUsbPowered, EFalse },
	{ EWiredNone, EFalse },
	{ EWiredUsb, EFalse },
	{ EWiredNone, EFalse }
};
const TInt KCableCount = sizeof(KCableSequence) / sizeof(KCableSequence[0]);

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
	TInt iEdges;
	TBool iStarted;
	TInt iFirstCable;
	TInt iLateCable;
};

static void CheckCable(const TPhyWasEvent& aEvent, TInt& aIndex) {
	const TCableEvent& expected = KCableSequence[aIndex++];
	if (aEvent.iButtonDown || aEvent.iAccessory != expected.iAccessory || aEvent.iChargerPresent != expected.iChargerPresent)
		Kern::Fault("Cable sequence", aIndex);
}

DPhyWasTest::DPhyWasTest()
	: iFirst(First, this, Kern::DfcQue0(), 2), iLate(Late, this, Kern::DfcQue0(), 1),
	  iCancelled(Cancelled, this, Kern::DfcQue0(), 1) {
}

void DPhyWasTest::First(TAny* aSelf) {
	DPhyWasTest& self = *static_cast<DPhyWasTest*>(aSelf);
	TPhyWasEvent state;
	TWiredAccessory current = PhyWas::State().iAccessory;
	if (current == EWiredStereo && !self.iStarted) {
		while (PhyWas::NextChange(self.iFirst, state) == KErrNone) {
			if (state.iAccessory == EWiredStereo)
				self.iStarted = ETrue;
		}
		if (!self.iStarted)
			Kern::Fault("Initial state", 6);
		if (PhyWas::Subscribe(self.iLate) != KErrNone || PhyWas::Subscribe(self.iLate) != KErrAlreadyExists)
			Kern::Fault("Late subscriber", 1);
		if (PhyWas::Subscribe(self.iCancelled) != KErrNone)
			Kern::Fault("Cancel subscribe", 2);
		PhyWas::Unsubscribe(self.iCancelled);
	} else if (current == EWiredStereo) {
		++self.iEdges;
		if (self.iEdges == 2) {
			if (PhyWas::NextChange(self.iFirst, state) != KErrNone || !state.iButtonDown ||
				PhyWas::NextChange(self.iFirst, state) != KErrNone || state.iButtonDown ||
				PhyWas::NextChange(self.iFirst, state) != KErrNotFound)
				Kern::Fault("Lost button", 7);
			Kern::Printf("Observer pair");
		} else if (self.iEdges == 34) {
			if (PhyWas::NextChange(self.iFirst, state) != KErrNone ||
				state.iAccessory != EWiredStereo || !state.iButtonDown)
				Kern::Fault("Full history", 11);
			Kern::Printf("Observer full");
		} else if (self.iEdges == 36) {
			if (PhyWas::NextChange(self.iFirst, state) != KErrOverflow ||
				state.iAccessory != EWiredStereo || state.iButtonDown ||
				PhyWas::NextChange(self.iFirst, state) != KErrNotFound)
				Kern::Fault("Lost overflow", 8);
			Kern::Printf("Observer resynced");
		}
	}
	if (!self.iStarted || current == EWiredStereo)
		return;
	while (PhyWas::NextChange(self.iFirst, state) == KErrNone) {
		if (self.iFirstCable == KCableCount) {
			if (self.iLateCable != KCableCount || state.iAccessory != EWiredMono)
				Kern::Fault("Missing mono", 10);
			PhyWas::Unsubscribe(self.iFirst);
			Kern::Printf("Observer mono");
			return;
		}
		CheckCable(state, self.iFirstCable);
	}
}

void DPhyWasTest::Late(TAny* aSelf) {
	DPhyWasTest& self = *static_cast<DPhyWasTest*>(aSelf);
	TPhyWasEvent state;
	if (self.iLateCable == KCableCount || PhyWas::NextChange(self.iLate, state) != KErrNone)
		Kern::Fault("Unexpected state", 3);
	if (state.iAccessory == EWiredStereo && self.iEdges) {
		if (state.iButtonDown != (self.iEdges & 1))
			Kern::Fault("Button order", 9);
		return;
	}
	if (state.iAccessory == EWiredStereo) {
		Kern::Printf("Observer stereo");
		return;
	}
	do {
		CheckCable(state, self.iLateCable);
		if (state.iAccessory == EWiredUsbPowered)
			Kern::Printf("Observer charger %d", state.iChargerPresent);
		if (self.iLateCable == KCableCount) {
			PhyWas::Unsubscribe(self.iLate);
			Kern::Printf("Observer removed");
			return;
		}
	} while (PhyWas::NextChange(self.iLate, state) == KErrNone);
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
