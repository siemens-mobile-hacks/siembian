#include <kernel/kern_priv.h>
#include <assp.h>
#include <pmb8876.h>
#include <pmb8876_clock_client.h>
#include <pmb8876_dsp.h>
#include <pmb8876_dsp_rom.h>
#ifdef DSP_JTAB_MODULES
#include "dsp_module.h"
#endif

enum TDspBootCommand { EPload, EDload, EBranch };
const TInt KSharedWords = 0x600;
const TUint16 KReadData = 33;
const TInt KResult = 0x200;
const TInt KPipe = 5;
const TUint16 KPipeResultAddress = KDspSharedBase + KPipe + 2;
const TUint KWaitUs = 2000;
static volatile TUint16* const TheDspShared = reinterpret_cast<volatile TUint16*>(DSP_RAM_BASE);
static DMutex* TheDspLock;
static RPmb8876Clock TheDspClock;
static TBool TheDspReady;
static TPmb8876DspVersion TheDspVersion;
static const TPmb8876DspProgram* ThePrograms;
static TInt TheProgramCount;

static void Interrupt1(TAny* aPtr) {
	SCU_DSP_SRC(1) = MOD_SRC_CLRR | MOD_SRC_SRE;
	static_cast<TDfc*>(aPtr)->Add();
}

static void Interrupt3(TAny* aPtr) {
	SCU_DSP_SRC(3) = MOD_SRC_CLRR | MOD_SRC_SRE;
	static_cast<TDfc*>(aPtr)->Add();
}

static TInt BindInterrupt(TInt aSource, TInt aIrq, TIsr aHandler, TDfc* aDispatch) {
	TInt r = Interrupt::Bind(aIrq, aHandler, aDispatch);
	if (r != KErrNone)
		return r;
	SCU_DSP_SRC(aSource) = MOD_SRC_CLRR | MOD_SRC_SRE;
	r = Interrupt::Enable(aIrq);
	if (r != KErrNone) {
		SCU_DSP_SRC(aSource) = MOD_SRC_CLRR;
		Interrupt::Unbind(aIrq);
	}
	return r;
}

static TInt BindInterrupts(TDfcFn aInterrupt) {
	TDfc* dispatch = new TDfc(aInterrupt, NULL);
	if (!dispatch)
		return KErrNoMemory;
	TInt r = BindInterrupt(1, VIC_SCU_DSP1_IRQ, Interrupt1, dispatch);
	if (r == KErrNone) {
		r = BindInterrupt(3, VIC_SCU_DSP3_IRQ, Interrupt3, dispatch);
		if (r == KErrNone)
			return r;
		SCU_DSP_SRC(1) = MOD_SRC_CLRR;
		Interrupt::Unbind(VIC_SCU_DSP1_IRQ);
		dispatch->Cancel();
	}
	delete dispatch;
	return r;
}

// The DSP raises no interrupt for this: the phone firmware polls the flag too (EL71 v45 a0a74774)
static TInt Submit(TUint aFlag = 1) {
	DSP_COM_SET = aFlag;
	SCU_DSP_INT = aFlag;
	SCU_DSP_INT = 0;
	for (TUint i = 0; i < KWaitUs; ++i) {
		if (!(DSP_COM_STATUS & aFlag))
			return KErrNone;
		Kern::NanoWait(1000);
	}
	return KErrTimedOut;
}

static TInt Transfer(const TPtrC8& aRom, TBool aSubmit) {
	TInt pos = 0;
	while (aRom.Length() - pos >= 4) {
		const TUint8* record = aRom.Ptr() + pos;
		TUint command = record[0] | (record[1] << 8);
		TUint address = record[2] | (record[3] << 8);
		pos += 4;
		TUint words = 0;
		if (command == EBranch) {
			if (pos != aRom.Length())
				return KErrCorrupt;
		} else {
			if (command > EDload || aRom.Length() - pos < 2)
				return KErrCorrupt;
			words = record[4] | (record[5] << 8);
			pos += 2;
			if (words > KSharedWords - 5 || words > TUint(aRom.Length() - pos) / 2 || address + words > 0x10000)
				return KErrCorrupt;
			pos += words * 2;
		}
		if (aSubmit) {
			TheDspShared[2] = command;
			TheDspShared[3] = address;
			if (command != EBranch) {
				TheDspShared[4] = words;
				for (TUint i = 0; i < words; ++i)
					TheDspShared[5 + i] = record[6 + i * 2] | (record[7 + i * 2] << 8);
			}
			TInt r = Submit();
			if (r != KErrNone) {
				Kern::Printf("DSP boot command %u at %04x: %d", command, address, r);
				return r;
			}
		}
		if (command == EBranch)
			return KErrNone;
	}
	return KErrCorrupt;
}

