#include "simalpha.h"

static TUint16 GsmCharacter(TUint8 aCode) {
	static const TUint16 KControl[] = {
		'@', 0xA3, '$', 0xA5, 0xE8, 0xE9, 0xF9, 0xEC,
		0xF2, 0xC7, 10, 0xD8, 0xF8, 13, 0xC5, 0xE5,
		0x394, '_', 0x3A6, 0x393, 0x39B, 0x3A9, 0x3A0, 0x3A8,
		0x3A3, 0x398, 0x39E, 0, 0xC6, 0xE6, 0xDF, 0xC9
	};
	static const TUint16 KUpper[] = {0xC4, 0xD6, 0xD1, 0xDC, 0xA7, 0xBF};
	static const TUint16 KLower[] = {0xE4, 0xF6, 0xF1, 0xFC, 0xE0};
	if (aCode < 32)
		return KControl[aCode];
	if (aCode == 0x24)
		return 0xA4;
	if (aCode == 0x40)
		return 0xA1;
	if (aCode >= 0x5B && aCode <= 0x60)
		return KUpper[aCode - 0x5B];
	if (aCode >= 0x7B)
		return KLower[aCode - 0x7B];
	return aCode;
}

static TUint16 GsmExtension(TUint8 aCode) {
	switch (aCode) {
		case 0x0A: return 12;
		case 0x14: return '^';
		case 0x28: return '{';
		case 0x29: return '}';
		case 0x2F: return '\\';
		case 0x3C: return '[';
		case 0x3D: return '~';
		case 0x3E: return ']';
		case 0x40: return '|';
		case 0x65: return 0x20AC;
	}
	return 0;
}

TInt TSimAlpha::DecodeName(const TDesC8& aName) {
	iNameLength = 0;
	TInt end = aName.Length();
	if (!end)
		return KErrNone;
	TInt pos = 0;
	TInt base = 0;
	TBool compressed = aName[0] == 0x81 || aName[0] == 0x82;
	if (compressed) {
		pos = aName[0] == 0x81 ? 3 : 4;
		if (end < pos || aName[1] > end - pos)
			return KErrCorrupt;
		end = pos + aName[1];
		base = pos == 3 ? aName[2] << 7 : (aName[2] << 8) | aName[3];
	} else if (aName[0] == 0x80) {
		pos = 1;
	}

	while (pos < end) {
		TUint8 code = aName[pos++];
		TInt ch;
		if (aName[0] == 0x80) {
			if (code == 0xFF && (pos == end || aName[pos] == 0xFF))
				break;
			if (pos == end)
				return KErrCorrupt;
			ch = (code << 8) | aName[pos++];
		} else if (compressed && (code & 0x80)) {
			ch = base + (code & 0x7F);
		} else if (code == 0xFF) {
			break;
		} else if (code == 0x1B) {
			if (pos == end)
				return KErrCorrupt;
			ch = GsmExtension(aName[pos++]);
		} else {
			if (code >= 0x80)
				return KErrCorrupt;
			ch = GsmCharacter(code);
		}
		if (!ch || ch >= 0xFFFE || (ch >= 0xD800 && ch <= 0xDFFF))
			return KErrCorrupt;
		iName[iNameLength++] = ch;
	}
	return KErrNone;
}

TInt TSimAlpha::EncodeName(TDes8& aName) const {
	if (iNameLength > aName.Length())
		return KErrOverflow;
	TInt pos = 0;
	for (TInt i = 0; i < iNameLength; ++i) {
		TUint16 ch = iName[i];
		TInt code = 0;
		while (code < 128 && GsmCharacter(code) != ch)
			++code;
		if (code == 128) {
			code = 0;
			while (code < 128 && GsmExtension(code) != ch)
				++code;
			if (code == 128) {
				if (1 + 2 * iNameLength > aName.Length())
					return KErrOverflow;
				aName.Fill(0xFF);
				aName[0] = 0x80;
				for (TInt j = 0; j < iNameLength; ++j) {
					aName[1 + 2 * j] = iName[j] >> 8;
					aName[2 + 2 * j] = iName[j] & 0xFF;
				}
				return KErrNone;
			}
			if (pos == aName.Length())
				return KErrOverflow;
			aName[pos++] = 0x1B;
		}
		if (pos == aName.Length())
			return KErrOverflow;
		aName[pos++] = code;
	}
	return KErrNone;
}
