#ifndef __AUDIOCODECS_H__
#define __AUDIOCODECS_H__

#include <e32def.h>

// Decoders of Mp3ToPcm16Codec.dll and AmrToPcm16Codec.dll. No header or source of them is public: the names are ours.
// A decoder reads aInputBytes and writes at most aOutputBytes; both return the bytes in use.
extern "C" {
IMPORT_C TAny* Mp3DecoderNew();
IMPORT_C TInt Mp3DecoderDecode(TAny* aDecoder, const TUint8* aInput, TInt& aInputBytes, TInt16* aOutput,
	TInt& aOutputBytes);
IMPORT_C void Mp3DecoderDelete(TAny* aDecoder);
IMPORT_C TAny* AmrDecoderNew();
IMPORT_C TInt AmrDecoderDecode(TAny* aDecoder, const TUint8* aInput, TInt& aInputBytes, TInt16* aOutput,
	TInt& aOutputBytes);
IMPORT_C void AmrDecoderDelete(TAny* aDecoder);
}

#endif
