#include "jpeg.h"

static const TUint8 KZigZag[64] = {
	0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5,
	12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21, 28,
	35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
	58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63
};

static const TUint8 KQuantizer[64] = {
	16, 11, 10, 16, 24, 40, 51, 61, 12, 12, 14, 19, 26, 58, 60, 55,
	14, 13, 16, 24, 40, 57, 69, 56, 14, 17, 22, 29, 51, 87, 80, 62,
	18, 22, 37, 56, 68, 109, 103, 77, 24, 35, 55, 64, 81, 104, 113, 92,
	49, 64, 78, 87, 103, 121, 120, 101, 72, 92, 95, 98, 112, 100, 103, 99
};

static const TInt16 KCosineQ10[8][8] = {
	{ 362, 362, 362, 362, 362, 362, 362, 362 },
	{ 502, 426, 284, 100, -100, -284, -426, -502 },
	{ 473, 196, -196, -473, -473, -196, 196, 473 },
	{ 426, -100, -502, -284, 284, 502, 100, -426 },
	{ 362, -362, -362, 362, 362, -362, -362, 362 },
	{ 284, -502, 100, 426, -426, -100, 502, -284 },
	{ 196, -473, 473, -196, -196, 473, -473, 196 },
	{ 100, -284, 426, -502, 502, -426, 284, -100 },
};

class CJpegEncoder : public CBase {
public:
	~CJpegEncoder() {
		delete iBuffer;
	}
	HBufC8* EncodeL(const TDesC8& aI420, TSize aSize, TInt aQuality);
private:
	void ByteL(TUint8 aByte);
	void WordL(TUint16 aValue);
	void BitsL(TUint aValue, TInt aCount);
	void CoefficientL(TInt aValue, TInt aRun);
	void BlockL(const TUint8* aSource, TInt aStride, TInt aComponent);
	void HeaderL(TSize aSize);
	HBufC8* iBuffer;
	TInt iBytes;
	TUint iBits;
	TInt iPending;
	TInt iPrevious[3];
	TUint8 iQuant[64];
};

void CJpegEncoder::ByteL(TUint8 aByte) {
	if (iBytes == iBuffer->Des().MaxLength()) {
		iBuffer->Des().SetLength(iBytes);
		iBuffer = iBuffer->ReAllocL(iBytes + 32768);
	}
	const_cast<TUint8*>(iBuffer->Ptr())[iBytes++] = aByte;
}

void CJpegEncoder::WordL(TUint16 aValue) {
	ByteL(aValue >> 8);
	ByteL(aValue);
}

void CJpegEncoder::BitsL(TUint aValue, TInt aCount) {
	iBits = (iBits << aCount) | (aValue & ((1u << aCount) - 1));
	iPending += aCount;
	while (iPending >= 8) {
		iPending -= 8;
		TUint8 byte = iBits >> iPending;
		ByteL(byte);
		if (byte == 0xff)
			ByteL(0);
	}
}

void CJpegEncoder::CoefficientL(TInt aValue, TInt aRun) {
	TInt size = 0;
	for (TInt v = Abs(aValue); v; v >>= 1)
		++size;
	if (aRun < 0) {
		BitsL(size, 4);
	} else {
		while (aRun >= 16) {
			BitsL(64, 8);
			aRun -= 16;
		}
		BitsL(64 + aRun * 10 + size, 8);
	}
	BitsL(aValue < 0 ? aValue - 1 : aValue, size);
}

void CJpegEncoder::BlockL(const TUint8* aSource, TInt aStride, TInt aComponent) {
	TInt rows[8][8];
	for (TInt y = 0; y < 8; ++y) {
		for (TInt u = 0; u < 8; ++u) {
			TInt sum = 0;
			for (TInt x = 0; x < 8; ++x)
				sum += (aSource[x] - 128) * KCosineQ10[u][x];
			rows[y][u] = (sum + 16) >> 5;
		}
		aSource += aStride;
	}

	TInt run = 0;
	for (TInt i = 0; i < 64; ++i) {
		TInt index = KZigZag[i];
		TInt sum = 0;
		for (TInt y = 0; y < 8; ++y)
			sum += rows[y][index % 8] * KCosineQ10[index / 8][y];
		TInt step = iQuant[index] << 15;
		TInt value = (Abs(sum) + step / 2) / step;
		if (sum < 0)
			value = -value;
		if (!i) {
			CoefficientL(value - iPrevious[aComponent], -1);
			iPrevious[aComponent] = value;
		} else if (value) {
			CoefficientL(value, run);
			run = 0;
		} else {
			++run;
		}
	}
	if (run)
		BitsL(0, 2);
}

