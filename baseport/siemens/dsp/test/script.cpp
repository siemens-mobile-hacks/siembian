#include <e32debug.h>
#include "../audio_script.h"

static void SelectSpeaker(TAudioScript& aScript) {
	aScript.iSelectors[TAudioScript::EFormat] = 10;
	aScript.iSelectors[TAudioScript::EMMiOpt] = 2;
	aScript.iSelectors[TAudioScript::EVolume] = 7;
	aScript.iSelectors[TAudioScript::ESMVoice] = 8;
	aScript.iSelectors[TAudioScript::ESampleChn] = 1;
}

static TInt CheckSpeaker(TAudioScript& aScript) {
	SelectSpeaker(aScript);
	TInt r = aScript.Start(TAudioScript::EOpen);
	if (r != KErrNone)
		return r;

	static const TUint16 KJobs[] = {
		0x6016, 0x6116, 0x6208, 0x6309, 0x6460, 0x6502, 0x6615, 0x6715, 0x6817, 0x6917,
		0x6a0a, 0x6b0b, 0x6c17, 0x6d17, 0x6e17, 0x6f17, 0x70d9, 0x71da, 0x72de, 0x73df,
		0x7486, 0x0000, 0x0107, 0x0203, 0x400c, 0x4104, 0x803f
	};
	const TInt KJobCount = sizeof(KJobs) / sizeof(TUint16);
	TAudioJobs installed = TAudioJobs();
	TInt jobs = 0;
	TBool pcm = EFalse;
	TBool gain = EFalse;
	TAudioCommand command;
	while ((r = aScript.Next(command)) == KErrNone) {
		const TUint16* args = command.iArgs;
		if (command.iOpcode == EDConfJTab) {
			if (jobs >= KJobCount || args[0] != command.iCount - 1 || args[1] != KJobs[jobs])
				return 1;
			installed.Record(TInt16(args[0]), args[1]);
			++jobs;
		} else if (command.iOpcode == EDConfPcmA) {
			pcm = command.iCount == 4 && args[0] == 640 && args[1] == 0xd6db && args[2] == 640 && args[3] == 0x400;
		} else if (command.iOpcode == EASetAmpG) {
			gain = command.iCount == 2 && args[0] == 4 && args[1] == 12;
		}
	}
	if (r != KErrEof || jobs != KJobCount || !pcm || !gain)
		return 2;

	if (installed.UpdateSelector(7) != 0x0107 || installed.UpdateSelector(0x6016) != 0x6096)
		return 20;
	installed.Record(-2, 0x6016);
	if (installed.UpdateSelector(0x6006) != 0x7406)
		return 21;
	installed.Record(1, 0x6021);
	if (installed.UpdateSelector(0x6016) != KErrNotReady || installed.UpdateSelector(7) != 0x0107)
		return 22;

	r = aScript.Start(TAudioScript::EClose);
	if (r != KErrNone)
		return r;
	TBool reset = EFalse;
	while ((r = aScript.Next(command)) == KErrNone) {
		if (command.iOpcode == EDConfJTab) {
			installed.Record(TInt16(command.iArgs[0]), command.iArgs[1]);
			reset = command.iCount == 2 && command.iArgs[0] == 1 && command.iArgs[1] == 1;
		}
	}
	return r == KErrEof && reset && installed.UpdateSelector(7) == KErrNotReady ? KErrNone : 3;
}

static TInt CheckE71Speaker(TAudioScript& aScript, TBool& aActive, TUint16 aControl) {
	SelectSpeaker(aScript);
	TInt r = aScript.SelectE71Asp(aActive);
	if (r != KErrNone)
		return r;
	r = aScript.Start(TAudioScript::EOpen, TAudioScript::EE71);
	if (r != KErrNone)
		return r;
	TAudioCommand command;
	TAudioJobs installed = TAudioJobs();
	TBool input = EFalse;
	TBool gain = EFalse;
	TBool compressor = EFalse;
	while ((r = aScript.Next(command)) == KErrNone) {
		const TUint16* args = command.iArgs;
		if (command.iOpcode == EDConfLib) {
			input = command.iCount == 14 && args[10] == 0;
		} else if (command.iOpcode == EDConfJTab) {
			installed.Record(TInt16(args[0]), args[1]);
			if (args[1] == 0x6ab9)
				compressor = command.iCount == 14 && args[2] == 0x0bfe && args[3] == aControl;
		} else if (command.iOpcode == EASetAmpG) {
			gain = command.iCount == 2 && args[0] == 4 && args[1] == 23;
		}
	}
	if (r != KErrEof || !input || !gain || !compressor)
		return 23;
	if (installed.UpdateSelector(0x6017) != 0x6697 || installed.UpdateSelector(0x6016) != KErrNotReady)
		return 24;
	return KErrNone;
}

