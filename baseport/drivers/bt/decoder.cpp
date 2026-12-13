#include "h4.h"
#include "wire.h"

CH4Decoder::~CH4Decoder() {
	iPayload.Close();
}

void CH4Decoder::Reset() {
	iPhase = EType;
	iHeader.Zero();
	iPayload.Zero();
}

void CH4Decoder::ReceiveL(const TDesC8& aBytes, MHciObserver& aObserver) {
	TInt offset = 0;
	while (offset < aBytes.Length()) {
		if (iPhase == EType) {
			iType = aBytes[offset++];
			switch (iType) {
				case EEvent:
					iRemaining = sizeof(TEventHeader);
					break;
				case EAcl:
					iRemaining = sizeof(TAclHeader);
					break;
				case ESco:
					iRemaining = sizeof(TScoHeader);
					break;
				default:
					User::Leave(KErrCorrupt);
			}
			iPhase = EHeader;
			iHeader.Zero();
			iPayload.Zero();
		}
		if (iPhase == EHeader) {
			TInt count = Min(iRemaining, aBytes.Length() - offset);
			iHeader.Append(aBytes.Mid(offset, count));
			offset += count;
			iRemaining -= count;
			if (iRemaining)
				return;

			if (iType == EAcl) {
				iRemaining = reinterpret_cast<const TAclHeader*>(iHeader.Ptr())->iLength;
			} else if (iType == ESco) {
				iRemaining = reinterpret_cast<const TScoHeader*>(iHeader.Ptr())->iLength;
			} else {
				iRemaining = reinterpret_cast<const TEventHeader*>(iHeader.Ptr())->iLength;
			}
			if (iRemaining > iPayload.MaxLength()) {
				iPayload.Close();
				iPayload.CreateL(iRemaining);
			}
			iPhase = EPayload;
		}

		TInt count = Min(iRemaining, aBytes.Length() - offset);
		iPayload.Append(aBytes.Mid(offset, count));
		offset += count;
		iRemaining -= count;
		if (iRemaining)
			return;

		iPhase = EType;
		if (iType == EEvent) {
			const TEventHeader& event = *reinterpret_cast<const TEventHeader*>(iHeader.Ptr());
			aObserver.Event(event.iCode, iPayload);
		} else {
			TUint flags = reinterpret_cast<const TDataHeader*>(iHeader.Ptr())->iHandleFlags;
			TUint handle = flags & 0x0fff;
			if (iType == EAcl) {
				aObserver.Acl(handle, (flags >> 8) & 0xf0, iPayload);
			} else {
				aObserver.Sco(handle, iPayload);
			}
		}
	}
}
