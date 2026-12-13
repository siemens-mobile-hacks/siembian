#include "hci.h"

const TInt KResetHoldUs = 10000;

CControllerStartup::CControllerStartup(CHci& aHci, RH4Uart& aPort) :
	CActive(EPriorityStandard), iHci(aHci), iPort(aPort), iTimeout(aHci) {
}

CControllerStartup::~CControllerStartup() {
	Stop();
	iResetTimer.Close();
}

void CControllerStartup::ConstructL() {
	User::LeaveIfError(iResetTimer.CreateLocal());
	iTimeout.ConstructL();
	CActiveScheduler::Add(this);
}

void CControllerStartup::StartL() {
	User::LeaveIfError(iPower.Open());
	iCommand.Set(iController.Start());
	iPort.OpenL(iPower.UartUnitL(), iController.iRate);
	iPower.PowerOnInResetL();
	iOperation = EHoldReset;
	iResetTimer.After(iStatus, KResetHoldUs);
	SetActive();
}

TInt CControllerStartup::Stop() {
	iTimeout.Cancel();
	Cancel();
	TInt r = KErrNone;
	if (iPower.Handle()) {
		r = iPower.PowerOff();
		iPower.Close();
	}
	iPort.Close();
	return r;
}

void CControllerStartup::DoCancel() {
	if (iOperation == EHoldReset) {
		iResetTimer.Cancel();
	} else if (iOperation == EWrite) {
		iPort.WriteCancel();
	} else {
		iPort.ReadCancel();
	}
}

void CControllerStartup::SendCommand() {
	iOperation = EWrite;
	iTimeout.After(KH4TimeoutUs);
	iPort.Write(iStatus, iCommand);
	SetActive();
}

void CControllerStartup::RunL() {
	User::LeaveIfError(iStatus.Int());
	switch (iOperation) {
		case EHoldReset:
			iPower.ReleaseResetL();
			SendCommand();
			break;
		case EWrite:
			iOperation = EReadHeader;
			iPort.Read(iStatus, iHeader, iHeader.MaxLength());
			SetActive();
			break;
		case EReadHeader:
			if (iHeader.Length() != sizeof(TH4EventHeader))
				User::Leave(KErrCorrupt);
			if (iHeader().iType != EEvent || iHeader().iEvent.iCode != EEvCommandComplete)
				User::Leave(KErrCorrupt);
			if (iHeader().iEvent.iLength < sizeof(TCommandComplete))
				User::Leave(KErrCorrupt);
			iOperation = EReadEvent;
			iPort.Read(iStatus, iEvent, iHeader().iEvent.iLength);
			SetActive();
			break;
		case EReadEvent:
			iTimeout.Cancel();
			NextCommandL();
			break;
	}
}

void CControllerStartup::NextCommandL() {
	if (iEvent.Length() != iHeader().iEvent.iLength)
		User::Leave(KErrCorrupt);
	const TCommandComplete& reply = *reinterpret_cast<const TCommandComplete*>(iEvent.Ptr());
	const TCommandHeader& command = *reinterpret_cast<const TCommandHeader*>(iCommand.Ptr());
	if (reply.iOpcode != command.iOpcode)
		User::Leave(KErrCorrupt);
	if (reply.iStatus)
		User::Leave(KErrGeneral);

	TBps previous = iController.iRate;
	iCommand.Set(iController.NextCommandL(reply.iOpcode, iEvent.Mid(sizeof(reply))));
	if (!iCommand.Length()) {
		iHci.ControllerReady();
		return;
	}
	if (iController.iRate != previous)
		iPort.ConfigureL(iController.iRate);
	SendCommand();
}

TInt CControllerStartup::RunError(TInt aError) {
	iHci.TransportFailed(aError);
	return KErrNone;
}
