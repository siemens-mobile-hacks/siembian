#include <kernel/kernel.h>
#include "simadn.h"

const TInt KExtRecordSize = 13;

enum TExtensionState {
	EExtEmpty,
	EExtOrphan,
	EExtReferenced
};

static TInt SelectExtensions(TSimCard& aCard, TSimFile aFile) {
	TBool fdn = aFile == EFdn;
	if (!aCard.ServiceActive(fdn ? 11 : 10))
		return KErrNotFound;
	TInt count = aCard.SelectRecords(fdn ? EExt2 : EExt1);
	if (count > 0 && aCard.RecordSize() != KExtRecordSize)
		return KErrCorrupt;
	return count;
}

TInt TSimContactLimits::Read(TSimCard& aCard, TSimFile aFile) {
	iCount = 0;
	TInt count = aCard.SelectRecords(aFile);
	if (count == KErrNotFound)
		return KErrNone;
	if (count < 0)
		return count;
	iNameLength = aCard.RecordSize() - KAdnFooterSize;
	if (iNameLength < 0)
		return KErrCorrupt;

	TInt extensions = SelectExtensions(aCard, aFile);
	if (extensions < 0 && extensions != KErrNotFound)
		return extensions;
	iCount = count;
	iDigits = KAdnDigits;
	if (extensions > 0)
		iDigits = Min(KAdnMaxNumber, KAdnDigits + KExtDigits * extensions);
	return KErrNone;
}

TInt TSimContact::AppendDigits(const TDesC8& aDigits, TBool aAdn) {
	const char* digits = aAdn ? "0123456789*#pwe" : "0123456789*#p?e";
	for (TInt i = 0; i < aDigits.Length() * 2; ++i) {
		TUint8 value = aDigits[i / 2];
		TInt digit = (i & 1) ? value >> 4 : value & 15;
		if (digit == 15)
			return i == aDigits.Length() * 2 - 1 ? KErrNone : KErrCorrupt;
		if (iNumberLength == KAdnMaxNumber)
			return KErrOverflow;
		iNumber[iNumberLength++] = digits[digit];
	}
	return KErrNone;
}

TInt TSimContact::Read(TSimCard& aCard, TSimFile aFile, TInt aIndex) {
	iNumberLength = 0;
	TBuf8<255> record;
	TInt r = aCard.ReadRecord(aIndex, record);
	if (r != KErrNone)
		return r;
	TInt offset = record.Length() - KAdnFooterSize;
	if (offset < 0)
		return KErrCorrupt;
	r = DecodeName(record.Left(offset));
	if (r != KErrNone)
		return r;

	TInt length = record[offset];
	if (length != 0xFF && length > 1) {
		if (length > 11)
			return KErrCorrupt;
		if ((record[offset + 1] & 0x70) == 0x10)
			iNumber[iNumberLength++] = '+';
		r = AppendDigits(record.Mid(offset + 2, length - 1), aFile == EAdn);
		if (r != KErrNone)
			return r;
	}
	TUint8 next = record[offset + 13];
	record.FillZ();
	if (!iNameLength && !iNumberLength)
		return KErrNotFound;
	if (next == 0xFF)
		return KErrNone;

	TInt count = SelectExtensions(aCard, aFile);
	if (count == KErrNotFound)
		return KErrCorrupt;
	if (count < 0)
		return count;
	TUint8 visited[32] = {};
	TInt subaddresses = 0;
	while (next != 0xFF) {
		if (!next || next > count)
			return KErrCorrupt;
		TUint8 mask = 1 << (next % 8);
		if (visited[next / 8] & mask)
			return KErrCorrupt;
		visited[next / 8] |= mask;
		r = aCard.ReadRecord(next, record);
		if (r != KErrNone)
			return r;
		if (record[0] == 2) {
			if (!record[1] || record[1] > KExtDigits / 2 || length < 2 || length > 11 || subaddresses)
				return KErrCorrupt;
			r = AppendDigits(record.Mid(2, record[1]), aFile == EAdn);
			if (r != KErrNone)
				return r;
		} else if (record[0] == 1) {
			if (++subaddresses > 2)
				return KErrCorrupt;
		} else {
			return KErrCorrupt;
		}
		next = record[12];
		record.FillZ();
	}
	return KErrNone;
}

TInt TSimContact::EncodeAdn(TSimFile aBook, TDes8& aRecord, TDes8& aExtra) const {
	TInt offset = aRecord.Length() - KAdnFooterSize;
	TPtr8 name(&aRecord[0], offset, offset);
	TInt r = EncodeName(name);
	if (r != KErrNone)
		return r;
	if (!iNumberLength)
		return iNameLength && aBook == EAdn ? KErrNone : KErrArgument;
	TInt start = iNumber[0] == '+' ? 1 : 0;
	TInt length = iNumberLength - start;
	if (!length)
		return KErrArgument;
	TInt bytes = (length + 1) / 2;
	aRecord[offset] = 1 + Min(bytes, KAdnDigits / 2);
	if (bytes > KAdnDigits / 2)
		aExtra.SetLength(bytes - KAdnDigits / 2);
	aRecord[offset + 1] = start ? 0x91 : 0x81;
	const char* digits = aBook == EFdn ? "0123456789*#p?e" : "0123456789*#pwe";
	for (TInt i = 0; i < length; ++i) {
		TInt value = 0;
		while (digits[value] && digits[value] != iNumber[start + i])
			++value;
		if (!digits[value])
			return KErrArgument;
		TUint8& byte = i < KAdnDigits ? aRecord[offset + 2 + i / 2] : aExtra[(i - KAdnDigits) / 2];
		if (i & 1)
			byte = (byte & 15) | (value << 4);
		else
			byte = 0xF0 | value;
	}
	return KErrNone;
}

