#ifndef SG_JPEG_H
#define SG_JPEG_H

#include <e32base.h>

HBufC8* EncodeJpegL(const TDesC8& aI420, TSize aSize, TInt aQuality);

#endif
