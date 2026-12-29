#include <accessory.h>
#include <battery.h>
#include "isi.h"

// Energy management (resource 0x17) as the donor uses it (NokiaTSY and SAEmService): requests carry a mask
// in data byte 0, each set bit selects one 4-byte sub-block {id, length 4, value, value}; the response is the request
// id + 1 with status 01, the sub-block count and the sub-blocks; a zero mask or a bit beyond the request's list
// fails with 02. Indication 0x21 reports changes by a big-endian mask; NokiaTSY reads the power source again after
// KChangePowerSource. The phone shows 7 bars. The battery is never charged, so the charging status stays
// "not connected" even with a charger.
const TUint8 KResourceEnergy = 0x17;
const TInt KSubBlockSize = 4;
const TInt KMaxSubBlocks = 5;
const TInt KBars = 7;

enum TEnergyMessage {
	EEnergyPowerReq = 0x00,
	EEnergyChargingReq = 0x08,
	EEnergyBatteryReq = 0x0A,
	EEnergyChangeInd = 0x21
};

enum TEnergyStatus {
	EEnergyOk = 0x01,
	EEnergyFail = 0x02
};

enum TEnergySubBlock {
	ESubBlockPowerSource = 0x00,
	ESubBlockChargingStatus = 0x13,
	ESubBlockBatteryStatus = 0x15,
	ESubBlockBars = 0x16,
	ESubBlockUnknown25 = 0x25
};

enum TPowerSource {
	EPowerSourceBattery = 0,
	EPowerSourceExternal = 1
};

enum TChargingStatus {
	EChargingNotConnected = 1
};

enum TBatteryStatus {
	EBatteryOk = 1,
	EBatteryLow = 2
};

const TUint16 KChangePowerSource = 0x0001;
const TUint16 KChangeBattery = 0x0008;
const TInt KChangeIndHeaderSize = 6;

static const TUint8 KPowerSubBlocks[] = { 0x00, 0x01, 0x02, 0x03 };
static const TUint8 KChargingSubBlocks[] = { 0x13, 0x14 };
static const TUint8 KBatterySubBlocks[] = { 0x15, 0x16, 0x17, 0x18, 0x25 };

class DEnergyServer : public DBase, public MIsiServer {
public:
	DEnergyServer();
	TInt Start();
	virtual void HandleRequest(const TIsiFrame& aRequest);
private:
	static void BatteryChanged(TAny* aServer);
	static void AccessoryChanged(TAny* aServer);
	void Respond(const TIsiFrame& aRequest, const TUint8* aSubBlocks, TInt aCount);
private:
	TDfc iChangeDfc;
	TDfc iAccessoryDfc;
	TBool iChargerPresent;
	TUint8 iBars;
	TUint8 iBatteryStatus;
};

static TUint8 BatteryStatus(const TBatteryInfo& aBattery) {
	return aBattery.iLow ? EBatteryLow : EBatteryOk;
}

static TUint8 Bars(const TBatteryInfo& aBattery) {
	return Max(1, (aBattery.iCapacity * KBars + 99) / 100);
}

static void AppendSubBlock(TDes8& aData, TUint8 aId, const TBatteryInfo& aBattery) {
	TUint8 first = 0;
	TUint8 second = 0;
	switch (aId) {
		case ESubBlockPowerSource:
			first = AccessoryPort::State().iChargerPresent ? EPowerSourceExternal : EPowerSourceBattery;
			break;
		case ESubBlockChargingStatus:
			first = EChargingNotConnected;
			break;
		case ESubBlockBatteryStatus:
			first = BatteryStatus(aBattery);
			break;
		case ESubBlockBars:
			first = KBars;
			second = Bars(aBattery);
			break;
		case ESubBlockUnknown25:
			first = 0xFF;
			second = 0xFF;
			break;
	}
	aData.Append(aId);
	aData.Append(KSubBlockSize);
	aData.Append(first);
	aData.Append(second);
}

DEnergyServer::DEnergyServer()
	: iChangeDfc(BatteryChanged, this, Kern::DfcQue0(), 1),
	iAccessoryDfc(AccessoryChanged, this, Kern::DfcQue0(), 1) {
}