static TInt CheckE71Asp(TAudioScript& aScript) {
	TBool active = EFalse;
	TInt r = CheckE71Speaker(aScript, active, 0x3001);
	if (r != KErrNone)
		return r;
	r = CheckE71Speaker(aScript, active, 0x3000);
	if (r != KErrNone)
		return r;

	memclr(aScript.iSelectors, sizeof(aScript.iSelectors));
	aScript.iSelectors[TAudioScript::EFormat] = 12;
	aScript.iSelectors[TAudioScript::EVolume] = 10;
	r = aScript.SelectE71Asp(active);
	if (r != KErrNone)
		return r;
	return CheckE71Speaker(aScript, active, 0x3001);
}

static TInt CheckVolume(TAudioScript& aScript) {
	static const TUint8 KSteps[] = { 0, 7, 15 };
	static const TUint8 KGains[] = { 57, 12, 2 };
	for (TInt i = 0; i < 3; ++i) {
		aScript.iSelectors[TAudioScript::EVolume] = KSteps[i];
		TInt r = aScript.Start(TAudioScript::ESetVolume);
		if (r != KErrNone)
			return r;
		TAudioCommand command;
		if (aScript.Next(command) != KErrNone || command.iOpcode != EDSetVol || command.iCount != 4 ||
				command.iArgs[0] != (i ? 0x4000 : 0) || command.iArgs[3] != KSteps[i] + 1)
			return 7;
		if (aScript.Next(command) != KErrNone || command.iOpcode != EASetAmpG || command.iCount != 2 ||
				command.iArgs[0] != 4 || command.iArgs[1] != KGains[i])
			return 8;
		if (aScript.Next(command) != KErrEof)
			return 9;
	}
	return KErrNone;
}

static TInt CheckReceiver(TAudioScript& aScript) {
	memclr(aScript.iSelectors, sizeof(aScript.iSelectors));
	aScript.iSelectors[TAudioScript::EFormat] = 10;
	aScript.iSelectors[TAudioScript::EVolume] = 14;
	TInt r = aScript.Start(TAudioScript::EOpen);
	if (r != KErrNone)
		return r;
	TAudioCommand command;
	TBool pcm = EFalse;
	while ((r = aScript.Next(command)) == KErrNone) {
		const TUint16* args = command.iArgs;
		if (command.iOpcode == EDConfPcmA)
			pcm = command.iCount == 4 && args[0] == 160 && args[1] == 0xd6db && args[2] == 160 && args[3] == 0x400;
	}
	if (r != KErrEof || !pcm)
		return 10;

	aScript.iSelectors[TAudioScript::EFormat] = 12;
	r = aScript.Start(TAudioScript::ESetVolume);
	if (r != KErrNone)
		return r;
	if (aScript.Next(command) != KErrNone || command.iOpcode != EDSetVol || command.iArgs[3] != 15)
		return 11;
	if (aScript.Next(command) != KErrNone || command.iOpcode != EDAfeVrx1 || command.iCount != 2 ||
			command.iArgs[0] != 0xffff || command.iArgs[1] != 0x180)
		return 12;
	return aScript.Next(command) == KErrEof ? KErrNone : 13;
}

static TInt CheckTemplate(TAudioScript& aScript) {
	memclr(aScript.iSelectors, sizeof(aScript.iSelectors));
	aScript.iSelectors[TAudioScript::EFormat] = 1;
	aScript.iSelectors[TAudioScript::EAction] = 1;
	aScript.iSelectors[TAudioScript::EWiredAcc] = 1;
	TInt r = aScript.Start(TAudioScript::EOpen);
	if (r != KErrNone)
		return r;
	static const TUint16 KJob[] = {
		18, 0x211c, 32, 0xfffc, 0xffff, 0xffff, 25, 0x6666, 0x419a, 0x4000, 1024, 160, 480, 2, 3, 256, 4, 1, 20
	};
	TAudioCommand command;
	while (aScript.Next(command) == KErrNone) {
		if (command.iOpcode == EDConfJTab && command.iArgs[1] == 0x211c) {
			if (command.iCount * sizeof(TUint16) != sizeof(KJob))
				return 4;
			for (TInt i = 0; i < command.iCount; ++i)
				if (command.iArgs[i] != KJob[i])
					return 5;
			return KErrNone;
		}
	}
	return 6;
}

