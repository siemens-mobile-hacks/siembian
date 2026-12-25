#ifndef __ETELCLIENT_H__
#define __ETELCLIENT_H__

#include <e32base.h>

// The part of the ETel client that the tests use. The names and the layout follow etel.h and etelmm.h.
class CPtrHolder;
class CMobilePhonePtrHolder;
class CMobilePhoneStorePtrHolder;
class CSmsMessagingPtrHolder;

class RTelServer : public RSessionBase {
public:
	struct TPhoneInfo {
		TInt iNetworkType;
		TName iName;
		TUint iNumberOfLines;
		TUint iExtensions;
	};
	IMPORT_C RTelServer();
	IMPORT_C TInt Connect(TInt aMessageSlots);
	IMPORT_C TInt EnumeratePhones(TInt& aCount) const;
	IMPORT_C TInt GetPhoneInfo(TInt aIndex, TPhoneInfo& aInfo) const;
	IMPORT_C TInt LoadPhoneModule(const TDesC& aName) const;
};

class RTelSubSessionBase : public RSubSessionBase {
protected:
	RSessionBase* iTelSession;
	CPtrHolder* iPtrHolder;
};

class RPhone : public RTelSubSessionBase {
public:
	IMPORT_C TInt Open(RTelServer& aServer, const TDesC& aName);
	IMPORT_C void Close();
	IMPORT_C void Initialise(TRequestStatus& aStatus);

protected:
	IMPORT_C virtual void ConstructL();
	IMPORT_C virtual void Destruct();
};

class RMobilePhone : public RPhone {
public:
	enum TMobilePhoneRegistrationStatus {
		ERegistrationUnknown,
		ENotRegisteredNoService,
		ENotRegisteredEmergencyOnly,
		ENotRegisteredSearching
	};
	typedef TBuf<15> TMobilePhoneSubscriberId;
	IMPORT_C RMobilePhone();
	IMPORT_C void GetSubscriberId(TRequestStatus& aStatus, TMobilePhoneSubscriberId& aId) const;
	IMPORT_C void GetNetworkRegistrationStatus(TRequestStatus& aStatus, TMobilePhoneRegistrationStatus& aState) const;

private:
	CMobilePhonePtrHolder* iMmPtrHolder;
	IMPORT_C virtual void ConstructL();
	IMPORT_C virtual void Destruct();
};

struct TMobileAddress {
	TInt iTypeOfNumber;
	TInt iNumberPlan;
	TBuf<100> iTelNumber;
};

class RMobilePhoneStore : public RTelSubSessionBase {
public:
	class TMobilePhoneStoreInfoV1 {
	public:
		IMPORT_C TMobilePhoneStoreInfoV1();
		TInt iExtensionId;
		TInt iType;
		TInt iTotalEntries;
		TInt iUsedEntries;
		TUint32 iCaps;
		TBuf<32> iName;
	};
	IMPORT_C void Read(TRequestStatus& aStatus, TDes8& aEntry) const;
	IMPORT_C void Write(TRequestStatus& aStatus, TDes8& aEntry) const;
	IMPORT_C void Delete(TRequestStatus& aStatus, TInt aIndex) const;

protected:
	CMobilePhoneStorePtrHolder* iStorePtrHolder;
	IMPORT_C virtual void ConstructL();
	IMPORT_C virtual void Destruct();
};

class RMobileSmsMessaging : public RTelSubSessionBase {
public:
	IMPORT_C RMobileSmsMessaging();
	IMPORT_C TInt Open(RMobilePhone& aPhone);
	IMPORT_C void Close();
	IMPORT_C void GetMessageStoreInfo(TRequestStatus& aStatus, TInt aIndex, TDes8& aInfo) const;

private:
	CSmsMessagingPtrHolder* iSmsMessagingPtrHolder;
	IMPORT_C virtual void ConstructL();
	IMPORT_C virtual void Destruct();
};

class RMobileSmsStore : public RMobilePhoneStore {
public:
	enum TMobileSmsStoreStatus {
		EStoredMessageUnknownStatus,
		EStoredMessageUnread,
		EStoredMessageRead,
		EStoredMessageUnsent,
		EStoredMessageSent
	};
	class TMobileGsmSmsEntryV1 {
	public:
		IMPORT_C TMobileGsmSmsEntryV1();
		TInt iExtensionId;
		TInt iIndex;
		TMobileSmsStoreStatus iMsgStatus;
		TMobileAddress iServiceCentre;
		TBuf8<165> iMsgData;
	};
	IMPORT_C RMobileSmsStore();
	IMPORT_C TInt Open(RMobileSmsMessaging& aMessaging, const TDesC& aName);
	IMPORT_C void Close();

private:
	IMPORT_C virtual void ConstructL();
};

#endif
