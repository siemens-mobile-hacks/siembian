#ifndef __MMFCONTROLLER_H__
#define __MMFCONTROLLER_H__

#include <e32base.h>
#include "mmfevent.h"

// The part of the multimedia controller framework that Simba uses. The names and the layout follow mmfcontroller.h.
class TMMFMessage {
public:
	void Complete(TInt aResult) {
		iMessage.Complete(aResult);
		iCompleted = ETrue;
	}

	RMessagePtr2 iMessage;
	TInt iFunction;
	TInt iPadding[6];
	TUid iInterface;
	TInt iHandle;
	TInt iReserved[3];
	TBool iCompleted;
};

__ASSERT_COMPILE(sizeof(TMMFMessage) == 56);

class MAsyncEventHandler {
public:
	virtual TInt SendEventToClient(const TMMFEvent& aEvent) = 0;
};

// The pure virtual functions of a controller plugin follow HandleRequestL in the class that implements them.
class CMMFController : public CBase {
public:
	IMPORT_C ~CMMFController();
	IMPORT_C virtual void HandleRequestL(TMMFMessage& aMessage);

	TAny* iMetaData;
	TUid iDestructorKey;
	MAsyncEventHandler* iEventHandler;
	TAny* iObjects;
	TAny* iParsers;

protected:
	IMPORT_C TInt DoSendEventToClient(const TMMFEvent& aEvent);
};

__ASSERT_COMPILE(sizeof(CMMFController) == 24);

class CMMFDataBuffer : public CBase {
public:
	IMPORT_C static CMMFDataBuffer* NewL(TInt aBytes);
	virtual void SetStatus(TInt aStatus) = 0;
	virtual TUint BufferSize() const = 0;
	virtual void SetPosition(TUint aPosition) = 0;
	virtual TUint Position() const = 0;
	virtual TInt RequestSize() const = 0;
	virtual TDes8& Data() = 0;
};

#endif