TInt Pmb8876Dsp::Command(TInt aPipe, TUint16 aCommand, const TUint16* aParams, TInt aWords) {
	const TInt KPipeWords = 0x1c;
	const TUint16 KConfJTab = 43;
	if (aPipe < 0 || aPipe > 2 || aWords < 0 || aWords >= KPipeWords)
		return KErrArgument;
	if (!TheDspLock)
		return KErrNotReady;
	NKern::ThreadEnterCS();
	Kern::MutexWait(*TheDspLock);
	TInt r = KErrNotReady;
	if (TheDspReady) {
		volatile TUint16* pipe = TheDspShared + KPipe + aPipe * KPipeWords;
		pipe[0] = aCommand;
		for (TInt i = 0; i < aWords; ++i)
			pipe[i + 1] = aParams[i];
		r = Submit(1 << aPipe);
		if (r == KErrTimedOut)
			TheDspReady = EFalse;
		if (r == KErrNone && aCommand != KConfJTab && pipe[0] != TUint16(-aCommand))
			r = KErrGeneral;
	}
	Kern::MutexSignal(*TheDspLock);
	NKern::ThreadLeaveCS();
	if (r != KErrNone)
		Kern::Printf("DSP pipe %d command %d failed %d", aPipe, aCommand, r);
	return r;
}

static TInt ReadWords(TUint16 aAddress, TUint16* aResult, TInt aWords) {
	if (aAddress == KPipeResultAddress)
		TheDspShared[KResult] = 0;
	TheDspShared[KPipe] = KReadData;
	TheDspShared[KPipe + 1] = aAddress;
	TheDspShared[KPipe + 2] = KResult;
	TheDspShared[KPipe + 3] = aWords;
	TInt r = Submit();
	if (r != KErrNone)
		return r;
	if (TheDspShared[KPipe] != TUint16(-KReadData))
		return KErrGeneral;
	for (TInt i = 0; i < aWords; ++i)
		aResult[i] = TheDspShared[KResult + i];
	return KErrNone;
}

