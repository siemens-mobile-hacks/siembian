#ifndef SIMBA_TONE_PROTOCOL_H
#define SIMBA_TONE_PROTOCOL_H

const TUint8 KResourceTone = 0x77;

enum TToneMessage {
	ETonePlayReq = 1,
	ETonePlayResp = 2,
	EToneStopReq = 7,
	EToneStopResp = 8,
	EToneEnded = 9
};

#endif
