#ifndef __PMB8876_USART_H__
#define __PMB8876_USART_H__

#include <e32cmn.h>

class TDfc;

class Pmb8876Usart {
public:
	IMPORT_C static TInt BindBreak(TDfc& aDfc);
	IMPORT_C static void EnableBreak(TBool aEnable);
};

#endif
