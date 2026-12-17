#ifndef __SIMHISTORY_H__
#define __SIMHISTORY_H__

_LIT(KSimHistoryDevice, "SimHistory");
const TUint32 KSimHistorySid = 0x7F887601;
const TInt KSimSaltSize = 16;
const TInt KSimDigestSize = 32;
const TInt KSimHistorySize = KSimSaltSize + 5 * KSimDigestSize;
typedef TBuf8<KSimHistorySize> TSimHistory;

enum TSimHistoryOperation {
	ELoadSimHistory,
	EWaitForSimHistory
};

#ifdef __KERNEL_MODE__
TInt InstallSimHistory();
void SimCheckHistory();
void SimHistoryReady(const TDesC8& aImsi);
TBool SimPreviouslyUsed();
TBool SimSubscriberUnchanged();
#endif

#endif
