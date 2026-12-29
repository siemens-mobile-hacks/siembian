#ifndef __AUDIOPOLICY_H__
#define __AUDIOPOLICY_H__

#include <e32base.h>

// The client of the audio policy server, AudioPolicyClient.dll and AudioPolicyApiMsgs.dll. No header or source of them
// is public: the names are ours. A field of unknown meaning is named after its offset in the message.
struct TPolicyEvent {
	TLinAddr iVtable;
	TInt iType;
	TInt iId;
};

class MPolicyObserver {
public:
	virtual void PolicyEvent(const TPolicyEvent& aEvent) = 0;
	virtual void PolicyRequest(TInt aAction, TInt aId) = 0;
};

struct TPolicyClient {
	TUint32 iWords[12];
};

extern "C" {
IMPORT_C void AudioPolicyConstruct(TPolicyClient* aClient);
IMPORT_C TInt AudioPolicyConnect(TPolicyClient* aClient, MPolicyObserver* aObserver);
IMPORT_C void AudioPolicyClose(TPolicyClient* aClient);
IMPORT_C TInt AudioPolicyRequest(TPolicyClient* aClient, TProcessId aProcess, TInt, TInt, const RArray<TUid>& aTypes);
IMPORT_C TPolicyEvent* AudioPolicyMessage(TPolicyClient* aClient);
IMPORT_C void AudioPolicySend(TPolicyClient* aClient, TPolicyEvent* aMessage);
IMPORT_C TInt AudioPolicyReply(TPolicyClient* aClient, TInt aResult);

IMPORT_C void AudioPolicySetPriority(TPolicyEvent* aMessage, TInt aPriority);
IMPORT_C void AudioPolicySetPreference(TPolicyEvent* aMessage, TInt aPreference);
IMPORT_C void AudioPolicySetDevice(TPolicyEvent* aMessage, TInt aUid);
IMPORT_C void AudioPolicySetVolume(TPolicyEvent* aMessage, TInt aVolume);
IMPORT_C void AudioPolicySetPlayBalance(TPolicyEvent* aMessage, TInt aLeft, TInt aRight);
IMPORT_C void AudioPolicySetRecordBalance(TPolicyEvent* aMessage, TInt aLeft, TInt aRight);
IMPORT_C void AudioPolicySetWord74(TPolicyEvent* aMessage, TInt aValue);
IMPORT_C void AudioPolicySetByte7D(TPolicyEvent* aMessage, TInt aValue);
IMPORT_C void AudioPolicySetWord94(TPolicyEvent* aMessage, TInt aValue);
IMPORT_C void AudioPolicySetWord98(TPolicyEvent* aMessage, TInt aValue);
}

#endif
