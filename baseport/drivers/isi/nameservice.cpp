#include "isi.h"

// The Phonet name service (PN_NAMESERVICE): the table of names the user side's servers add, and the query that
// returns the entries matching a name under a bit mask. The modem model adds no names of its own. Layouts as the
// Nokia modem adaptation's nsisi.h has them; names are big-endian.
const TUint8 KResourceNameService = 0xDB;
const TInt KNameEntries = 64;
const TInt KNameEntrySize = 8;
const TInt KNameEntriesPerReply = 64;

enum TNameMessage {
	ENameQueryReq = 0x01,
	ENameQueryResp = 0x02,
	ENameAddReq = 0x05,
	ENameAddResp = 0x06
};

enum TNameFrameOffset {
	ENameQueryName = 12,
	ENameQueryMask = 16,
	ENameAddEntry = 12
};

enum TNameReason {
	ENameOk = 0x00,
	ENameNoSpace = 0x01
};

struct TNameEntry {
	TUint32 iName;
	TUint8 iEntry[KNameEntrySize];
};

class DNameServer : public DBase, public MIsiServer {
public:
	virtual void HandleRequest(const TIsiFrame& aRequest);
private:
	void Add(const TIsiFrame& aRequest);
	void Query(const TIsiFrame& aRequest);
private:
	TNameEntry iEntries[KNameEntries];
	TInt iCount;
};

static TUint32 BigEndian32(const TUint8* aBytes) {
	return (aBytes[0] << 24) | (aBytes[1] << 16) | (aBytes[2] << 8) | aBytes[3];
}

void DNameServer::HandleRequest(const TIsiFrame& aRequest) {
	switch (aRequest.iData[EIsiMessage]) {
		case ENameAddReq:
			Add(aRequest);
			return;
		case ENameQueryReq:
			Query(aRequest);
			return;
		default:
			IsiRouter::NotIdentified(aRequest);
	}
}

// A name added again replaces its entry
void DNameServer::Add(const TIsiFrame& aRequest) {
	TBuf8<2> reply;
	reply.SetLength(reply.MaxLength());
	reply.FillZ();
	const TUint8* entry = aRequest.iData + ENameAddEntry;
	TUint32 name = BigEndian32(entry);
	TInt i = 0;
	while (i < iCount && iEntries[i].iName != name)
		++i;
	if (i == KNameEntries) {
		reply[0] = ENameNoSpace;
	} else {
		iEntries[i].iName = name;
		memcpy(iEntries[i].iEntry, entry, KNameEntrySize);
		iCount = Max(iCount, i + 1);
		reply[0] = ENameOk;
	}
	IsiRouter::Reply(aRequest, ENameAddResp, reply);
}

void DNameServer::Query(const TIsiFrame& aRequest) {
	TUint32 name = BigEndian32(aRequest.iData + ENameQueryName);
	TUint32 mask = BigEndian32(aRequest.iData + ENameQueryMask);
	TBuf8<6 + KNameEntriesPerReply * KNameEntrySize> reply;
	reply.SetLength(6);
	reply.FillZ();
	TInt matches = 0;
	for (TInt i = 0; i < iCount; ++i) {
		if ((iEntries[i].iName & mask) != (name & mask))
			continue;
		reply.Append(iEntries[i].iEntry, KNameEntrySize);
		++matches;
	}
	reply[0] = matches >> 8;
	reply[1] = matches & 0xFF;
	reply[2] = matches >> 8;
	reply[3] = matches & 0xFF;
	IsiRouter::Reply(aRequest, ENameQueryResp, reply);
}

TInt NameServiceStart() {
	DNameServer* server = new DNameServer;
	if (server == NULL)
		return KErrNoMemory;
	IsiRouter::Register(KResourceNameService, server);
	return KErrNone;
}
