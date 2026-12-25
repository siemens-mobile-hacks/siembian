#include <kernel/kernel.h>
#include "simsms.h"

enum TSmsBlock {
	ESmsDeliver = 350,
	ESmsStatusReport = 351,
	ESmsSubmit = 352,
	ESmsAddress = 356,
	ESmsUserData = 357,
	ESmsValidity = 358
};

static TBool UsesSeptets(TUint8 aDcs) {
	if (aDcs < 0x20)
		return (aDcs & 0x0C) == 0 || (aDcs & 0x0C) == 0x0C;
	if (aDcs < 0x40)
		return EFalse;
	if (aDcs >= 0xF0)
		return !(aDcs & 4);
	return aDcs < 0xE0;
}

static TInt ValidityLength(TUint8 aFirstOctet) {
	TInt format = (aFirstOctet >> 3) & 3;
	if (!format)
		return 0;
	return format == 2 ? 1 : 7;
}

static TBool ValidTimestamp(const TDesC8& aData, TInt aOffset) {
	TInt fields[6];
	for (TInt i = 0; i < 6; ++i) {
		TUint8 value = aData[aOffset + i];
		TInt tens = value & 0x0F;
		TInt units = value >> 4;
		if (tens > 9 || units > 9)
			return EFalse;
		fields[i] = 10 * tens + units;
	}

	static const TUint8 KDays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
	TInt month = fields[1];
	if (month < 1 || month > 12)
		return EFalse;
	TInt days = KDays[month - 1];
	if (month == 2 && fields[0] % 4 == 0)
		++days;
	return fields[2] >= 1 && fields[2] <= days && fields[3] < 24 && fields[4] < 60 && fields[5] < 60;
}

static void AppendBlock(TDes8& aReply, TSmsBlock aType, TUint8 aAddressType, TInt aUnits, const TDesC8& aData) {
	TInt size = (8 + aData.Length() + 3) & ~3;
	aReply.Append(aType >> 8);
	aReply.Append(aType & 0xFF);
	aReply.Append(0);
	aReply.Append(size);
	aReply.Append(aAddressType);
	aReply.Append(0);
	aReply.Append(aUnits);
	aReply.Append(aData.Length());
	aReply.Append(aData);
	for (TInt i = 8 + aData.Length(); i < size; ++i)
		aReply.Append(0);
}

TBool AppendIsiSms(const TDesC8& aRecord, TDes8& aReply) {
	if (aRecord.Length() < 5 || aRecord[1] > 11)
		return EFalse;
	TInt start = 2 + aRecord[1];
	if (start + 3 > aRecord.Length())
		return EFalse;
	TPtrC8 sca = aRecord.Mid(1, aRecord[1] ? start - 1 : 0);
	TPtrC8 tpdu = aRecord.Mid(start);
	TInt mti = tpdu[0] & 3;
	TBool outgoing = (aRecord[0] & 4) != 0;
	if (mti == 3 || outgoing != (mti == 1))
		return EFalse;
	TSmsBlock type = mti == 0 ? ESmsDeliver : (mti == 1 ? ESmsSubmit : ESmsStatusReport);
	TInt offset = type == ESmsDeliver ? 1 : 2;
	if (tpdu[offset] > 20)
		return EFalse;
	TInt addressSize = 2 + (tpdu[offset] + 1) / 2;
	if (offset + addressSize > tpdu.Length())
		return EFalse;
	TPtrC8 address = tpdu.Mid(offset, addressSize);
	offset += addressSize;

	TInt units = 0;
	TInt octets = 0;
	TInt validity = 0;
	if (type == ESmsStatusReport) {
		if (offset + 15 > tpdu.Length() || !ValidTimestamp(tpdu, offset) || !ValidTimestamp(tpdu, offset + 7))
			return EFalse;
	} else {
		if (type == ESmsSubmit)
			validity = ValidityLength(tpdu[0]);
		TInt lengthOffset = offset + 2 + (type == ESmsDeliver ? 7 : validity);
		if (lengthOffset >= tpdu.Length())
			return EFalse;
		if (type == ESmsDeliver && !ValidTimestamp(tpdu, offset + 2))
			return EFalse;
		units = tpdu[lengthOffset];
		octets = UsesSeptets(tpdu[offset + 1]) ? (units * 7 + 7) / 8 : units;
		if (octets > 140 || lengthOffset + 1 + octets > tpdu.Length())
			return EFalse;
	}

	TInt block = aReply.Length();
	aReply.Append(type >> 8);
	aReply.Append(type & 0xFF);
	aReply.Append(0);
	aReply.Append(0);
	aReply.Append(tpdu[0]);
	if (type == ESmsStatusReport) {
		aReply.Append(tpdu[1]);
		aReply.Append(tpdu[offset + 14]);
		aReply.Append(0);
		aReply.Append(tpdu.Mid(offset, 7));
		aReply.Append(0);
		aReply.Append(tpdu.Mid(offset + 7, 7));
	} else {
		if (type == ESmsSubmit)
			aReply.Append(tpdu[1]);
		aReply.Append(tpdu.Mid(offset, 2));
		offset += 2;
		if (type == ESmsDeliver) {
			aReply.Append(0);
			aReply.Append(tpdu.Mid(offset, 7));
			offset += 7;
		} else {
			aReply.Append(0);
			aReply.Append(0);
			aReply.Append(0);
		}
	}
	aReply.Append(2 + (octets != 0) + (validity != 0));
	AppendBlock(aReply, ESmsAddress, 1, 0, address);
	AppendBlock(aReply, ESmsAddress, 2, 0, sca);
	if (octets)
		AppendBlock(aReply, ESmsUserData, 0, units, tpdu.Mid(offset + validity + 1, octets));
	if (validity)
		AppendBlock(aReply, ESmsValidity, 0, 0, tpdu.Mid(offset, validity));
	aReply[block + 3] = aReply.Length() - block;
	return ETrue;
}

