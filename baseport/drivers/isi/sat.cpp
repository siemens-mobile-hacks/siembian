#include "sms.h"

enum TSatMessage {
	ESatCommand = 0x10,
	ESatTerminalResponse = 0x11,
	ESatEnvelope = 0x12,
	ESatResponse = 0x13
};

enum TSatRefreshMode {
	ESatInitFull = 0,
	ESatFileChange = 1,
	ESatInitFiles = 2,
	ESatInit = 3,
	ESatReset = 4
};

void DSimToolkit::FinishReset(TBool aAcknowledge) {
	iStarted = EFalse;
	iResetPending = aAcknowledge;
	if (!iResetPending)
		iOwner = 0;
	iMenu.Zero();
	iCommand.Zero();
}

void DSimToolkit::Resume() {
	if (iClient.iSender.iSession && SmsOwnsToolkitRoute(iClient.iSender.iSession))
		Start(iClient);
}

void DSimToolkit::Start(const TIsiFrame& aRequest) {
	if (iResetPending && iOwner == aRequest.iSender.iSession)
		return;
	iResetPending = EFalse;
	if (&aRequest != &iClient) {
		iClient.iSender = aRequest.iSender;
		iClient.iLength = KIsiHeaderSize;
		memcpy(iClient.iData, aRequest.iData, KIsiHeaderSize);
	}
	if (!iStarted) {
		_LIT8(KProfile, "\x09\x00\x81\x20");
		if (iCard.TerminalProfile(KProfile) != KErrNone)
			return;
		iStarted = ETrue;
	}
	if (iOwner == aRequest.iSender.iSession)
		return;
	DeliverCommand(aRequest);
}

static TInt CommandDetails(const TDesC8& aCommand) {
	if (aCommand.Length() < 7 || aCommand[0] != 0xD0)
		return KErrCorrupt;
	TInt offset = aCommand[1] == 0x81 ? 3 : 2;
	if (aCommand.Length() < offset + 5 || aCommand[offset - 1] != aCommand.Length() - offset ||
		(aCommand[offset] & 0x7F) != 1 || aCommand[offset + 1] != 3)
		return KErrCorrupt;
	return offset;
}

TBool DSimToolkit::AwaitingReset() const {
	TInt offset = CommandDetails(iCommand);
	return iOwner && SmsOwnsToolkitRoute(iOwner) && offset >= 0 &&
		iCommand[offset + 3] == 1 && iCommand[offset + 4] == ESatReset;
}

TBool DSimToolkit::MatchesRefresh(const TIsiFrame& aRequest) const {
	if (iOwner != aRequest.iSender.iSession || !SmsOwnsToolkitRoute(iOwner))
		return EFalse;
	TInt offset = CommandDetails(iCommand);
	if (offset < 0 || iCommand[offset + 3] != 1)
		return EFalse;
	TUint8 mode = iCommand[offset + 4];
	offset += 9;
	TPtrC8 data(aRequest.iData + EIsiData, aRequest.iLength - KIsiHeaderSize);
	if (data.Length() < 6)
		return EFalse;
	if (mode == ESatReset)
		return data.Length() == 6 && data[0] == 4 && !data[5] && iCommand.Length() == offset;
	if (mode == ESatInitFull || mode == ESatInit) {
		TUint8 service = mode == ESatInitFull ? 3 : 0;
		return data.Length() == 6 && data[0] == service && data[5] == 0 && iCommand.Length() == offset;
	}
	if (mode != ESatFileChange && mode != ESatInitFiles)
		return EFalse;
	if (iCommand.Length() < offset + 3 || (iCommand[offset] & 0x7F) != 0x12)
		return EFalse;
	TInt size = iCommand[offset + 1];
	if (size < 5 || size != iCommand.Length() - offset - 2)
		return EFalse;
	TPtrC8 files = iCommand.Mid(offset + 3);
	if (data[0] != mode || !data[5] || data[5] != iCommand[offset + 2])
		return EFalse;
	TInt pos = 6;
	for (TInt i = 0; i < data[5]; ++i) {
		if (data.Length() - pos < 8 || data[pos] != 1 || data[pos + 1] != 0x93)
			return EFalse;
		TInt block = (data[pos + 2] << 8) | data[pos + 3];
		TInt length = data[pos + 7];
		if (length < 4 || (length & 1) || block != ((length + 11) & ~3) || block > data.Length() - pos)
			return EFalse;
		if (length > files.Length() || data.Mid(pos + 8, length) != files.Left(length))
			return EFalse;
		files.Set(files.Mid(length));
		pos += block;
	}
	return pos == data.Length() && !files.Length();
}

