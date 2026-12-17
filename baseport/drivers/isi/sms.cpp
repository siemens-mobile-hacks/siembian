#include "sms.h"
#include "smscb.h"
#include "simsmsp.h"

enum TSmsMessage {
	ESmsRouting = 0x06,
	ESmsRoutingResp = 0x07,
	ESmsCbRouting = 0x0E,
	ESmsCbRoutingResp = 0x0F,
	ESmsWriteParameters = 0x12,
	ESmsWriteParametersResp = 0x13,
	ESmsReadParameters = 0x14,
	ESmsReadParametersResp = 0x15,
	ESmsParametersInfo = 0x16,
	ESmsParametersInfoResp = 0x17,
	ESmsSetBearer = 0x18,
	ESmsSetBearerResp = 0x19,
	ESmsResumeReception = 0x1E,
	ESmsResumeReceptionResp = 0x1F,
	ESmsConfigureMoControl = 0x25,
	ESmsConfigureMoControlResp = 0x26
};

enum TSmsCause {
	ESmsOk = 0,
	ESmsInvalidParameter = 2,
	ESmsDeviceFailure = 3,
	ESmsReserved = 4,
	ESmsRouteNotAvailable = 5,
	ESmsRouteNotAllowed = 6,
	ESmsServiceReserved = 7,
	ESmsInvalidLocation = 8,
	ESmsNoSim = 9,
	ESmsSimNotReady = 10
};

enum TSmsRoutingAction {
	ESmsRelease = 0,
	ESmsSet = 1
};

enum TSmsBearer {
	ESmsCircuit = 0,
	ESmsPacket = 1
};

enum TSmsMoControl {
	ESmsMoControlEnabled = 0,
	ESmsMoControlDisabled = 1
};

static TUint32 TpduSession;
static TUint32 ToolkitSession;
static TSmsMoControl MoControl = ESmsMoControlDisabled;
static TUint32 BroadcastSession;
static TSmsBroadcastSubjects BroadcastSubjects;
static TSmsBearer OutgoingBearer = ESmsCircuit;

enum TSmsParameterBlock {
	ESmsParameters = 0x0B,
	ESmsAlpha = 0x81,
	ESmsAddress = 0x82
};

const TInt KMaxAlphaBytes = 30;
const TInt KMaxParametersReply = 10 + 36 + 2 * 16;

TBool SmsOwnsToolkitRoute(TUint aSession) {
	return __e32_atomic_load_acq32(&ToolkitSession) == aSession;
}

TBool SmsAccessAllowed(TUint8 aMessage) {
	if (aMessage == ESmsRouting || aMessage == ESmsCbRouting || aMessage == ESmsResumeReception) {
		return Kern::CurrentThreadHasCapability(ECapabilityNetworkServices, __PLATSEC_DIAGNOSTIC_STRING("Route SMS")) &&
			Kern::CurrentThreadHasCapability(ECapabilityReadUserData, __PLATSEC_DIAGNOSTIC_STRING("Receive SMS"));
	}
	if (aMessage == ESmsConfigureMoControl)
		return Kern::CurrentThreadHasCapability(ECapabilityWriteDeviceData, __PLATSEC_DIAGNOSTIC_STRING("Configure SIM SMS control"));
	if (aMessage == ESmsSetBearer)
		return Kern::CurrentThreadHasCapability(ECapabilityWriteDeviceData, __PLATSEC_DIAGNOSTIC_STRING("Set SMS bearer"));
	if (aMessage == ESmsWriteParameters)
		return Kern::CurrentThreadHasCapability(ECapabilityWriteDeviceData, __PLATSEC_DIAGNOSTIC_STRING("Write SMS parameters"));
	if (aMessage == ESmsReadParameters || aMessage == ESmsParametersInfo)
		return Kern::CurrentThreadHasCapability(ECapabilityReadDeviceData, __PLATSEC_DIAGNOSTIC_STRING("Read SMS parameters"));
	return ETrue;
}

static void AppendAddress(TDes8& aReply, TUint8 aType, const TDesC8& aAddress) {
	TInt size = (4 + aAddress.Length() + 3) & ~3;
	aReply.Append(ESmsAddress);
	aReply.Append(size);
	aReply.Append(aType);
	aReply.Append(aAddress.Length());
	aReply.Append(aAddress);
	for (TInt i = 4 + aAddress.Length(); i < size; ++i)
		aReply.Append(0);
	++aReply[9];
}

