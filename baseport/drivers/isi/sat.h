#ifndef __ISI_SAT_H__
#define __ISI_SAT_H__

#include "isi.h"
#include "simcard.h"

const TUint8 KResourceSat = 0x5A;

class DSimToolkit : public MIsiServer {
public:
	explicit DSimToolkit(TSimCard& aCard) : iCard(aCard) {}
	TBool AwaitingReset() const;
	void FinishReset(TBool aAcknowledge);
	void Resume();
	void Start(const TIsiFrame& aRequest);
	TBool MatchesRefresh(const TIsiFrame& aRequest) const;
	virtual void HandleRequest(const TIsiFrame& aRequest);
private:
	void DeliverCommand(const TIsiFrame& aRequest);
	TSimCard& iCard;
	TBool iStarted;
	TBool iResetPending;
	TIsiFrame iClient;
	TUint iOwner;
	TUint8 iTransaction;
	TBuf8<256> iCommand;
	TBuf8<256> iMenu;
};

#endif
