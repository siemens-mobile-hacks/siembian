#ifndef __SIMCSP_H__
#define __SIMCSP_H__

const TInt KIsiCspSize = 64;

static TBool AppendIsiCsp(const TDesC8& aFile, TDes8& aReply) {
	if (aFile.Length() & 1)
		return EFalse;

	struct TCspGroup {
		TUint8 iCode;
		TUint8 iOffset;
		TUint8 iFirstBit;
		TUint8 iCount;
	};
	static const TCspGroup KGroups[] = {
		{0x01, 0, 3, 5},
		{0x02, 8, 3, 5},
		{0x03, 16, 5, 3},
		{0x04, 20, 5, 3},
		{0x05, 24, 1, 7},
		{0x06, 32, 7, 1},
		{0x07, 39, 7, 1},
		{0x08, 40, 0, 2},
		{0x08, 43, 4, 2},
		{0x08, 45, 7, 1},
		{0xC0, 48, 0, 1},
		{0xC0, 50, 2, 4},
		{0xC0, 55, 7, 1}
	};

	TBuf8<KIsiCspSize> fields;
	fields.FillZ(KIsiCspSize);
	TBool found = EFalse;
	for (TInt i = 0; i < aFile.Length(); i += 2) {
		for (TUint j = 0; j < sizeof(KGroups) / sizeof(KGroups[0]); ++j) {
			const TCspGroup& group = KGroups[j];
			if (aFile[i] != group.iCode)
				continue;
			found = ETrue;
			if (group.iCode == 0xC0)
				fields[0] = 1;
			for (TInt bit = 0; bit < group.iCount; ++bit)
				fields[4 + group.iOffset + bit] = (aFile[i + 1] >> (group.iFirstBit + bit)) & 1;
		}
	}
	if (found)
		aReply.Append(fields);
	return found;
}

#endif
