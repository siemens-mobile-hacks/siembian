#ifndef __S60MDAIF_H__
#define __S60MDAIF_H__

const TInt KMdaifBufferCount = 4;
const TInt KMdaifChannelSamples = 240;
const TInt KMdaifBlockBytes = KMdaifChannelSamples * 2 * sizeof(TInt32);
const TUint32 KMdaifBufferSize = 4 * KMdaifBlockBytes;
const TInt KMdaifMediaSlot = 0;
const TInt KMdaifVoiceSlot = 2;
const TUint32 KMdaifVoiceBytes = 8000 * 40 / 1000 * sizeof(TInt16);
const TUint32 KMdaifBufferBase = 0x10000000;

class Mdaif {
public:
	static TUint32 BufferSize(TInt aSlot) {
		return aSlot == KMdaifVoiceSlot ? KMdaifVoiceBytes : KMdaifBufferSize;
	}
	static TBool CheckAccess(DProcess* aProcess) {
		TSecurityPolicy vendor(TVendorId(0x101fb657), ECapabilityMultimediaDD, ECapabilityCommDD);
		TSecurityPolicy server(TSecureId(0x101f457f));
		return vendor.CheckPolicy(aProcess) && server.CheckPolicy(aProcess);
	}
	IMPORT_C static TInt Map(TInt aSlot, TLinAddr aBase);
	IMPORT_C static void Unmap(TLinAddr aBase);
};

#endif