static TSmsCause ReadParameters(TSimCard& aCard, TInt aIndex, TDes8& aReply) {
	TSimSmsParameters params;
	TInt r = params.Read(aCard, aIndex);
	if (r != KErrNone)
		return ESmsDeviceFailure;

	aReply.FillZ(10);
	aReply[1] = 1;
	aReply[2] = ESmsParameters;
	aReply[4] = aIndex;
	aReply[5] = params.iAbsent;
	aReply[6] = params.iProtocol;
	aReply[7] = params.iCoding;
	aReply[8] = params.iValidity;
	if (params.iNameLength) {
		TInt length = Min(KMaxAlphaBytes / 2, params.iNameLength);
		TInt size = (4 + 2 * length + 3) & ~3;
		aReply.Append(ESmsAlpha);
		aReply.Append(size);
		aReply.Append(2 * length);
		aReply.Append(0);
		for (TInt i = 0; i < length; ++i) {
			aReply.Append(params.iName[i] >> 8);
			aReply.Append(params.iName[i] & 0xFF);
		}
		for (TInt i = 4 + 2 * length; i < size; ++i)
			aReply.Append(0);
		++aReply[9];
	}
	if (params.iDestination.Length())
		AppendAddress(aReply, 1, params.iDestination);
	if (params.iCentre.Length())
		AppendAddress(aReply, 2, params.iCentre);
	aReply[3] = aReply.Length() - 2;
	return ESmsOk;
}

static TBool DecodeParameters(const TDesC8& aBlock, TSimSmsParameters& aParams) {
	if (aBlock.Length() < 8 || aBlock[0] != ESmsParameters || aBlock[1] != aBlock.Length())
		return EFalse;
	aParams.iNameLength = 0;
	aParams.iAbsent = aBlock[3];
	aParams.iProtocol = aBlock[4];
	aParams.iCoding = aBlock[5];
	aParams.iValidity = aBlock[6];
	TBool hasName = EFalse;
	TInt offset = 8;
	for (TInt i = 0; i < aBlock[7]; ++i) {
		if (offset + 4 > aBlock.Length())
			return EFalse;
		TInt size = aBlock[offset + 1];
		if (size < 4 || (size & 3) || offset + size > aBlock.Length())
			return EFalse;
		if (aBlock[offset] == ESmsAlpha) {
			TInt length = aBlock[offset + 2];
			if (hasName || !length || (length & 1) || length > KMaxAlphaBytes + 2 || size != ((4 + length + 3) & ~3))
				return EFalse;
			hasName = ETrue;
			for (TInt j = 0; j < length; j += 2) {
				TInt pos = offset + 4 + j;
				TUint16 ch = (aBlock[pos] << 8) | aBlock[pos + 1];
				if (!ch && j + 2 == length)
					break;
				if (j >= KMaxAlphaBytes || !ch || ch >= 0xFFFE || (ch >= 0xD800 && ch <= 0xDFFF))
					return EFalse;
				aParams.iName[aParams.iNameLength++] = ch;
			}
		} else if (aBlock[offset] == ESmsAddress) {
			TInt type = aBlock[offset + 2];
			TInt length = aBlock[offset + 3];
			if ((type != 1 && type != 2) || !length || size != ((4 + length + 3) & ~3))
				return EFalse;
			TDes8& address = type == 1 ? aParams.iDestination : aParams.iCentre;
			if (address.Length() || length > address.MaxLength())
				return EFalse;
			address.Copy(aBlock.Mid(offset + 4, length));
		} else {
			return EFalse;
		}
		offset += size;
	}
	return offset == aBlock.Length();
}

static void ReleaseToolkitRoute() {
	MoControl = ESmsMoControlDisabled;
	__e32_atomic_store_rel32(&ToolkitSession, 0);
	SimToolkitRouteReleased();
}

void DSmsServer::SessionClosed(TUint aSession) {
	if (TpduSession == aSession)
		__e32_atomic_store_rel32(&TpduSession, 0);
	if (ToolkitSession == aSession)
		ReleaseToolkitRoute();
	if (BroadcastSession == aSession) {
		BroadcastSubjects.iCount = 0;
		__e32_atomic_store_rel32(&BroadcastSession, 0);
	}
}

