#include <kernel/kernel.h>
#include <display_frame.h>

// The display channel of the S60 3rd Edition user side: r_display.dll (class CDisplayDriver) opens it as the logical
// device "DisplayDriver" from d_display.ldd; the screen driver ScDv.dll builds a screen device for each colour mode it
// reports and draws into the frame buffer of the display extension (DisplayFrame), which refreshes the panel by
// itself. The requests are those of r_display.dll and d_display.ldd of the Nokia N73 (RM-133 v4.0839.42); the ones
// this channel does not take, partial display, panel test, TV-out, posting and direct screen bitmaps, fail with
// KErrNotSupported, as the N73's driver answers for what its panel lacks.
_LIT(KDisplayDriverName, "DisplayDriver");
const TInt KDisplayVersionMajor = 1;
const TInt KDisplayVersionMinor = 1;
const TInt KDisplayBuildRm170 = 1063;
const TInt KDisplayVersionBuild = 1071;

enum TDisplayControl {
	EDisplayUpdateScreen = 8,
	EDisplayUpdateRect = 9,
	EDisplaySetScreen = 10,
	EDisplayGetInfo = 11,
	EDisplayGetRotationRm170 = 25,
	EDisplayGetRotation = 26,
	EDisplayGetScanLineBytes = 31,
	EDisplayCancelEvents = 36,
	EDisplayFreezeUpdates = 0x2B,
	EDisplayUnfreezeUpdates = 0x2C,
	EDisplayFrozenUpdates = 0x2D
};

// Asynchronous requests; their arguments are an array in the client's memory
enum TDisplayRequest {
	EDisplayNotifyEvent = 0x23,
	EDisplaySetColourMode = 0x8002,
	EDisplaySetRotation = 0x8003
};

// The colour modes of EDisplaySetColourMode, as r_display.dll numbers them
enum TDisplayColourMode {
	EColourMode64K = 0,
	EColourMode16MU = 1
};

enum TDisplayInfoWord {
	EInfoPresent = 0,
	EInfoHeight = 6,
	EInfoWidth = 7,
	EInfoColour64KRm170 = 12,
	EInfoColour64K = 13,
	EInfoConstant20 = 20,
	EInfoConstant21 = 21,
	EInfoWordsRm170 = 0x58 / 4,
	EInfoWords = 0x5C / 4
};

class DDisplayDevice : public DLogicalDevice {
public:
	DDisplayDevice();
	virtual TInt Install();
	virtual void GetCaps(TDes8& aDes) const;
	virtual TInt Create(DLogicalChannelBase*& aChannel);
};

class DDisplayChannel : public DLogicalChannelBase {
public:
	virtual ~DDisplayChannel();
	virtual TInt DoCreate(TInt aUnit, const TDesC8* aInfo, const TVersion& aVer);
	virtual TInt Request(TInt aReqNo, TAny* a1, TAny* a2);
private:
	TInt Control(TInt aFunction, TAny* a1);
	TInt StartRequest(TInt aFunction, TRequestStatus* aStatus, TAny* aArgs);
	TInt GetInfo(TAny* aInfo);
	void CompleteEvent(TInt aReason);
private:
	DThread* iClient;
	TRequestStatus* iEventStatus;
	TBool iFrozen;
	TInt iFrozenUpdates;
	TBool iRm170;
};

DDisplayDevice::DDisplayDevice() {
	iVersion = TVersion(KDisplayVersionMajor, KDisplayVersionMinor, KDisplayVersionBuild);
}

TInt DDisplayDevice::Install() {
	return SetName(&KDisplayDriverName);
}

void DDisplayDevice::GetCaps(TDes8& /*aDes*/) const {
}

TInt DDisplayDevice::Create(DLogicalChannelBase*& aChannel) {
	aChannel = new DDisplayChannel;
	return aChannel != NULL ? KErrNone : KErrNoMemory;
}

DDisplayChannel::~DDisplayChannel() {
	CompleteEvent(KErrCancel);
}

TInt DDisplayChannel::DoCreate(TInt, const TDesC8*, const TVersion& aVer) {
	if (aVer.iMajor != KDisplayVersionMajor || aVer.iMinor != KDisplayVersionMinor)
		return KErrNotSupported;
	if (aVer.iBuild != KDisplayVersionBuild && aVer.iBuild != KDisplayBuildRm170)
		return KErrNotSupported;
	iRm170 = aVer.iBuild == KDisplayBuildRm170;
	return KErrNone;
}

