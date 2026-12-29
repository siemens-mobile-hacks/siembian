#ifndef __S60MDAIF_H__
#define __S60MDAIF_H__

#include "mdaif_api.h"

struct TMdaifMapping {
	TLinAddr iBase;
	TMdaifDirectory* iDirectory;
	TMdaifMapping* iNext;
};

// The queue of the audio engine runs MapDirectory, Map and Unmap
class Mdaif {
public:
	static TUint32 BufferSize(TInt aSlot) {
		return aSlot == KMdaifVoiceSlot ? KMdaifVoiceBytes : KMdaifBufferSize;
	}
	IMPORT_C static void MapDirectory(TMdaifMapping& aMapping);
	IMPORT_C static TInt Map(TInt aSlot, TLinAddr aBase);
	IMPORT_C static void Unmap(TLinAddr aBase);
};

#endif
