#include "h4.h"

CH4Timeout::CH4Timeout(MH4Observer& aHci) : CTimer(EPriorityStandard), iHci(aHci) {
}

void CH4Timeout::ConstructL() {
	CTimer::ConstructL();
	CActiveScheduler::Add(this);
}

void CH4Timeout::RunL() {
	iHci.TransportFailed(KErrTimedOut);
}

void RH4Uart::OpenL(TInt aUnit, TBps aRate) {
	TInt r = User::LoadPhysicalDevice(_L("euart"));
	if (r != KErrAlreadyExists)
		User::LeaveIfError(r);
	r = User::LoadLogicalDevice(_L("ecomm"));
	if (r != KErrAlreadyExists)
		User::LeaveIfError(r);
	User::LeaveIfError(Open(aUnit));
	ConfigureL(aRate);
}

void RH4Uart::ConfigureL(TBps aRate) {
	TCommConfig config;
	Config(config);
	config().iRate = aRate;
	config().iHandshake = KConfigObeyCTS;
	User::LeaveIfError(SetConfig(config));
}

CReader::CReader(MH4Observer& aHci, RBusDevComm& aPort, MHciObserver& aObserver) :
	CActive(EPriorityStandard), iHci(aHci), iPort(aPort), iObserver(aObserver) {
	CActiveScheduler::Add(this);
}

CReader::~CReader() {
	Cancel();
}

void CReader::Start() {
	iDecoder.Reset();
	Read();
}

void CReader::Read() {
	iPort.ReadOneOrMore(iStatus, iBytes);
	SetActive();
}

void CReader::DoCancel() {
	iPort.ReadCancel();
}

void CReader::RunL() {
	User::LeaveIfError(iStatus.Int());
	if (!iBytes.Length())
		User::Leave(KErrCorrupt);
	iDecoder.ReceiveL(iBytes, iObserver);
	if (iPort.Handle() && !IsActive())
		Read();
}

TInt CReader::RunError(TInt aError) {
	iHci.TransportFailed(aError);
	return KErrNone;
}

CWriter::CWriter(MH4Observer& aHci, RBusDevComm& aPort) :
	CActive(EPriorityStandard), iHci(aHci), iPort(aPort), iTimeout(aHci) {
}

void CWriter::ConstructL() {
	iTimeout.ConstructL();
	CActiveScheduler::Add(this);
}

CWriter::~CWriter() {
	Stop();
	iQueue.Close();
}

void CWriter::Stop() {
	iTimeout.Cancel();
	Cancel();
	iQueue.ResetAndDestroy();
}

TInt CWriter::Send(const TDesC8& aPacket) {
	if (!iHci.IsPowered())
		return KErrNotReady;
	if (iQueue.Count() >= KH4QueueCapacity)
		return KErrOverflow;
	HBufC8* packet = aPacket.Alloc();
	if (!packet)
		return KErrNoMemory;
	TInt r = iQueue.Append(packet);
	if (r != KErrNone) {
		delete packet;
		return r;
	}
	if (!IsActive())
		Start();
	return KErrNone;
}

void CWriter::Start() {
	iTimeout.After(KH4TimeoutUs);
	iPort.Write(iStatus, *iQueue[0]);
	SetActive();
}

void CWriter::DoCancel() {
	iPort.WriteCancel();
}

void CWriter::RunL() {
	iTimeout.Cancel();
	delete iQueue[0];
	iQueue.Remove(0);
	if (iStatus != KErrNone) {
		iHci.TransportFailed(iStatus.Int());
		return;
	}
	if (iQueue.Count())
		Start();
}