TBool DecodeIsiSms(TUint8 aStatus, const TDesC8& aBlock, TDes8& aRecord) {
	if (aBlock.Length() < 12)
		return EFalse;
	TInt declared = (aBlock[2] << 8) | aBlock[3];
	TInt type = (aBlock[0] << 8) | aBlock[1];
	TInt mti = aBlock[4] & 3;
	TInt header;
	if (type == ESmsSubmit && mti == 1 && (aStatus == 5 || aStatus == 7)) {
		header = 12;
	} else if (type == ESmsDeliver && mti == 0 && (aStatus == 1 || aStatus == 3)) {
		header = 16;
	} else if (type == ESmsStatusReport && mti == 2 && (aStatus == 1 || aStatus == 3)) {
		header = 24;
	} else {
		return EFalse;
	}
	if (aBlock.Length() < header)
		return EFalse;

	if (type != ESmsSubmit && !ValidTimestamp(aBlock, 8))
		return EFalse;
	if (type == ESmsStatusReport && !ValidTimestamp(aBlock, 16))
		return EFalse;

	TPtrC8 address;
	TPtrC8 sca;
	TPtrC8 data;
	TPtrC8 validity;
	TInt units = 0;
	TInt offset = header;
	TInt total = header;
	for (TInt i = 0; i < aBlock[header - 1]; ++i) {
		if (aBlock.Length() - offset < 8)
			return EFalse;
		TPtrC8 block = aBlock.Mid(offset);
		TInt id = (block[0] << 8) | block[1];
		TInt size = (block[2] << 8) | block[3];
		TInt length = block[7];
		if (size != ((8 + length + 3) & ~3) || 8 + length > block.Length())
			return EFalse;
		TPtrC8 value = block.Mid(8, length);
		if (!length) {
			if (id != ESmsAddress || block[4] != 2 || sca.Length())
				return EFalse;
			_LIT8(KEmptySca, "\x00");
			sca.Set(KEmptySca);
		} else if (id == ESmsAddress && block[4] == 1 && !address.Length()) {
			if (value[0] > 20 || length != 2 + (value[0] + 1) / 2)
				return EFalse;
			address.Set(value);
		} else if (id == ESmsAddress && block[4] == 2 && !sca.Length()) {
			if (value[0] > 11 || length != 1 + value[0])
				return EFalse;
			sca.Set(value);
		} else if (id == ESmsUserData && type != ESmsStatusReport && !data.Length()) {
			units = block[6];
			TUint8 dcs = aBlock[type == ESmsSubmit ? 7 : 6];
			TInt octets = UsesSeptets(dcs) ? (units * 7 + 7) / 8 : units;
			if (length != octets || octets > 140)
				return EFalse;
			data.Set(value);
		} else if (id == ESmsValidity && type == ESmsSubmit && !validity.Length()) {
			validity.Set(value);
		} else {
			return EFalse;
		}
		total += size;
		// Nokia's TSY counts the padding of an SMS-SUBMIT in the sizes, but does not send it.
		TInt end = Min(offset + size, aBlock.Length());
		offset += 8 + length;
		while (offset < end && !aBlock[offset])
			++offset;
	}
	if (total != declared || offset != aBlock.Length() || !address.Length() || !sca.Length())
		return EFalse;
	if (type == ESmsSubmit && validity.Length() != ValidityLength(aBlock[4]))
		return EFalse;

	TInt fixed = type == ESmsDeliver ? 12 : (type == ESmsSubmit ? 6 : 18);
	TInt size = fixed + sca.Length() + address.Length() + validity.Length() + data.Length();
	if (size > aRecord.MaxLength())
		return EFalse;
	aRecord.Zero();
	aRecord.Append(aStatus);
	aRecord.Append(sca);
	aRecord.Append(aBlock[4]);
	if (type != ESmsDeliver) {
		TBool unsent = type == ESmsSubmit && aStatus == 7;
		aRecord.Append(unsent ? 0xFF : aBlock[5]);
	}
	aRecord.Append(address);
	if (type == ESmsStatusReport) {
		aRecord.Append(aBlock.Mid(8, 7));
		aRecord.Append(aBlock.Mid(16, 7));
		aRecord.Append(aBlock[6]);
	} else {
		aRecord.Append(aBlock.Mid(type == ESmsSubmit ? 6 : 5, 2));
		if (type == ESmsDeliver) {
			aRecord.Append(aBlock.Mid(8, 7));
		} else {
			aRecord.Append(validity);
		}
		aRecord.Append(units);
		aRecord.Append(data);
	}
	while (aRecord.Length() < aRecord.MaxLength())
		aRecord.Append(0xFF);
	return ETrue;
}
