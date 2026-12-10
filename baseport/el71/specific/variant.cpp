// BenQ-Siemens EL71 variant: the board class on the PMB8876 ASSP, after template_variant/specific/variant.cpp.

#include <pmb8876_assp.h>

NONSHARABLE_CLASS(El71) : public Pmb8876Assp
	{
public:
	virtual TInt VariantHal(TInt aFunction, TAny* a1, TAny* a2);
	virtual TPtr8 MachineConfiguration();
	};

GLDEF_D El71 TheVariant;

EXPORT_C Asic* VariantInitialise()
	{
	return &TheVariant;
	}

TInt El71::VariantHal(TInt /*aFunction*/, TAny* /*a1*/, TAny* /*a2*/)
	{
	return KErrNotSupported;
	}

TPtr8 El71::MachineConfiguration()
	{
	return TPtr8((TUint8*)&Kern::MachineConfig(), sizeof(TMachineConfig), sizeof(TMachineConfig));
	}
