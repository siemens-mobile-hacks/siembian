#ifndef __SIMCARD_H__
#define __SIMCARD_H__

#include <pmb8876_sim.h>

enum TSimFile {
	EMasterFile = 0x3F00,
	EDedicatedGsm = 0x7F20,
	ELanguagePreference = 0x6F05,
	EImsi = 0x6F07,
	EServiceTable = 0x6F38,
	EServiceProvider = 0x6F46
};

class TSimCard {
public:
	TInt Open();
	void Close();
	TInt VerifyPin(const TDesC8& aPin);
	TBool iPinRequired;
	TUint8 iAttempts;
	TBuf8<9> iImsi;
	TBuf8<17> iSpn;
	TBuf8<32> iLanguages;
	TBuf8<32> iServices;
private:
	TInt SelectGsm();
	TInt Select(TUint16 aId, TDes8& aInfo);
	TInt ReadFile(TUint16 aId, TDes8& aData);
	TInt ReadFiles();
	DPmb8876Sim* iSim;
};

#endif
