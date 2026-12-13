#ifndef SIMBA_HCI_STARTUP_H
#define SIMBA_HCI_STARTUP_H

#include <e32base.h>
#include "h4.h"
#include "wire.h"
#include "brf6150.h"
#include <btpower.h>

class CHci;

class CControllerStartup : public CActive {
public:
	CControllerStartup(CHci& aHci, RH4Uart& aPort);
	~CControllerStartup();
	void ConstructL();
	void StartL();
	TInt Stop();

private:
	enum TOperation { EHoldReset, EWrite, EReadHeader, EReadEvent };
	void SendCommand();
	void NextCommandL();
	void RunL();
	TInt RunError(TInt aError);
	void DoCancel();

	CHci& iHci;
	RH4Uart& iPort;
	CH4Timeout iTimeout;
	RBtPower iPower;
	RTimer iResetTimer;
	TOperation iOperation;
	TBrf6150 iController;
	TPtrC8 iCommand;
	TPckgBuf<TH4EventHeader> iHeader;
	TBuf8<255> iEvent;
};

#endif