static TInt CheckTone() {
	TToneRoute route = { 0x0800, 0x4000, 8000 };
	TUint16 words[10];
	static const TUint16 KDigitOne[] = { 0xfff7, 7, 0x0800, 0x4000, 0x6d4a, 0x4a80, 0, 0x214f, 0x340a, 0 };
	if (route.Encode(7, 697, 1209, 0, words) != KErrNone)
		return 14;
	for (TInt i = 0; i < 10; ++i) {
		if (words[i] != KDigitOne[i])
			return 15;
	}
	if (route.Encode(7, 1000, 2000, 3000, words) != KErrNone ||
		words[4] != 0 || words[5] != 23169 || words[6] != TUint16(-23169) ||
		words[7] != 16383 || words[8] != 11584 || words[9] != 11584) {
		return 16;
	}
	if (route.Encode(7, 2000, 2000, 0, words) != KErrNone ||
		words[4] != 0 || words[5] != 1 || words[7] != 16383 || words[8] != 16383)
		return 19;
	if (route.Encode(7, 0, 0, 0, words) != KErrNone)
		return 17;
	for (TInt i = 4; i < 10; ++i) {
		if (words[i])
			return 18;
	}
	return KErrNone;
}

static TInt CheckBranchAndTemplate(TAudioScript& aScript) {
	static const TUint16 KScript[] = {
		0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 17,
		0x0001, 0x0c08, 0x7e01, 26, 0x7c42, 31, 0x00ba, 0x5601, 0x6017,
		0x0001, 0x0804, 0x0000, 0x2c81, 0x0800,
		0x0000, 0x0002, 0x5602, 0x6016
	};
	TInt r = aScript.Start(TAudioScript::EOpen, KScript, sizeof(KScript) / sizeof(TUint16));
	if (r != KErrNone)
		return r;

	TAudioCommand command;
	if (aScript.Next(command) != KErrNone || command.iOpcode != EDConfJTab || command.iCount != 3 ||
		command.iArgs[0] != 0xfffe || command.iArgs[1] != 0x6016 || command.iArgs[2] != 0x00ba)
		return 30;
	if (aScript.Next(command) != KErrNone || command.iOpcode != EDConfJTab || command.iCount != 2 ||
		command.iArgs[0] != 1 || command.iArgs[1] != 0x6017)
		return 31;
	return aScript.Next(command) == KErrEof ? KErrNone : 32;
}

static TInt CheckMic(TAudioScript::TModel aModel) {
	TAudioScript script = TAudioScript();
	script.iSelectors[TAudioScript::ETestMode] = 1;
	TInt r = script.Start(TAudioScript::EOpen, aModel);
	if (r != KErrNone)
		return r;

	static const TAudioCommand KSetup[] = {
		{ EASetVolt, 2, { 0x12, 0x0b } },
		{ EASetDacSR, 1, { 0 } },
		{ EASetAdcSR, 1, { 0 } },
		{ EAAdcCtrl, 1, { 0x50 } }
	};
	const TInt KCount = sizeof(KSetup) / sizeof(KSetup[0]);
	TInt step = 0;
	TAudioCommand command;
	while ((r = script.Next(command)) == KErrNone) {
		if (command.iOpcode != EASetVolt && command.iOpcode != EASetDacSR &&
			command.iOpcode != EASetAdcSR && command.iOpcode != EAAdcCtrl)
			continue;
		if (step == KCount)
			return 26;
		const TAudioCommand& expected = KSetup[step++];
		if (command.iOpcode != expected.iOpcode || command.iCount != expected.iCount)
			return 27;
		for (TInt i = 0; i < command.iCount; ++i) {
			if (command.iArgs[i] != expected.iArgs[i])
				return 28;
		}
	}
	return r == KErrEof && step == KCount ? KErrNone : 29;
}

GLDEF_C TInt E32Main() {
	TAudioScript script;
	memclr(script.iSelectors, sizeof(script.iSelectors));
	TInt r = CheckBranchAndTemplate(script);
	if (r == KErrNone)
		r = CheckMic(TAudioScript::EEl71);
	if (r == KErrNone)
		r = CheckMic(TAudioScript::EE71);
	if (r == KErrNone)
		r = CheckTone();
	if (r == KErrNone)
		r = CheckSpeaker(script);
	if (r == KErrNone)
		r = CheckE71Asp(script);
	if (r == KErrNone)
		r = CheckVolume(script);
	if (r == KErrNone)
		r = CheckReceiver(script);
	if (r == KErrNone)
		r = CheckTemplate(script);
	RDebug::Print(_L("Audio script regression result %d"), r);
	return r;
}
