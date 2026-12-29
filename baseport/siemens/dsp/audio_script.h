#ifndef __SIEMENS_AUDIO_SCRIPT_H__
#define __SIEMENS_AUDIO_SCRIPT_H__

#include <e32def.h>
#include <siemens_board.h>

enum TAudioOpcode {
	ENoCmd = 0,
	EASetAmpG = 0x11,
	EACtrlPPAm = 0x12,
	EASwitMux = 0x14,
	EASetAdcSR = 0x15,
	EASetDacSR = 0x16,
	EAConModeS = 0x17,
	EASetMuxI = 0x18,
	EAMonoCtrl = 0x19,
	EAStCtrl = 0x1a,
	EAAdcCtrl = 0x1b,
	EADacCtrl = 0x1c,
	EASetVolt = 0x1d,
	EAI2sRx = 0x1e,
	EDSetLevels = 0x21,
	EDConfAux = 0x22,
	EDSetVmPar = 0x23,
	EDConfVBSy = 0x24,
	EDConf2S = 0x25,
	EDSetVol = 0x28,
	EDSetScal = 0x29,
	EDSetMicM = 0x2a,
	EDConfJTab = 0x2b,
	EDConfLib = 0x2c,
	EDConfPcmA = 0x2d,
	EDUser14 = 0x2e,
	EDUser15 = 0x2f,
	EWaitMs = 0x30,
	EExtLsMic = 0x31,
	EAudioExit = 0x32,
	EJTabReset = 0x33,
	EJTabBank = 0x36,
	EAspQuery = 0x37,
	EDAfeVrx1 = 0x3a,
	ECallFunT = 0x3e,
	ECallSubC = 0x3f
};

struct TAudioCommand {
	TAudioOpcode iOpcode;
	TInt iCount;
	TUint16 iArgs[27];
};

TInt DspConfigureAudioJob(const TUint16* aArgs, TInt aWords);

class TAudioJobs {
public:
	void Record(TInt16 aCount, TUint16 aSelector);
	TInt UpdateSelector(TUint16 aJob) const;
private:
	TUint8 iSlots[8][32];
	TUint8 iGroupFlags[8];
};

struct TToneRoute {
	TUint16 iLevel;
	TUint16 iInput;
	TUint16 iRate;
	TInt Encode(TUint16 aSelector, TInt aFirst, TInt aSecond, TInt aThird, TUint16 (&aWords)[10]) const;
};

// How the sound path of a phone model differs from the others
enum TAudioTrait {
	// The volume of the earpiece is set in the samples, and the I2S pins stay free
	EEarpieceOnAfe = 1 << 0,
	EScriptSelectsAsp = 1 << 1,
	// The standalone tone route passes an upstream signal that must be muted
	EToneNeedsMutedInput = 1 << 2,
	EStereoOverlay = 1 << 3
};

// What a script is run for. A route may run only a part of its script or change its commands.
enum TScriptRoute {
	EWholeScript,
	EOpenLoudspeaker,
	EOpenReceiver,
	EOpenEarpiece,
	EOpenTone,
	EAddPcm,
	EAddVoice,
	EAddPcmToMidi,
	EAddMidi,
	ERestorePcm,
	ERestoreWired,
	EMoveSpeakerFilters
};

struct TScriptMatch {
	TUint iRoutes;
	TAudioOpcode iOpcode;
	TUint16 iJobMask;
	TUint16 iJob;
	TBool Matches(TScriptRoute aRoute, const TAudioCommand& aCommand) const;
};

enum TScriptAction { ESkip, ESetArgument, ESetJob, EMuteTone };

struct TScriptEdit {
	TScriptMatch iMatch;
	TScriptAction iAction;
	TInt iArgument;
	TUint16 iValue;
};

struct TAudioProfile {
	const TUint16* iScript;
	TInt iScriptWords;
	TUint iTraits;
	const TScriptEdit* iEdits;
	TInt iEditCount;
};

class TAudioScript {
public:
	enum TEntry { EOpen = 0x10, EClose = 0x11, EAdd = 0x12, ERemove = 0x13, ESetVolume = 0x14 };
	enum TSelector {
		ETestMode = 1, EAction = 2, EFormat = 3, EMMiOpt = 4, EWiredAcc = 5,
		EAsp = 7, EVolume = 9, ESMVoice = 10, ESampleChn = 15
	};
	static TInt FindProfile(TSiemensAudio aAudio, TInt aMaskRom, const TAudioProfile*& aProfile);
	TInt SelectAsp(const TAudioProfile& aProfile, TBool& aActive);
	TInt Start(TEntry aEntry, const TAudioProfile& aProfile, TScriptRoute aRoute = EWholeScript);
	TInt Start(TEntry aEntry, const TUint16* aScript, TInt aWords);
	TInt Next(TAudioCommand& aCommand);
	TUint8 iSelectors[16];
	TScriptRoute iRoute;
private:
	struct TFrame {
		TInt iPc;
		TInt iRemaining;
	};
	TInt Enter(TInt aPc);
	TInt Decode(TFrame& aFrame, TAudioCommand& aCommand);
	TBool IsUsed(const TAudioCommand& aCommand) const;
	void Edit(TAudioCommand& aCommand) const;
	static const TInt KMaxDepth = 32;
	TFrame iStack[KMaxDepth];
	const TAudioProfile* iProfile;
	const TUint16* iScript;
	TInt iScriptWords;
	TInt iDepth;
	TUint16 iIndices[8];
	TUint16 iBank;
	TUint16 iAspQuery;
	TUint16 iToneLevel;
};

#endif