void DSimToolkit::DeliverCommand(const TIsiFrame& aRequest) {
	if (!iCommand.Length()) {
		if (iCard.Fetch(iCommand) != KErrNone)
			return;
		TInt offset = CommandDetails(iCommand);
		if (offset < 0) {
			iCommand.Zero();
			return;
		}
		if (iCommand[offset + 3] == 0x01 && iCommand[offset + 4] <= ESatInit && iCard.RefreshFiles() != KErrNone) {
			_LIT8(KUnavailable, "\x82\x02\x82\x81\x83\x02\x20\x00");
			TBuf8<13> response(iCommand.Mid(offset, 5));
			response.Append(KUnavailable);
			iCard.TerminalResponse(response);
			iCommand.Zero();
			return;
		}
	}
	TBuf8<264> data;
	TInt size = iCommand.Length() + 2;
	data.FillZ(4);
	data[2] = size >> 8;
	data[3] = size & 0xFF;
	data.Append(iCommand);
	data.Append(0x90);
	data.Append(0);
	while ((KIsiHeaderSize + data.Length()) & 3)
		data.Append(0);
	if (!++iTransaction)
		++iTransaction;
	if (IsiRouter::NotifySender(aRequest, KResourceSat, iTransaction, ESatCommand, data))
		iOwner = aRequest.iSender.iSession;
}

static TBool MatchesCommand(const TDesC8& aCommand, const TDesC8& aResponse) {
	TInt offset = CommandDetails(aCommand);
	if (offset < 0 || aResponse.Length() < 12)
		return EFalse;
	if ((aResponse[0] & 0x7F) != 1 || aResponse.Mid(1, 4) != aCommand.Mid(offset + 1, 4))
		return EFalse;
	if ((aResponse[5] & 0x7F) != 2 || aResponse[6] != 2 || aResponse[7] != 0x82 || aResponse[8] != 0x81)
		return EFalse;
	return (aResponse[9] & 0x7F) == 3 && aResponse[10] && aResponse[10] <= aResponse.Length() - 11;
}

static TBool DecodeMenuSelection(const TDesC8& aData, TUint8& aItem, TBool& aHelp) {
	if (aData.Length() < 11)
		return EFalse;
	TInt size = aData[1];
	if ((size != 9 && size != 11) || aData.Length() < size + 2 || aData.Length() > size + 5)
		return EFalse;
	if (aData[2] != 0xD3 || aData[3] != size - 2 || (aData[4] & 0x7F) != 2 || aData[5] != 2 ||
		aData[6] != 1 || aData[7] != 0x81 || (aData[8] & 0x7F) != 0x10 || aData[9] != 1 || !aData[10])
		return EFalse;
	aItem = aData[10];
	aHelp = size == 11;
	return !aHelp || ((aData[11] & 0x7F) == 0x15 && !aData[12]);
}

static TBool MenuHasItem(const TDesC8& aMenu, TUint8 aItem) {
	if (aMenu.Length() < 2)
		return EFalse;
	TInt offset = aMenu[1] == 0x81 ? 3 : 2;
	while (offset + 2 <= aMenu.Length()) {
		TUint8 tag = aMenu[offset++] & 0x7F;
		TInt size = aMenu[offset++];
		if (size == 0x81 && offset < aMenu.Length())
			size = aMenu[offset++];
		else if (size > 0x7F)
			return EFalse;
		if (size > aMenu.Length() - offset)
			return EFalse;
		if (tag == 0x0F && size && aMenu[offset] == aItem)
			return ETrue;
		offset += size;
	}
	return EFalse;
}

static void ReplyStatus(const TIsiFrame& aRequest, TInt aResult) {
	TBuf8<6> data;
	data.FillZ(6);
	data[2] = aResult == KErrNone ? 0x90 : 0x6F;
	IsiRouter::Reply(aRequest, ESatResponse, data);
}

void DSimToolkit::HandleRequest(const TIsiFrame& aRequest) {
	TPtrC8 data(aRequest.iData + EIsiData, aRequest.iLength - KIsiHeaderSize);
	if (aRequest.iData[EIsiMessage] == ESatEnvelope) {
		TUint8 item = 0;
		TBool help = EFalse;
		if (iOwner || !SmsOwnsToolkitRoute(aRequest.iSender.iSession) ||
			!DecodeMenuSelection(data, item, help) || !MenuHasItem(iMenu, item)) {
			IsiRouter::NotIdentified(aRequest);
			return;
		}
		TInt r = iCard.MenuSelection(item, help);
		ReplyStatus(aRequest, r);
		if (r == KErrNone)
			DeliverCommand(aRequest);
		return;
	}
	if (aRequest.iData[EIsiMessage] != ESatTerminalResponse || iOwner != aRequest.iSender.iSession ||
		!SmsOwnsToolkitRoute(iOwner) || data.Length() < 4 || data[0] != iTransaction ||
		aRequest.iData[EIsiTransaction] != iTransaction) {
		IsiRouter::NotIdentified(aRequest);
		return;
	}
	TInt size = (data[2] << 8) | data[3];
	if (iResetPending && !size && data.Length() <= 7) {
		iResetPending = EFalse;
		iOwner = 0;
		ReplyStatus(aRequest, KErrNone);
		if (!iCard.iPinRequired)
			Start(aRequest);
		return;
	}
	if (size > 255 || data.Length() < size + 4 || data.Length() > size + 7 ||
		!MatchesCommand(iCommand, data.Mid(4, size))) {
		IsiRouter::NotIdentified(aRequest);
		return;
	}
	TPtrC8 response = data.Mid(4, size);
	TInt r = iCard.TerminalResponse(response);
	ReplyStatus(aRequest, r);
	if (r != KErrNone)
		return;
	if (response[3] == 0x25 && response[11] < 0x10)
		iMenu.Copy(iCommand);
	iCommand.Zero();
	iOwner = 0;
	DeliverCommand(aRequest);
}