void CJpegEncoder::HeaderL(TSize aSize) {
	WordL(0xffd8);
	WordL(0xffe0);
	WordL(16);
	static const TUint8 jfif[] = { 'J', 'F', 'I', 'F', 0, 1, 1, 0, 0, 1, 0, 1, 0, 0 };
	for (TUint i = 0; i < sizeof(jfif); ++i)
		ByteL(jfif[i]);
	WordL(0xffdb);
	WordL(67);
	ByteL(0);
	for (TInt i = 0; i < 64; ++i)
		ByteL(iQuant[KZigZag[i]]);

	WordL(0xffc0);
	WordL(17);
	ByteL(8);
	WordL(aSize.iHeight);
	WordL(aSize.iWidth);
	ByteL(3);
	for (TInt component = 1; component <= 3; ++component) {
		ByteL(component);
		ByteL(component == 1 ? 0x22 : 0x11);
		ByteL(0);
	}

	WordL(0xffc4);
	WordL(2 + 17 + 12 + 17 + 162);
	ByteL(0);
	for (TInt length = 1; length <= 16; ++length)
		ByteL(length == 4 ? 12 : 0);
	for (TInt i = 0; i < 12; ++i)
		ByteL(i);
	ByteL(0x10);
	for (TInt length = 1; length <= 16; ++length)
		ByteL(length == 2 ? 1 : length == 8 ? 161 : 0);
	ByteL(0);
	ByteL(0xf0);
	for (TInt run = 0; run < 16; ++run)
		for (TInt size = 1; size <= 10; ++size)
			ByteL((run << 4) | size);

	WordL(0xffda);
	WordL(12);
	ByteL(3);
	for (TInt component = 1; component <= 3; ++component) {
		ByteL(component);
		ByteL(0);
	}
	ByteL(0);
	ByteL(63);
	ByteL(0);
}

HBufC8* CJpegEncoder::EncodeL(const TDesC8& aI420, TSize aSize, TInt aQuality) {
	TInt width = aSize.iWidth;
	TInt pixels = width * aSize.iHeight;
	if (aI420.Length() != pixels * 3 / 2 || (width & 15) || (aSize.iHeight & 15))
		User::Leave(KErrArgument);
	iBuffer = HBufC8::NewL(32768);
	TInt scale = aQuality < 50 ? 5000 / Max(1, aQuality) : 200 - 2 * aQuality;
	for (TInt i = 0; i < 64; ++i)
		iQuant[i] = Min(255, Max(1, (KQuantizer[i] * scale + 50) / 100));
	HeaderL(aSize);
	for (TInt y = 0; y < aSize.iHeight; y += 16) {
		for (TInt x = 0; x < width; x += 16) {
			const TUint8* luma = aI420.Ptr() + y * width + x;
			const TUint8* cb = aI420.Ptr() + pixels + y / 2 * (width / 2) + x / 2;
			BlockL(luma, width, 0);
			BlockL(luma + 8, width, 0);
			BlockL(luma + 8 * width, width, 0);
			BlockL(luma + 8 * width + 8, width, 0);
			BlockL(cb, width / 2, 1);
			BlockL(cb + pixels / 4, width / 2, 2);
		}
	}
	BitsL(0x7f, 7);
	WordL(0xffd9);
	iBuffer->Des().SetLength(iBytes);
	HBufC8* result = iBuffer;
	iBuffer = NULL;
	return result;
}

HBufC8* EncodeJpegL(const TDesC8& aI420, TSize aSize, TInt aQuality) {
	CJpegEncoder* encoder = new(ELeave) CJpegEncoder;
	CleanupStack::PushL(encoder);
	HBufC8* result = encoder->EncodeL(aI420, aSize, aQuality);
	CleanupStack::PopAndDestroy(encoder);
	return result;
}