#ifdef DSP_JTAB_MODULES
namespace {
enum TModuleCommand { EWriteData = 32, EWriteProgram = 34, EReadProgram = 35 };

TInt TransferModule(TModuleCommand aCommand, TUint16 aSource, TUint16 aDestination, TInt aWords) {
	TheDspShared[KPipe] = aCommand;
	TheDspShared[KPipe + 1] = aSource;
	TheDspShared[KPipe + 2] = aDestination;
	TheDspShared[KPipe + 3] = aWords;
	TInt r = Submit();
	if (r != KErrNone)
		return r;
	return TheDspShared[KPipe] == TUint16(-aCommand) ? KErrNone : KErrGeneral;
}

TInt UpdateModule(const TDspJTabModule& aModule, TBool aInstall) {
	if (!TheDspReady)
		return KErrNotReady;
	if (TheDspVersion.iMaskRom != 0x0801)
		return KErrNotSupported;

	TUint16 vector = KRomJobTable + aModule.iJob;
	TUint16 current;
	TInt r = ReadWords(vector, &current, 1);
	if (r != KErrNone)
		return r;
	if (current != (aInstall ? KRomUnusedJob : aModule.iEntry))
		return KErrInUse;

	volatile TUint16* buffer = TheDspShared + KResult;
	r = TransferModule(EReadProgram, aModule.iEntry, KResult, aModule.iWords);
	if (r != KErrNone)
		return r;
	TBool empty = ETrue;
	TBool matches = ETrue;
	for (TInt i = 0; i < aModule.iWords; ++i) {
		if (buffer[i])
			empty = EFalse;
		if (buffer[i] != aModule.iProgram[i])
			matches = EFalse;
	}
	if (!matches) {
		if (!aInstall || !empty)
			return KErrInUse;
		for (TInt i = 0; i < aModule.iWords; ++i)
			buffer[i] = aModule.iProgram[i];
		r = TransferModule(EWriteProgram, KResult, aModule.iEntry, aModule.iWords);
		if (r != KErrNone)
			return r;
		for (TInt i = 0; i < aModule.iWords; ++i)
			buffer[i] = 0;
		r = TransferModule(EReadProgram, aModule.iEntry, KResult, aModule.iWords);
		if (r != KErrNone)
			return r;
		for (TInt i = 0; i < aModule.iWords; ++i)
			if (buffer[i] != aModule.iProgram[i])
				return KErrCorrupt;
	}

	TUint16 entry = aInstall ? aModule.iEntry : KRomUnusedJob;
	buffer[0] = entry;
	r = TransferModule(EWriteData, KResult, vector, 1);
	if (r != KErrNone)
		return r;
	r = ReadWords(vector, &current, 1);
	if (r != KErrNone)
		return r;
	return current == entry ? KErrNone : KErrCorrupt;
}
}

TInt TDspJTabModule::WriteData(TUint16 aAddress, const TUint16* aData, TInt aWords) const {
	if (!aData || aWords <= 0 || aWords > KSharedWords - KResult || aAddress + aWords > 0x10000)
		return KErrArgument;
	if (!TheDspLock)
		return KErrNotReady;
	NKern::ThreadEnterCS();
	Kern::MutexWait(*TheDspLock);
	TInt r = KErrNotReady;
	if (TheDspReady) {
		for (TInt i = 0; i < aWords; ++i)
			TheDspShared[KResult + i] = aData[i];
		r = TransferModule(EWriteData, KResult, aAddress, aWords);
		if (r == KErrTimedOut)
			TheDspReady = EFalse;
	}
	Kern::MutexSignal(*TheDspLock);
	NKern::ThreadLeaveCS();
	return r;
}

TInt TDspJTabModule::SetInstalled(TBool aInstall) const {
	if (iJob >= KRomJobCount || !iProgram || iWords <= 0 || iWords > KSharedWords - KResult)
		return KErrArgument;
	if (iEntry < KRomFreeStart || iEntry + iWords > KRomFreeEnd)
		return KErrArgument;
	if (!TheDspLock)
		return KErrNotReady;
	NKern::ThreadEnterCS();
	Kern::MutexWait(*TheDspLock);
	TInt r = UpdateModule(*this, aInstall);
	if (r == KErrTimedOut)
		TheDspReady = EFalse;
	Kern::MutexSignal(*TheDspLock);
	NKern::ThreadLeaveCS();
	return r;
}
#endif

TInt Pmb8876Dsp::GetVersion(TPmb8876DspVersion& aVersion) {
	if (!TheDspVersion.iMaskRom)
		return KErrNotReady;
	aVersion = TheDspVersion;
	return KErrNone;
}

TInt Pmb8876Dsp::ReadData(TUint16 aAddress, TUint16* aResult, TInt aWords) {
	if (!aResult || aWords <= 0)
		return KErrArgument;
	if (aWords > KSharedWords - KResult || aAddress + aWords > 0x10000)
		return KErrArgument;
	if (!TheDspLock)
		return KErrNotReady;
	NKern::ThreadEnterCS();
	Kern::MutexWait(*TheDspLock);
	TInt r = TheDspReady ? ReadWords(aAddress, aResult, aWords) : KErrNotReady;
	if (r == KErrTimedOut)
		TheDspReady = EFalse;
	Kern::MutexSignal(*TheDspLock);
	NKern::ThreadLeaveCS();
	return r;
}