static TBool IsFreeRecord(const TDesC8& aRecord) {
	for (TInt i = 0; i < aRecord.Length(); ++i) {
		if (aRecord[i] != 0xFF)
			return EFalse;
	}
	return ETrue;
}

void TSimAdnUpdate::Reset() {
	iRecord.FillZ();
	iRecord.Zero();
	iExtra.FillZ();
	iExtra.Zero();
	iIndex = 0;
}

TInt TSimAdnUpdate::Start(TSimCard& aCard, TSimFile aBook, TInt aIndex, TSimAdnOperation aOperation, const TSimContact& aContact) {
	TInt r = aCard.ReadRecord(aIndex, iRecord);
	if (r != KErrNone)
		return r;
	TInt offset = iRecord.Length() - KAdnFooterSize;
	if (offset < 0)
		return KErrCorrupt;
	if (aOperation == EAdnCreate && !IsFreeRecord(iRecord))
		return KErrAlreadyExists;
	if (aOperation == EAdnClear && IsFreeRecord(iRecord))
		return KErrNone;
	if (aOperation != EAdnClear && iRecord[offset + 12] != 0xFF)
		return KErrNotSupported;
	iRecord.Fill(0xFF);
	if (aOperation == EAdnCreate || aOperation == EAdnReplace) {
		r = aContact.EncodeAdn(aBook, iRecord, iExtra);
		if (r != KErrNone)
			return r;
	}
	if (!iExtra.Length())
		return aCard.UpdateRecord(aIndex, iRecord);

	iBook = aBook;
	iCount = SelectExtensions(aCard, iBook);
	if (iCount < 0)
		return iCount;
	if (iExtra.Length() > iCount * (KExtDigits / 2))
		return KErrDiskFull;
	iFile = iBook == EFdn ? EExt2 : EExt1;
	iIndex = 1;
	return KRequestPending;
}

TInt TSimAdnUpdate::Continue(TSimCard& aCard, TInt aIndex) {
	TInt count = aCard.SelectRecords(iFile);
	if (count < 0 && (count != KErrNotFound || (iFile != EMsisdn && iFile != ELnd)))
		return count;
	if (count > 0) {
		TBuf8<255> record;
		TInt r = aCard.ReadRecord(iIndex, record);
		if (r != KErrNone)
			return r;
		if (iFile == EExt1 || iFile == EExt2) {
			if (record.Length() != KExtRecordSize || count != iCount)
				return KErrCorrupt;
			iNext[iIndex] = record[12];
			iState[iIndex] = IsFreeRecord(record) ? EExtEmpty : EExtOrphan;
		} else {
			if (record.Length() < KAdnFooterSize)
				return KErrCorrupt;
			TUint8 next = record[record.Length() - 1];
			while (next && next <= iCount && iState[next] != EExtReferenced) {
				iState[next] = EExtReferenced;
				next = iNext[next];
			}
		}
		record.FillZ();
		if (++iIndex <= count)
			return KRequestPending;
	}

	iIndex = 1;
	switch (iFile) {
		case EExt2:
		case EExt1:
			iFile = iBook;
			break;
		case EAdn:
			iFile = EMsisdn;
			break;
		case EMsisdn:
			iFile = ELnd;
			break;
		case EFdn:
		case ELnd:
			return Commit(aCard, aIndex);
		default:
			return KErrCorrupt;
	}
	return KRequestPending;
}

TInt TSimAdnUpdate::Commit(TSimCard& aCard, TInt aIndex) {
	const TInt KBytes = KExtDigits / 2;
	TUint8 slots[(KAdnMaxNumber - KAdnDigits + KExtDigits - 1) / KExtDigits];
	TInt needed = (iExtra.Length() + KBytes - 1) / KBytes;
	TInt found = 0;
	for (TInt state = EExtEmpty; state <= EExtOrphan && found < needed; ++state) {
		for (TInt i = 1; i <= iCount && found < needed; ++i) {
			if (iState[i] == state)
				slots[found++] = i;
		}
	}
	if (found < needed)
		return KErrDiskFull;

	TInt count = SelectExtensions(aCard, iBook);
	if (count != iCount)
		return count < 0 ? count : KErrCorrupt;
	TUint8 next = 0xFF;
	for (TInt i = needed - 1; i >= 0; --i) {
		TBuf8<KExtRecordSize> record;
		record.Fill(0xFF, KExtRecordSize);
		record[0] = 2;
		record[1] = Min(KBytes, iExtra.Length() - i * KBytes);
		memcpy(&record[2], &iExtra[i * KBytes], record[1]);
		record[12] = next;
		TInt r = aCard.UpdateRecord(slots[i], record);
		record.FillZ();
		if (r != KErrNone)
			return r;
		next = slots[i];
	}
	count = aCard.SelectRecords(iBook);
	if (count < 0)
		return count;
	iRecord[iRecord.Length() - 1] = next;
	return aCard.UpdateRecord(aIndex, iRecord);
}
