#include <kernel/kernel.h>
#include <siemens_board.h>

struct TSg2Model {
	TInt iHwid;
	const char* iName;
};

static const TSg2Model KSg2Models[] = {
	{0x28, "EL71"},
	{0x2D, "E71"},
};

NONSHARABLE_CLASS(Sg2Board) : public SiemensBoard {
public:
	virtual void Init3();
	virtual TInt VariantHal(TInt aFunction, TAny* a1, TAny* a2);
	virtual TPtr8 MachineConfiguration();
};

GLDEF_D Sg2Board TheVariant;

EXPORT_C Asic* VariantInitialise() {
	return &TheVariant;
}

void Sg2Board::Init3() {
	SiemensBoard::Init3();
	for (TUint i = 0; i < sizeof(KSg2Models) / sizeof(KSg2Models[0]); ++i) {
		if (KSg2Models[i].iHwid == iHwid) {
			Kern::Printf("Siemens SG2 board: %s", KSg2Models[i].iName);
			return;
		}
	}
	Kern::Fault("Sg2Hwid", iHwid);
}

TInt Sg2Board::VariantHal(TInt /*aFunction*/, TAny* /*a1*/, TAny* /*a2*/) {
	return KErrNotSupported;
}

TPtr8 Sg2Board::MachineConfiguration() {
	return TPtr8((TUint8*)&Kern::MachineConfig(), sizeof(TMachineConfig), sizeof(TMachineConfig));
}
