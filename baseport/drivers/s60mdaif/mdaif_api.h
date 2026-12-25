#ifndef SIMBA_MDAIF_API_H
#define SIMBA_MDAIF_API_H

const TUint32 KPlaybackServerSid = 0x7f887603;
const TUint8 KResourcePlayback = 0xE9;
enum TPlaybackInterruption {
	KPlaybackDisconnected = 0x36,
	KPlaybackPreempted = 0x37
};
const TUint8 KMdaifResetEq = 1;
const TUint8 KMdaifWidening = 2;
const TInt KMdaifBufferCount = 4;
const TInt KMdaifChannelSamples = 240;
const TInt KMdaifBlockBytes = KMdaifChannelSamples * 2 * sizeof(TInt32);
const TUint32 KMdaifBufferSize = 4 * KMdaifBlockBytes;
const TInt KMdaifMediaSlot = 0;
const TInt KMdaifSecondarySlot = KMdaifBufferCount;
const TInt KMdaifPrimarySlot = KMdaifSecondarySlot + 1;
const TInt KMdaifRecordingSlot = KMdaifPrimarySlot + 1;
const TInt KMdaifSlotCount = KMdaifRecordingSlot + 1;
const TInt KMdaifVoiceSlot = 2;
const TUint32 KMdaifVoiceBytes = 8000 * 40 / 1000 * sizeof(TInt16);
const TUint32 KMdaifBufferBase = 0x10000000;

struct TMdaifDirectory {
	TUint32 iReserved;
	TUint16 iCount;
	TUint16 iPadding[2];
	TUint16 iId;
	TUint32 iPosition;
	TUint32 iUnused[16];
};

__ASSERT_COMPILE(sizeof(TMdaifDirectory) == 80);
__ASSERT_COMPILE(_FOFF(TMdaifDirectory, iPosition) == 12);

const TUint32 KMdaifDirectory = 0x08000000;

enum TMdaifControl {
	EMdaifMap = 2,
	EMdaifMapSecondary = 3,
	EMdaifMapPrimary = 4,
	EMdaifMapRecording = 5
};

struct TMdaifMap {
	TUint32 iAddress;
	TUint32 iSize;
	TLinAddr* iResult;
	TUint32 iWritable;
};

__ASSERT_COMPILE(sizeof(TMdaifMap) == 16);

#endif
