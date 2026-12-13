#ifndef __PMB8876_CPUVOTE_H__
#define __PMB8876_CPUVOTE_H__

#include <drivers/resourceman.h>
#include <pmb8876_assp.h>

_LIT8(KCpuClockResourceName, "CpuClock");

// A driver's vote for a minimum CPU clock, as the open peripherals of the phone firmware vote for 104 MHz
class TCpuClockVote {
public:
	inline TInt Create(const TDesC8& aClientName);
	inline void Request(TPmb8876CpuLevel aLevel);
	inline void Release();
	inline void Close();
private:
	TUint iClientId;
	TUint iResourceId;
};

inline TInt TCpuClockVote::Create(const TDesC8& aClientName) {
	TInt r = PowerResourceManager::RegisterClient(iClientId, aClientName);
	if (r != KErrNone)
		return r;
	TBuf8<sizeof("CpuClock")> resourceName(KCpuClockResourceName);
	r = PowerResourceManager::GetResourceId(iClientId, resourceName, iResourceId);
	if (r != KErrNone)
		Close();
	return r;
}

inline void TCpuClockVote::Request(TPmb8876CpuLevel aLevel) {
	PowerResourceManager::ChangeResourceState(iClientId, iResourceId, aLevel);
}

inline void TCpuClockVote::Release() {
	PowerResourceManager::DeRegisterClientLevelFromResource(iClientId, iResourceId);
}

inline void TCpuClockVote::Close() {
	PowerResourceManager::DeRegisterClient(iClientId);
}

#endif