TInt Pmb8876Dsp::CheckRuntime() {
	TUint16 word;
	TInt r = ReadData(KPipeResultAddress, &word, 1);
	if (r != KErrNone)
		return r;
	return word == KResult ? KErrNone : KErrCorrupt;
}

static TPtrC8 FindProgram(TUint16 aMaskRom) {
	for (TInt i = 0; i < TheProgramCount; ++i) {
		if (ThePrograms[i].iMaskRom == aMaskRom)
			return TPtrC8(ThePrograms[i].iCode, ThePrograms[i].iBytes);
	}
	return TPtrC8();
}

static TInt BootDsp() {
	DSP_CLC = 1 << MOD_CLC_RMC_SHIFT;
	DSP_COM_CLEAR = 0xffff;
	SCU_DSP_INT = 0;
	TheDspShared[0] = 0;
	TheDspShared[1] = 0;
	SCU_RST_REQ = SCU_RST_REQ_DSP;
	SCU_RST_REQ = 0;
	for (TUint i = 0; i < KWaitUs && (!TheDspShared[0] || (DSP_COM_STATUS & 1)); ++i)
		Kern::NanoWait(1000);
	TUint16 mask = TheDspShared[0];
	if (!mask || (DSP_COM_STATUS & 1))
		return KErrTimedOut;
	TUint16 subsystem = TheDspShared[1];
	TPtrC8 rom = FindProgram(mask);
	if (!rom.Length())
		return KErrNotSupported;
	TInt r = Transfer(rom, EFalse);
	if (r != KErrNone)
		return r;
	for (TInt i = 0; i < KSharedWords; ++i)
		TheDspShared[i] = 0;
	DSP_COM_CLEAR = 0xffff;
	r = Transfer(rom, ETrue);
	if (r != KErrNone)
		return r;

	for (TUint i = 0; i < KWaitUs && (CGU_STAT & CGU_STAT_DSP_CLK); ++i)
		Kern::NanoWait(1000);
	if (CGU_STAT & CGU_STAT_DSP_CLK)
		return KErrTimedOut;
	TUint16 probe[5];
	r = ReadWords(0xe000, probe, 5);
	if (r != KErrNone)
		return r;

	TUint16 word;
	r = ReadWords(KPipeResultAddress, &word, 1);
	if (r != KErrNone)
		return r;
	if (word != KResult)
		return KErrCorrupt;
	if (!TheDspVersion.iMaskRom) {
		TheDspVersion.iSubsystem = subsystem;
		TheDspVersion.iMaskRom = mask;
	}
	Kern::Printf("DSP mask %04x, User ROM %d bytes, READ_DSP %d", mask, rom.Length(), r);
	Kern::Printf("DSP version: mask ROM %04x, subsystem %04x", mask, subsystem);
	return KErrNone;
}

TInt Pmb8876Dsp::Restart() {
	if (!TheDspLock)
		return KErrNotReady;
	NKern::ThreadEnterCS();
	Kern::MutexWait(*TheDspLock);
	TInt r = BootDsp();
	TheDspReady = r == KErrNone;
	Kern::MutexSignal(*TheDspLock);
	NKern::ThreadLeaveCS();
	return r;
}

TInt Pmb8876Dsp::Start(const TPmb8876DspProgram* aPrograms, TInt aCount, TDfcFn aInterrupt) {
	_LIT(KLockName, "PMB8876 DSP");
	TInt r = Kern::MutexCreate(TheDspLock, KLockName, KMutexOrdGeneral0);
	if (r != KErrNone)
		return r;
	ThePrograms = aPrograms;
	TheProgramCount = aCount;
	r = TheDspClock.Open(EClkDsp);
	if (r == KErrNone)
		r = TheDspClock.Enable();
	if (r == KErrNone)
		r = Restart();
	if (r == KErrNone)
		r = BindInterrupts(aInterrupt);
	if (r != KErrNone) {
		TheDspReady = EFalse;
		TheDspClock.Close();
		TheDspLock->Close(NULL);
		TheDspLock = NULL;
	}
	return r;
}