TInt DEnergyServer::Start() {
	TBatteryInfo battery;
	Battery::GetState(battery);
	iBars = Bars(battery);
	iBatteryStatus = BatteryStatus(battery);
	TInt r = AccessoryPort::Subscribe(iAccessoryDfc);
	if (r != KErrNone)
		return r;
	IsiRouter::Register(KResourceEnergy, this);
	Battery::NotifyChange(&iChangeDfc);
	return KErrNone;
}

void DEnergyServer::Respond(const TIsiFrame& aRequest, const TUint8* aSubBlocks, TInt aCount) {
	TUint8 mask = aRequest.iData[EIsiData];
	TUint8 reply = aRequest.iData[EIsiMessage] + 1;
	TBuf8<2 + KMaxSubBlocks * KSubBlockSize> data;
	if (mask == 0 || (mask >> aCount) != 0) {
		data.Append(EEnergyFail);
		data.Append(0);
		IsiRouter::Reply(aRequest, reply, data);
		return;
	}

	TBatteryInfo battery;
	Battery::GetState(battery);
	data.Append(EEnergyOk);
	data.Append(0);
	for (TInt bit = 0; bit < aCount; ++bit) {
		if (mask & (1 << bit)) {
			AppendSubBlock(data, aSubBlocks[bit], battery);
			++data[1];
		}
	}
	IsiRouter::Reply(aRequest, reply, data);
}

void DEnergyServer::HandleRequest(const TIsiFrame& aRequest) {
	switch (aRequest.iData[EIsiMessage]) {
		case EEnergyPowerReq:
			Respond(aRequest, KPowerSubBlocks, sizeof(KPowerSubBlocks));
			break;
		case EEnergyChargingReq:
			Respond(aRequest, KChargingSubBlocks, sizeof(KChargingSubBlocks));
			break;
		case EEnergyBatteryReq:
			Respond(aRequest, KBatterySubBlocks, sizeof(KBatterySubBlocks));
			break;
		default:
			IsiRouter::NotIdentified(aRequest);
			break;
	}
}

// Indication 0x21 starts with the mask, three zero bytes and the count of the sub-blocks
static void AppendChangeHeader(TDes8& aData, TUint16 aChange, TInt aSubBlocks) {
	aData.Append(aChange >> 8);
	aData.Append(aChange & 0xFF);
	for (TInt i = 0; i < 3; ++i)
		aData.Append(0);
	aData.Append(aSubBlocks);
}

void DEnergyServer::BatteryChanged(TAny* aServer) {
	DEnergyServer& server = *static_cast<DEnergyServer*>(aServer);
	TBatteryInfo battery;
	Battery::GetState(battery);
	if (Bars(battery) == server.iBars && BatteryStatus(battery) == server.iBatteryStatus)
		return;
	server.iBars = Bars(battery);
	server.iBatteryStatus = BatteryStatus(battery);

	TBuf8<KChangeIndHeaderSize + 2 * KSubBlockSize> data;
	AppendChangeHeader(data, KChangeBattery, 2);
	AppendSubBlock(data, ESubBlockBars, battery);
	AppendSubBlock(data, ESubBlockBatteryStatus, battery);
	IsiRouter::Indicate(KResourceEnergy, EEnergyChangeInd, data);
}

void DEnergyServer::AccessoryChanged(TAny* aServer) {
	DEnergyServer& server = *static_cast<DEnergyServer*>(aServer);
	TBool chargerPresent = AccessoryPort::State().iChargerPresent;
	if (chargerPresent == server.iChargerPresent)
		return;
	server.iChargerPresent = chargerPresent;

	TBuf8<KChangeIndHeaderSize> data;
	AppendChangeHeader(data, KChangePowerSource, 0);
	IsiRouter::Indicate(KResourceEnergy, EEnergyChangeInd, data);
}

TInt EnergyStart() {
	DEnergyServer* server = new DEnergyServer;
	if (server == NULL)
		return KErrNoMemory;
	TInt r = server->Start();
	if (r != KErrNone)
		delete server;
	return r;
}
