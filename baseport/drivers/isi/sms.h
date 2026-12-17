#ifndef __ISI_SMS_H__
#define __ISI_SMS_H__

#include "isi.h"
#include "sat.h"

const TUint8 KResourceSms = 0x02;
TBool SmsOwnsToolkitRoute(TUint aSession);
void SimToolkitRouteReleased();
TBool SmsAccessAllowed(TUint8 aMessage);

class DSmsServer : public MIsiServer {
public:
	explicit DSmsServer(TSimCard& aCard) : iToolkit(aCard), iCard(aCard) {}
	virtual void HandleRequest(const TIsiFrame& aRequest);
	virtual void SessionClosed(TUint aSession);
	DSimToolkit iToolkit;
private:
	TSimCard& iCard;
};

#endif
