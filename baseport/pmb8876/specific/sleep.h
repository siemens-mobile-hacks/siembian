#ifndef PMB8876_SLEEP_H
#define PMB8876_SLEEP_H

const TUint32 KDeepSleepMask = 0x7FFFF175;
const TInt KMaxSleepFrames = 541;
const TInt KMinSleepFrames = 8;

inline TInt SleepRequest(TInt aIdle, TInt aWatchdog) {
	// IdleTime excludes the required tick. EL71 leaves two frames before that tick.
	if (aIdle <= KMinSleepFrames || aWatchdog < KMinSleepFrames)
		return 0;
	TInt frames = aIdle - 1;
	if (frames > aWatchdog)
		frames = aWatchdog;
	return frames < KMaxSleepFrames ? frames : KMaxSleepFrames;
}

#endif
