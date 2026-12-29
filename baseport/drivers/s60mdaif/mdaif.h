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
	static TBool CheckPlayback(DProcess* aProcess) {
		TSecurityPolicy vendor(TVendorId(0x70000001), ECapabilityMultimediaDD, ECapabilityCommDD);
		TSecurityPolicy mixer(TSecureId(KPlaybackServerSid), ECapabilityProtServ);
		return vendor.CheckPolicy(aProcess) && mixer.CheckPolicy(aProcess);
	}
	static TBool CheckAccess(DProcess* aProcess) {
		TSecurityPolicy vendor(TVendorId(0x101fb657), ECapabilityMultimediaDD, ECapabilityCommDD);
		TSecurityPolicy server(TSecureId(0x101f457f));
		return vendor.CheckPolicy(aProcess) && server.CheckPolicy(aProcess);
	}
	IMPORT_C static void MapDirectory(TMdaifMapping& aMapping);
	IMPORT_C static TInt Map(TInt aSlot, TLinAddr aBase);
	IMPORT_C static void Unmap(TLinAddr aBase);
};

#endif