static void CommitTpduRouting(const TIsiFrame& aRequest) {
	TUint owner = aRequest.iData[EIsiData] == ESmsSet ? aRequest.iSenderSession : 0;
	__e32_atomic_store_rel32(&TpduSession, owner);
}

static void CommitToolkitRouting(const TIsiFrame& aRequest) {
	if (aRequest.iData[EIsiData] == ESmsSet)
		__e32_atomic_store_rel32(&ToolkitSession, aRequest.iSenderSession);
	else
		ReleaseToolkitRoute();
}

static void HandleRouting(const TIsiFrame& aRequest, const TDesC8& aPayload) {
	_LIT8(KAllTpdu, "\x01\x0d\x08\x06\x06\x00\x00\x00\x00");
	_LIT8(KToolkit, "\x01\x0d\x08\x07\x00\x00\x00\x00\x00");
	TBuf8<2> data;
	data.FillZ(2);
	TIsiCommit commit = NULL;
	TUint owner = 0;
	if (aPayload.Length() != 10 || aPayload[0] > ESmsSet) {
		data[0] = ESmsInvalidParameter;
	} else if (aPayload.Mid(1) == KAllTpdu) {
		owner = __e32_atomic_load_acq32(&TpduSession);
		commit = CommitTpduRouting;
	} else if (aPayload.Mid(1) == KToolkit) {
		owner = __e32_atomic_load_acq32(&ToolkitSession);
		commit = CommitToolkitRouting;
	} else {
		data[0] = ESmsInvalidParameter;
	}
	if (owner && owner != aRequest.iSenderSession) {
		data[0] = ESmsReserved;
		commit = NULL;
	}
	IsiRouter::Reply(aRequest, ESmsRoutingResp, data, commit);
}

static void CommitBroadcastRouting(const TIsiFrame& aRequest) {
	const TUint8* payload = aRequest.iData + EIsiData;
	if (payload[0] == ESmsRelease) {
		BroadcastSubjects.iCount = 0;
		__e32_atomic_store_rel32(&BroadcastSession, 0);
		return;
	}
	BroadcastSubjects.Decode(payload + 6, payload[3]);
	__e32_atomic_store_rel32(&BroadcastSession, aRequest.iSenderSession);
}

static void HandleBroadcastRouting(const TIsiFrame& aRequest, const TDesC8& aPayload) {
	TBuf8<2> data;
	data.FillZ(2);
	TUint owner = __e32_atomic_load_acq32(&BroadcastSession);
	if (aPayload.Length() < 6 || aPayload[0] > ESmsSet || aPayload[1] != ESmsCbDownload ||
		aPayload[2] || aPayload[4] || aPayload[5]) {
		data[0] = ESmsInvalidParameter;
	} else if (aPayload[3] > KMaxBroadcastSubjects || aPayload.Length() != 6 + 2 * aPayload[3] ||
		(aPayload[0] == ESmsSet && !aPayload[3])) {
		data[0] = ESmsInvalidParameter;
	} else if (owner && owner != aRequest.iSenderSession) {
		data[0] = ESmsServiceReserved;
	}
	IsiRouter::Reply(aRequest, ESmsCbRoutingResp, data, data[0] == ESmsOk ? CommitBroadcastRouting : NULL);
}

static void CommitMoControl(const TIsiFrame& aRequest) {
	MoControl = static_cast<TSmsMoControl>(aRequest.iData[EIsiData]);
}

static void CommitBearer(const TIsiFrame& aRequest) {
	OutgoingBearer = static_cast<TSmsBearer>(aRequest.iData[EIsiData + 8]);
}

static void HandleBearer(const TIsiFrame& aRequest, const TDesC8& aPayload) {
	_LIT8(KBearerHeader, "\x00\x01\x10\x08\x01\xfb\x00\x00");
	TBuf8<2> data;
	data.FillZ(2);
	if (aPayload.Length() != 10 || aPayload.Left(8) != KBearerHeader || aPayload[8] > ESmsPacket)
		data[1] = ESmsInvalidParameter;
	IsiRouter::Reply(aRequest, ESmsSetBearerResp, data, data[1] == ESmsOk ? CommitBearer : NULL);
}

