#include "simsmsp.h"

struct TSmspFields {
	TUint8 iAbsent;
	TUint8 iDestination[12];
	TUint8 iCentre[12];
	TUint8 iProtocol;
	TUint8 iCoding;
	TUint8 iValidity;
};

__ASSERT_COMPILE(sizeof(TSmspFields) == 28);

TInt TSimSmsParameters::Select(TSimCard& aCard) {
	if (!aCard.ServiceActive(ESmspService))
		return KErrNotFound;
	TInt count = aCard.SelectRecords(ESmsp);
	if (count > 0 && aCard.RecordSize() < TInt(sizeof(TSmspFields)))
		return KErrCorrupt;
	return count;
}

TInt TSimSmsParameters::Read(TSimCard& aCard, TInt aIndex) {
	TBuf8<255> record;
	TInt r = aCard.ReadRecord(aIndex, record);
	if (r != KErrNone)
		return r;
	TInt offset = record.Length() - sizeof(TSmspFields);
	r = DecodeName(record.Left(offset));
	if (r != KErrNone)
		return r;
	TSmspFields fields;
	memcpy(&fields, &record[offset], sizeof(fields));
	record.FillZ();
	iAbsent = fields.iAbsent;
	iProtocol = fields.iProtocol;
	iCoding = fields.iCoding;
	iValidity = fields.iValidity;
	if (!(iAbsent & ESmspDestination)) {
		TInt digits = fields.iDestination[0];
		if (!digits || digits > 20)
			return KErrCorrupt;
		iDestination.Copy(fields.iDestination, 2 + (digits + 1) / 2);
	}
	if (!(iAbsent & ESmspCentre)) {
		TInt length = fields.iCentre[0];
		if (length < 2 || length > 11)
			return KErrCorrupt;
		iCentre.Copy(fields.iCentre, 1 + length);
	}
	return KErrNone;
}

TInt TSimSmsParameters::Write(TSimCard& aCard, TInt aIndex) const {
	if (iAbsent & ESmspDestination) {
		if (iDestination.Length())
			return KErrArgument;
	} else if (iDestination.Length() < 3 || iDestination.Length() != 2 + (iDestination[0] + 1) / 2) {
		return KErrArgument;
	}
	if (iAbsent & ESmspCentre) {
		if (iCentre.Length())
			return KErrArgument;
	} else if (iCentre.Length() < 3 || iCentre.Length() != 1 + iCentre[0]) {
		return KErrArgument;
	}
	TBuf8<255> record;
	TInt offset = aCard.RecordSize() - sizeof(TSmspFields);
	record.Fill(0xFF, offset);
	TInt r = EncodeName(record);
	if (r != KErrNone)
		return r;
	TSmspFields fields;
	memset(&fields, 0xFF, sizeof(fields));
	fields.iAbsent = iAbsent | 0xE0;
	memcpy(fields.iDestination, iDestination.Ptr(), iDestination.Length());
	memcpy(fields.iCentre, iCentre.Ptr(), iCentre.Length());
	if (!(iAbsent & ESmspProtocol))
		fields.iProtocol = iProtocol;
	if (!(iAbsent & ESmspCoding))
		fields.iCoding = iCoding;
	if (!(iAbsent & ESmspValidity))
		fields.iValidity = iValidity;
	record.Append(reinterpret_cast<const TUint8*>(&fields), sizeof(fields));
	r = aCard.UpdateRecord(aIndex, record);
	record.FillZ();
	return r;
}
