#ifndef SIEMENS_DSP_TEST_FILTER_SCRIPT_H
#define SIEMENS_DSP_TEST_FILTER_SCRIPT_H

#include "../audio_script.h"

static TInt RunFilterScript(const TUint16* aCode, TInt aWords) {
	TAudioScript script;
	TInt r = script.Start(TAudioScript::EOpen, aCode, aWords);
	while (r == KErrNone) {
		TAudioCommand command;
		r = script.Next(command);
		if (r == KErrEof)
			return KErrNone;
		if (r != KErrNone)
			return r;
		if (command.iOpcode != EDConfJTab)
			return KErrCorrupt;
		r = DspConfigureAudioJob(command.iArgs, command.iCount);
	}
	return r;
}

#endif