void DSmsServer::HandleRequest(const TIsiFrame& aRequest) {
	TUint8 message = aRequest.iData[EIsiMessage];
	TPtrC8 payload(aRequest.iData + EIsiData, aRequest.iLength - KIsiHeaderSize);
	if (message == ESmsRouting) {
		HandleRouting(aRequest, payload);
		return;
	}
	if (message == ESmsResumeReception) {
		TBuf8<2> data;
		data.FillZ(2);
		TUint owner = __e32_atomic_load_acq32(&TpduSession);
		if (payload.Length() < 1 || payload.Length() > 2 || payload[0]) {
			data[0] = ESmsInvalidParameter;
		} else if (!owner) {
			data[0] = ESmsRouteNotAvailable;
		} else if (owner != aRequest.iSenderSession) {
			data[0] = ESmsReserved;
		}
		IsiRouter::Reply(aRequest, ESmsResumeReceptionResp, data);
		return;
	}
	if (message == ESmsCbRouting) {
		HandleBroadcastRouting(aRequest, payload);
		return;
	}
	if (message == ESmsConfigureMoControl) {
		TBuf8<2> data;
		data.FillZ(2);
		if (payload.Length() != 2 || payload[0] > ESmsMoControlDisabled || payload[1] != 0x55) {
			data[0] = ESmsInvalidParameter;
		} else if (iCard.iResult != KErrNone || iCard.iPinRequired) {
			data[0] = iCard.iResult == KErrNotFound ? ESmsNoSim : ESmsSimNotReady;
		} else if (!SmsOwnsToolkitRoute(aRequest.iSenderSession)) {
			data[0] = ESmsRouteNotAllowed;
		} else if ((payload[0] == ESmsMoControlEnabled) != iCard.ServiceActive(EMoSmsControlService)) {
			data[0] = ESmsInvalidParameter;
		}
		TBool accepted = data[0] == ESmsOk;
		if (IsiRouter::Reply(aRequest, ESmsConfigureMoControlResp, data, accepted ? CommitMoControl : NULL) && accepted)
			iToolkit.Start(aRequest);
		return;
	}
	if (message == ESmsSetBearer) {
		HandleBearer(aRequest, payload);
		return;
	}
	TSmsMessage response;
	if (message == ESmsParametersInfo && payload.Length() <= 2) {
		response = ESmsParametersInfoResp;
	} else if (message == ESmsReadParameters && (payload.Length() == 1 || payload.Length() == 2)) {
		response = ESmsReadParametersResp;
	} else if (message == ESmsWriteParameters && payload.Length() >= 10 && payload[1] == 1) {
		response = ESmsWriteParametersResp;
	} else {
		IsiRouter::NotIdentified(aRequest);
		return;
	}

	TBuf8<KMaxParametersReply> data;
	data.FillZ(2);
	if (iCard.iResult == KErrNotFound) {
		data[0] = ESmsNoSim;
	} else if (iCard.iResult != KErrNone || iCard.iPinRequired) {
		data[0] = ESmsSimNotReady;
	} else {
		TInt count = TSimSmsParameters::Select(iCard);
		TInt index = 0;
		if (message != ESmsParametersInfo)
			index = payload[message == ESmsWriteParameters ? 4 : 0];
		if (count < 0 && count != KErrNotFound) {
			data[0] = ESmsDeviceFailure;
		} else if (message == ESmsParametersInfo) {
			data[1] = count > 0 ? count : 0;
		} else if (index < 1 || index > count) {
			data[0] = ESmsInvalidLocation;
		} else if (message == ESmsReadParameters) {
			TSmsCause cause = ReadParameters(iCard, index, data);
			data[0] = cause;
		} else {
			TSimSmsParameters params;
			if (!DecodeParameters(payload.Mid(2), params)) {
				data[0] = ESmsInvalidParameter;
			} else {
				if (!IsiRouter::IsAttached(aRequest))
					return;
				TInt r = params.Write(iCard, index);
				if (r != KErrNone)
					data[0] = r == KErrArgument || r == KErrOverflow ? ESmsInvalidParameter : ESmsDeviceFailure;
			}
		}
	}
	IsiRouter::Reply(aRequest, response, data);
	data.FillZ();
}