TInt DDisplayChannel::Request(TInt aReqNo, TAny* a1, TAny* a2) {
	if (aReqNo == KMaxTInt) {
		CompleteEvent(KErrCancel);
		return KErrNone;
	}
	if (aReqNo >= 0)
		return Control(aReqNo, a1);
	TRequestStatus* status = static_cast<TRequestStatus*>(a1);
	TInt function = ~aReqNo;
	TInt r = StartRequest(function, status, a2);
	if (r != KErrNone || function != EDisplayNotifyEvent)
		Kern::RequestComplete(status, r);
	return KErrNone;
}

TInt DDisplayChannel::Control(TInt aFunction, TAny* a1) {
	switch (aFunction) {
		case EDisplayUpdateScreen:
		case EDisplayUpdateRect:
			if (iFrozen)
				++iFrozenUpdates;
			return KErrNone;
		case EDisplaySetScreen:
			return reinterpret_cast<TInt>(a1) == 0 ? KErrNone : KErrNotSupported;
		case EDisplayGetInfo:
			return GetInfo(a1);
		case EDisplayGetRotationRm170:
		case EDisplayGetRotation: {
			if (aFunction != (iRm170 ? EDisplayGetRotationRm170 : EDisplayGetRotation))
				return KErrNotSupported;
			TInt rotation = 0;
			kumemput32(a1, &rotation, sizeof(rotation));
			return KErrNone;
		}
		case EDisplayGetScanLineBytes: {
			TVideoInfoV01 frame;
			DisplayFrame::GetInfo(frame);
			kumemput32(a1, &frame.iOffsetBetweenLines, sizeof(frame.iOffsetBetweenLines));
			return KErrNone;
		}
		case EDisplayCancelEvents:
			CompleteEvent(KErrCancel);
			return KErrNone;
		case EDisplayFreezeUpdates:
			iFrozen = ETrue;
			return KErrNone;
		case EDisplayUnfreezeUpdates:
			iFrozen = EFalse;
			return KErrNone;
		case EDisplayFrozenUpdates:
			return iFrozenUpdates;
		default:
			Kern::Printf("DisplayDriver: control %d not supported", aFunction);
			return KErrNotSupported;
	}
}

// An event notification stays pending until it is cancelled, as on the N73: this display raises no events
TInt DDisplayChannel::StartRequest(TInt aFunction, TRequestStatus* aStatus, TAny* aArgs) {
	TAny* args[2];
	kumemget32(args, aArgs, sizeof(args));
	TInt argument = reinterpret_cast<TInt>(args[0]);
	switch (aFunction) {
		case EDisplayNotifyEvent:
			CompleteEvent(KErrCancel);
			iClient = &Kern::CurrentThread();
			iEventStatus = aStatus;
			return KErrNone;
		case EDisplaySetColourMode:
			return argument == EColourMode64K ? KErrNone : KErrNotSupported;
		case EDisplaySetRotation:
			return argument == 0 ? KErrNone : KErrNotSupported;
		default:
			Kern::Printf("DisplayDriver: request %d not supported", aFunction);
			return KErrNotSupported;
	}
}

TInt DDisplayChannel::GetInfo(TAny* aInfo) {
	TVideoInfoV01 frame;
	DisplayFrame::GetInfo(frame);
	TUint32 info[EInfoWords];
	memclr(info, sizeof(info));
	info[EInfoPresent] = 1;
	info[EInfoHeight] = frame.iSizeInPixels.iHeight;
	info[EInfoWidth] = frame.iSizeInPixels.iWidth;
	info[iRm170 ? EInfoColour64KRm170 : EInfoColour64K] = 1;
	info[EInfoConstant20] = 1;
	info[EInfoConstant21] = 1;
	TInt words = iRm170 ? EInfoWordsRm170 : EInfoWords;
	kumemput32(aInfo, info, words * sizeof(TUint32));
	return KErrNone;
}

void DDisplayChannel::CompleteEvent(TInt aReason) {
	if (iEventStatus != NULL)
		Kern::RequestComplete(iClient, iEventStatus, aReason);
}

DECLARE_STANDARD_LDD() {
	return new DDisplayDevice;
}
