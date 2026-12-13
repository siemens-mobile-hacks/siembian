#ifndef SIMBA_HCI_H
#define SIMBA_HCI_H

#include "h4.h"
#include "startup.h"

_LIT(KServerName, "HCIServer");

enum TPowerState { EControllerOn, EControllerOff };
enum THciChannels { ECommandChannel = 1, EAclChannel = 2, EScoChannel = 4 };

class MHciFactory : public CBase {
public:
	virtual TVersion Version() const = 0;
	virtual CCommands* NewHciL(MHciObserver& aObserver, TAny* aConfig) = 0;
	virtual CCommand* NewCommandL(TUint aOpcode) = 0;
	virtual CDataFrame* NewAclL(TInt aSize) = 0;
	virtual CDataFrame* NewScoL(TInt aSize) = 0;
};

enum TPowerRequest {
	ESetPower,
	EGetPower,
	ENotifyPower,
	ECancelNotify,
	ERestart
};

class RHciPower : public RSessionBase {
public:
	using RSessionBase::SendReceive;

	TInt Connect() {
		return CreateSession(KServerName, TVersion(1, 0, 1), -1);
	}
};

class CPowerServer : public CServer2 {
public:
	CPowerServer(CHci& aHci);
	void Notify(TPowerState aState);
	CHci& iHci;

private:
	CSession2* NewSessionL(const TVersion&, const RMessage2&) const;
};

class CHci : public CCommands, public MH4Observer {
public:
	CHci(MHciObserver& aObserver);
	~CHci();
	void ConstructL();
	TInt Send(CCommand& aCommand);
	TInt SendAcl(const CDataFrame& aFrame);
	TInt SendSco(const CDataFrame& aFrame);
	TBool IsPowered() const;
	void SetPower(const RMessage2& aMessage, TBool aOn, TBool aRestart);
	void ControllerReady();
	void TransportFailed(TInt aError);

private:
	TInt Stop(TInt aError, TBool aNotify);
	MHciObserver& iObserver;
	RH4Uart iPort;
	CControllerStartup iSetup;
	CWriter iWriter;
	CReader iReader;
	CPowerServer iServer;
	RMessage2 iStartup;
	TBool iPowered;
};

#endif
