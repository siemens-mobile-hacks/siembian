#include <e32std.h>
#include <e32debug.h>
#include <f32file.h>
#include "simhistory.h"

_LIT(KHistory, "recent.dat");
_LIT(KPending, "recent.tmp");

class RSimHistory : public RBusLogicalChannel {
public:
	TInt Open(TSimHistory& aData) {
		TInt r = DoCreate(KSimHistoryDevice, TVersion(), KNullUnit, NULL, NULL);
		if (r != KErrNone)
			return r;
		return DoControl(ELoadSimHistory, &aData);
	}
	void WaitForChange(TRequestStatus& aStatus, TSimHistory& aData) {
		DoRequest(EWaitForSimHistory, aStatus, &aData);
	}
};

static TInt ReadHistory(RFs& aFs, TSimHistory& aData) {
	TInt r = aFs.CreatePrivatePath(EDriveC);
	if (r != KErrNone && r != KErrAlreadyExists)
		return r;
	r = aFs.SetSessionToPrivate(EDriveC);
	if (r != KErrNone)
		return r;
	RFile file;
	r = file.Open(aFs, KHistory, EFileRead | EFileShareExclusive);
	if (r == KErrNotFound)
		return KErrNone;
	if (r != KErrNone)
		return r;

	TBuf8<KSimHistorySize + sizeof(TUint32) + 1> record;
	r = file.Read(record);
	file.Close();
	if (r != KErrNone)
		return r;
	TInt size = record.Length() - TInt(sizeof(TUint32));
	if (size > KSimSaltSize && size <= KSimHistorySize && (size - KSimSaltSize) % KSimDigestSize == 0) {
		TUint32 crc = 0;
		Mem::Crc32(crc, record.Ptr(), size);
		if (record.Mid(size) == TPckgC<TUint32>(crc)) {
			aData.Copy(record.Left(size));
			return KErrNone;
		}
	}
	RDebug::Printf("SIM history: damaged record");
	return KErrNone;
}

static TInt SaveHistory(RFs& aFs, const TSimHistory& aData) {
	RFile file;
	TInt r = file.Replace(aFs, KPending, EFileWrite | EFileShareExclusive);
	if (r != KErrNone)
		return r;
	TUint32 crc = 0;
	Mem::Crc32(crc, aData.Ptr(), aData.Length());
	r = file.Write(aData);
	if (r == KErrNone)
		r = file.Write(TPckgC<TUint32>(crc));
	if (r == KErrNone)
		r = file.Flush();
	file.Close();
	if (r == KErrNone)
		r = aFs.Replace(KPending, KHistory);
	if (r != KErrNone)
		aFs.Delete(KPending);
	return r;
}

GLDEF_C TInt E32Main() {
	RFs fs;
	RSimHistory channel;
	TSimHistory data;
	TInt r = fs.Connect();
	if (r == KErrNone)
		r = ReadHistory(fs, data);
	if (r == KErrNone)
		r = channel.Open(data);
	RProcess::Rendezvous(r);
	if (r == KErrNone) {
		data.Zero();
		TRequestStatus status;
		channel.WaitForChange(status, data);
		User::WaitForRequest(status);
		r = status.Int();
		if (r == KErrNone && data.Length())
			r = SaveHistory(fs, data);
	}
	channel.Close();
	fs.Close();
	if (r != KErrNone)
		RDebug::Printf("SIM history: error %d", r);
	return r;
}
