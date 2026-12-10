#include <kernel/kernel.h>
#include <siemens_board.h>

static const TSiemensModel KSg2Models[] = {
	{0x28, "EL71", EVboostLightControl, EFalse, EFalse},
	{0x2D, "E71", EVboostSupplyEnable, ETrue, ETrue},
};

NONSHARABLE_CLASS(Sg2Board) : public SiemensBoard {
public:
	Sg2Board();
	virtual TInt VariantHal(TInt aFunction, TAny* a1, TAny* a2);
	virtual TPtr8 MachineConfiguration();
};

GLDEF_D Sg2Board TheVariant;

EXPORT_C Asic* VariantInitialise() {
	return &TheVariant;
}

Sg2Board::Sg2Board()
	: SiemensBoard(KSg2Models, sizeof(KSg2Models) / sizeof(KSg2Models[0])) {
}

TInt Sg2Board::VariantHal(TInt aFunction, TAny* a1, TAny* /*a2*/) {
	switch (aFunction) {
		case EVariantHalVariantInfo: {
			TVariantInfoV01Buf infoBuf;
			TVariantInfoV01& info = infoBuf();
			info.iRomVersion = Epoc::RomHeader().iVersion;
			info.iProcessorClockInKHz = Pmb8876Assp::CpuClockInKHz();
			Kern::InfoCopy(*static_cast<TDes8*>(a1), infoBuf);
			return KErrNone;
		}
		default:
			return KErrNotSupported;
	}
}

TPtr8 Sg2Board::MachineConfiguration() {
	return TPtr8((TUint8*)&Kern::MachineConfig(), sizeof(TMachineConfig), sizeof(TMachineConfig));
}
