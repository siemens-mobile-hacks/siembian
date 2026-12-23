#include "reverb.h"
#include "speaker.h"
#include "pcm.h"

TBool CReverb::Valid(const TReverb& r) {
	return r.iDecayHF >= 10 && r.iDecayHF <= 200 && r.iDecayMs >= 100 && r.iDecayMs <= 20000 &&
		r.iDensity >= 0 && r.iDensity <= 100 && r.iDiffusion >= 0 && r.iDiffusion <= 100 &&
		r.iReflections >= -10000 && r.iReflections <= 1000 && r.iReverb >= -10000 && r.iReverb <= 2000 &&
		r.iRoom >= -10000 && r.iRoom <= 0 && r.iRoomHF >= -10000 && r.iRoomHF <= 0 &&
		r.iReflectionsDelay >= 0 && r.iReflectionsDelay <= 60 && r.iReverbDelay >= 0 && r.iReverbDelay <= 100;
}

void CReverb::Configure(const TReverb& r, TInt aRate) {
	Mem::FillZ(iInput, sizeof(iInput));
	Mem::FillZ(iComb, sizeof(iComb));
	iLow = iPosition = 0;
	iEarly = r.iReflectionsDelay * aRate / 1000;
	iLate = (r.iReflectionsDelay + r.iReverbDelay) * aRate / 1000;
	iEarlyGain = Pcm::GainQ12(r.iRoom + r.iReflections);
	iLateGain = Pcm::GainQ12(r.iRoom + r.iReverb);
	iHighGain = Pcm::GainQ12(r.iRoomHF);
	iDiffusion = r.iDiffusion * 4096 / 100;
	iDamping = 4096 - r.iDecayHF * 18;
	static const TInt lengths[] = { 1117, 1301, 1559, 1871 };
	for (TInt i = 0; i < 4; ++i) {
		TComb& c = iComb[i];
		c.iLength = lengths[i] * (200 - r.iDensity) / 200 * aRate / 48000;
		c.iFeedback = Min(4090, Pcm::GainQ12(-6000 * c.iLength / (aRate * r.iDecayMs / 1000)));
	}
}

void CReverb::Process(TInt32* aOutput, TInt aBlocks) {
	for (TInt block = 0; block < aBlocks; ++block) {
		for (TInt i = 0; i < KBlockFrames; ++i) {
			TInt input = (aOutput[i] + aOutput[i + KBlockFrames]) >> 9;
			iLow = (3 * iLow + input) / 4;
			iInput[iPosition] = iLow + (((input - iLow) * iHighGain) >> 12);
			TInt early = iInput[(iPosition - iEarly) & 8191];
			TInt late = iInput[(iPosition - iLate) & 8191];
			iPosition = (iPosition + 1) & 8191;
			TInt sum = 0;
			for (TInt k = 0; k < 4; ++k) {
				TComb& c = iComb[k];
				TInt sample = c.iSamples[c.iPosition];
				c.iLow = (sample * (4096 - iDamping) + c.iLow * iDamping) / 4096;
				TInt feedback = (c.iLow * c.iFeedback) / 4096;
				c.iSamples[c.iPosition] = Max(-32768, Min(32767, late + feedback));
				if (++c.iPosition == c.iLength)
					c.iPosition = 0;
				sum += sample;
			}
			TInt diffuse = late + ((((sum >> 2) - late) * iDiffusion) >> 12);
			TInt wet = ((early * iEarlyGain) >> 12) + ((diffuse * iLateGain) >> 12);
			for (TInt channel = 0; channel < 2; ++channel) {
				TInt32& value = aOutput[i + channel * KBlockFrames];
				value = Max(-32768, Min(32767, (value >> 8) + wet)) * 256;
			}
		}
		aOutput += 2 * KBlockFrames;
	}
}
