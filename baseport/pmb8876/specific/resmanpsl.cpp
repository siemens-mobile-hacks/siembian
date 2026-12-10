#include <drivers/resourcecontrol.h>
#include <pmb8876.h>
#include <pmb8876_assp.h>

const TUint KResmanDfcQPriority = 28;
const TUint16 KResmanKernelClients = 8;
const TUint16 KResmanUserClients = 1;
const TUint16 KResmanClientLevels = 8;
const TUint16 KResmanRequests = 0;
_LIT(KResmanName, "Pmb8876ResMan");
_LIT8(KCpuClockName, "CpuClock");

NONSHARABLE_CLASS(DPmb8876ResourceController) : public DPowerResourceController {
public:
	DPmb8876ResourceController();
private:
	virtual TInt DoInitController();
	virtual TInt DoRegisterStaticResources(RPointerArray<DStaticPowerResource>& aStaticResourceArray);
};

// The CPU profile is the highest level any client asks for, as in the phone firmware; without requests the CPU
// stays at the boot clock
NONSHARABLE_CLASS(DCpuClockResource) : public DStaticPowerResource {
public:
	DCpuClockResource();
	virtual TInt GetInfo(TDes8* aInfo) const;
private:
	virtual TInt DoRequest(TPowerRequest& aRequest);
};

static DPmb8876ResourceController TheController;

DECLARE_RESOURCE_MANAGER_EXTENSION(TheController) {
	new(&TheController) DPmb8876ResourceController;
}

DPmb8876ResourceController::DPmb8876ResourceController() {
}

TInt DPmb8876ResourceController::DoInitController() {
	TInt r = Kern::DfcQCreate(iDfcQ, KResmanDfcQPriority, &KResmanName);
	if (r != KErrNone)
		return r;
	SetDfcQ(iDfcQ);
	return InitPools(KResmanKernelClients, KResmanUserClients, KResmanClientLevels, KResmanRequests);
}

TInt DPmb8876ResourceController::DoRegisterStaticResources(
	RPointerArray<DStaticPowerResource>& aStaticResourceArray
) {
	DStaticPowerResource* cpuClock = new DCpuClockResource;
	if (cpuClock == NULL)
		return KErrNoMemory;
	TInt r = aStaticResourceArray.Append(cpuClock);
	if (r != KErrNone)
		delete cpuClock;
	return r;
}

DCpuClockResource::DCpuClockResource()
	: DStaticPowerResource(KCpuClockName, ECpu104MHz) {
	iFlags = EMultilevel | KShared;
}

TInt DCpuClockResource::GetInfo(TDes8* aInfo) const {
	DStaticPowerResource::GetInfo(aInfo);
	TPowerResourceInfoV01* info = reinterpret_cast<TPowerResourceInfoV01*>(aInfo);
	info->iMinLevel = ECpu52MHz;
	info->iMaxLevel = ECpu208MHz;
	return KErrNone;
}

TInt DCpuClockResource::DoRequest(TPowerRequest& aRequest) {
	switch (aRequest.ReqType()) {
		case TPowerRequest::EGet:
			aRequest.Level() = iCachedLevel;
			return KErrNone;
		case TPowerRequest::ESetDefaultLevel:
			aRequest.Level() = iDefaultLevel;
			break;
		case TPowerRequest::EChange:
			break;
		default:
			return KErrNotSupported;
	}
	if (aRequest.Level() < ECpu52MHz || aRequest.Level() > ECpu208MHz)
		return KErrArgument;
	Pmb8876Assp::SetCpuLevel(static_cast<TPmb8876CpuLevel>(aRequest.Level()));
	return KErrNone;
}
