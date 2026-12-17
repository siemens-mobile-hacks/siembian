#ifndef __SIMSMS_H__
#define __SIMSMS_H__

const TInt KIsiSmsMaxSize = 238;
TBool AppendIsiSms(const TDesC8& aRecord, TDes8& aReply);

TBool DecodeIsiSms(TUint8 aStatus, const TDesC8& aBlock, TDes8& aRecord);

#endif
