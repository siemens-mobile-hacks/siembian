// PMB8876 (S-Gold2) DMA platform-specific layer for the version 2 DMA framework, after
// template_assp/dmapsl_v2.cpp: the ARM PrimeCell PL080 DMA controller with its linked list items as
// hardware descriptors.

#include <kernel/kern_priv.h>
#include <assp.h>
#include <drivers/dma.h>
#include <drivers/dma_hai.h>
#include <pmb8876.h>
#include <pmb8876_dma.h>

// PL080 registers (ARM PrimeCell DMA Controller PL080 TRM)
const TUint KHoDmacTcStatus = 0x04;
const TUint KHoDmacTcClear = 0x08;
const TUint KHoDmacErrStatus = 0x0C;
const TUint KHoDmacErrClear = 0x10;
const TUint KHoDmacConfig = 0x30;
const TUint KHoDmacChSrcAddr = 0x100;		// one block of KDmacChannelStride bytes per channel
const TUint KHoDmacChDstAddr = 0x104;
const TUint KHoDmacChLli = 0x108;
const TUint KHoDmacChControl = 0x10C;
const TUint KHoDmacChConfig = 0x110;
const TUint KDmacChannelStride = 0x20;

const TUint32 KDmacConfigEnable = 0x00000001;

const TUint32 KDmacControlTransferSizeMax = 0xFFF;
const TUint32 KDmacControlSbSize4 = 0x00001000;
const TUint32 KDmacControlDbSize4 = 0x00008000;
const TUint32 KDmacControlSWidth32 = 0x00080000;
const TUint32 KDmacControlDWidth32 = 0x00400000;
const TUint32 KDmacControlSAhb2 = 0x01000000;
const TUint32 KDmacControlDAhb2 = 0x02000000;
const TUint32 KDmacControlSi = 0x04000000;
const TUint32 KDmacControlDi = 0x08000000;
const TUint32 KDmacControlI = 0x80000000;

const TUint32 KDmacChConfigEnable = 0x00000001;
const TUint KDmacChConfigSrcPeriphShift = 1;
const TUint KDmacChConfigDstPeriphShift = 6;
const TUint32 KDmacChConfigFlowMemToMem = 0x00000000;
const TUint32 KDmacChConfigFlowMemToPer = 0x00000800;
const TUint32 KDmacChConfigFlowPerToMem = 0x00001000;
const TUint32 KDmacChConfigIntMaskErr = 0x00004000;
const TUint32 KDmacChConfigIntMaskTc = 0x00008000;

// SCU_DMARS: one bit per DMA request line selects which of its two sources drives it
const TUint KHoScuDmars = 0x84;

const TUint KTransferWidth = 4;
const TUint KMaxTransferLength = KDmacControlTransferSizeMax * KTransferWidth;
const TInt KDesCount = 64;

// A DMA client: the PL080 channel it owns, the request line and SCU_DMARS source of its peripheral, and
// whether the peripheral sits on AHB master 2 (memory is always on master 1). The request lines come from
// the .dma table of pmb887x-emu bsp/lib/data/pmb8876.cfg; the EL71 firmware also drives DIF TX on channel 1.
struct TDmaClient
	{
	TInt iChannel;
	TUint iRequest;
	TUint iRequestSource;
	TBool iPeripheralOnAhb2;
	};

static const TDmaClient KDmaClients[EDmaChannelCount] =
	{
	{1, 4, 0, ETrue},		// EDmaChannelDifTx
	};

// A PL080 linked list item, followed by the channel configuration of the request it belongs to
class TDmaDesc
	{
public:
	TPhysAddr iSrcAddr;
	TPhysAddr iDstAddr;
	TPhysAddr iLli;
	TUint32 iControl;
	TUint32 iConfig;
	};

// The hardware runs one request at a time: a request queued behind a running one waits in iPending
// until the terminal count interrupt of the running request starts it.
class TPmb8876SgChannel : public TDmaSgChannel
	{
public:
	inline TLinAddr Register(TUint aOffset) const;
public:
	const TDmaClient* iClient;
	const SDmaDesHdr* iPending;
	};

class TPmb8876Dmac : public TDmac
	{
public:
	TPmb8876Dmac();
	TInt Create();
private:
	virtual void Transfer(const TDmaChannel& aChannel, const SDmaDesHdr& aHdr);
	virtual void StopTransfer(const TDmaChannel& aChannel);
	virtual TBool IsIdle(const TDmaChannel& aChannel);
	virtual TUint MaxTransferLength(TDmaChannel& aChannel, TUint aSrcFlags, TUint aDstFlags, TUint32 aPslInfo);
	virtual TUint AddressAlignMask(TDmaChannel& aChannel, TUint aSrcFlags, TUint aDstFlags, TUint32 aPslInfo);
	virtual TInt InitHwDes(const SDmaDesHdr& aHdr, const TDmaTransferArgs& aTransferArgs);
	virtual void ChainHwDes(const SDmaDesHdr& aHdr, const SDmaDesHdr& aNextHdr);
	virtual void AppendHwDes(const TDmaChannel& aChannel, const SDmaDesHdr& aLastHdr, const SDmaDesHdr& aNewHdr);
	virtual void UnlinkHwDes(const TDmaChannel& aChannel, SDmaDesHdr& aHdr);
	void Start(TPmb8876SgChannel& aChannel, const SDmaDesHdr& aHdr);
	void StartPending(TPmb8876SgChannel& aChannel);
	inline TDmaDesc* HdrToHwDes(const SDmaDesHdr& aHdr);
	static TBool IsInterruptPending(const TPmb8876SgChannel& aChannel);
	static void TcIsr(TAny* aChannel);
	static void ErrIsr(TAny* aThis);
public:
	static const SDmacCaps KCaps;
	TPmb8876SgChannel iChannels[EDmaChannelCount];
private:
	static const SCreateInfo KInfo;
	};

static TPmb8876Dmac Controller;

// What this PSL implements, not everything the PL080 can do
const SDmacCaps TPmb8876Dmac::KCaps =
	{
	0,						// iChannelPriorities
	EFalse,					// iChannelPauseAndResume
	ETrue,					// iAddrAlignedToElementSize
	EFalse,					// i1DIndexAddressing
	EFalse,					// i2DIndexAddressing
	KDmaSyncAuto,			// iSynchronizationTypes
	KDmaBurstSizeAny,		// iBurstTransactions
	EFalse,					// iDescriptorInterrupt
	EFalse,					// iFrameInterrupt
	EFalse,					// iLinkedListPausedInterrupt
	EFalse,					// iEndiannessConversion
	KDmaGraphicsOpNone,		// iGraphicsOps
	EFalse,					// iRepeatingTransfers
	EFalse,					// iChannelLinking
	ETrue,					// iHwDescriptors
	EFalse,					// iSrcDstAsymmetry
	EFalse,					// iAsymHwDescriptors
	EFalse,					// iBalancedAsymSegments
	EFalse,					// iAsymCompletionInterrupt
	EFalse,					// iAsymDescriptorInterrupt
	EFalse,					// iAsymFrameInterrupt
	{0, 0, 0, 0, 0}			// iReserved
	};

const TDmac::SCreateInfo TPmb8876Dmac::KInfo =
	{
	ETrue,										// iCapsHwDes
	KDesCount,									// iDesCount
	sizeof(TDmaDesc),							// iDesSize
	EMapAttrSupRw | EMapAttrFullyBlocking		// iDesChunkAttribs
	};

static TDmaTestInfo TestInfo =
	{
	KMaxTransferLength,		// iMaxTransferSize
	KTransferWidth - 1,		// iMemAlignMask
	0,						// iMemMemPslInfo
	0,						// iMaxSbChannels
	NULL,					// iSbChannels
	0,						// iMaxDbChannels
	NULL,					// iDbChannels
	0,						// iMaxSgChannels: no client is a memory to memory channel
	NULL					// iSgChannels
	};

EXPORT_C const TDmaTestInfo& DmaTestInfo()
	{
	return TestInfo;
	}

static TDmaV2TestInfo TestInfoV2 =
	{
	KMaxTransferLength,		// iMaxTransferSize
	KTransferWidth - 1,		// iMemAlignMask
	0,						// iMemMemPslInfo
	0,						// iMaxSbChannels
	{0},					// iSbChannels
	0,						// iMaxDbChannels
	{0},					// iDbChannels
	0,						// iMaxSgChannels: no client is a memory to memory channel
	{0}						// iSgChannels
	};

EXPORT_C const TDmaV2TestInfo& DmaTestInfoV2()
	{
	return TestInfoV2;
	}

inline TLinAddr TPmb8876SgChannel::Register(TUint aOffset) const
	{
	return KHwBaseDmac + aOffset + iClient->iChannel * KDmacChannelStride;
	}

TPmb8876Dmac::TPmb8876Dmac()
	: TDmac(KInfo)
	{
	}

TInt TPmb8876Dmac::Create()
	{
	TInt r = TDmac::Create(KInfo);
	if (r != KErrNone)
		return r;

	AsspRegister::Write32(KHwBaseDmac + KHoDmacConfig, KDmacConfigEnable);
	for (TInt i = 0; i < EDmaChannelCount; ++i)
		{
		const TDmaClient& client = KDmaClients[i];
		TUint32 sourceBit = 1u << client.iRequest;
		AsspRegister::Modify32(KHwBaseScu + KHoScuDmars, sourceBit, client.iRequestSource ? sourceBit : 0);
		iChannels[i].iClient = &client;

		TInt irq = VIC_DMAC_CH0_IRQ + client.iChannel;
		r = Interrupt::Bind(irq, TcIsr, &iChannels[i]);
		if (r != KErrNone)
			return r;
		r = Interrupt::Enable(irq);
		if (r != KErrNone)
			return r;
		}
	r = Interrupt::Bind(VIC_DMAC_ERR_IRQ, ErrIsr, this);
	if (r != KErrNone)
		return r;
	return Interrupt::Enable(VIC_DMAC_ERR_IRQ);
	}

void TPmb8876Dmac::Start(TPmb8876SgChannel& aChannel, const SDmaDesHdr& aHdr)
	{
	const TDmaDesc* pD = HdrToHwDes(aHdr);
	__KTRACE_OPT(KDMA, Kern::Printf(">TPmb8876Dmac::Start channel=%d des=0x%08X", aChannel.iClient->iChannel, pD));
	AsspRegister::Write32(aChannel.Register(KHoDmacChSrcAddr), pD->iSrcAddr);
	AsspRegister::Write32(aChannel.Register(KHoDmacChDstAddr), pD->iDstAddr);
	AsspRegister::Write32(aChannel.Register(KHoDmacChLli), pD->iLli);
	AsspRegister::Write32(aChannel.Register(KHoDmacChControl), pD->iControl);
	AsspRegister::Write32(aChannel.Register(KHoDmacChConfig), pD->iConfig | KDmacChConfigEnable);
	}

// Start the request waiting behind the one that has just ended; the PIL links the descriptor headers of
// the queued requests, and a request ends with the descriptor that has no linked list item.
void TPmb8876Dmac::StartPending(TPmb8876SgChannel& aChannel)
	{
	const SDmaDesHdr* pending = aChannel.iPending;
	if (pending == NULL)
		return;

	const SDmaDesHdr* last = pending;
	while (HdrToHwDes(*last)->iLli != 0)
		last = last->iNext;
	aChannel.iPending = last->iNext;
	Start(aChannel, *pending);
	}

void TPmb8876Dmac::Transfer(const TDmaChannel& aChannel, const SDmaDesHdr& aHdr)
	{
	TPmb8876SgChannel& channel = iChannels[aChannel.PslId()];
	const TInt irq = NKern::DisableAllInterrupts();
	Start(channel, aHdr);
	NKern::RestoreInterrupts(irq);
	}

void TPmb8876Dmac::StopTransfer(const TDmaChannel& aChannel)
	{
	TPmb8876SgChannel& channel = iChannels[aChannel.PslId()];
	TUint32 channelBit = 1u << channel.iClient->iChannel;
	__KTRACE_OPT(KDMA, Kern::Printf(">TPmb8876Dmac::StopTransfer channel=%d", channel.iClient->iChannel));

	const TInt irq = NKern::DisableAllInterrupts();
	channel.iPending = NULL;
	AsspRegister::Write32(channel.Register(KHoDmacChConfig), 0);
	AsspRegister::Write32(KHwBaseDmac + KHoDmacTcClear, channelBit);
	AsspRegister::Write32(KHwBaseDmac + KHoDmacErrClear, channelBit);
	NKern::RestoreInterrupts(irq);
	}

TBool TPmb8876Dmac::IsIdle(const TDmaChannel& aChannel)
	{
	const TPmb8876SgChannel& channel = iChannels[aChannel.PslId()];
	return (AsspRegister::Read32(channel.Register(KHoDmacChConfig)) & KDmacChConfigEnable) == 0;
	}

TUint TPmb8876Dmac::MaxTransferLength(TDmaChannel& /*aChannel*/, TUint /*aSrcFlags*/, TUint /*aDstFlags*/,
	TUint32 /*aPslInfo*/)
	{
	return KMaxTransferLength;
	}

TUint TPmb8876Dmac::AddressAlignMask(TDmaChannel& /*aChannel*/, TUint /*aSrcFlags*/, TUint /*aDstFlags*/,
	TUint32 /*aPslInfo*/)
	{
	return KTransferWidth - 1;
	}

// Every transfer moves 32-bit words in bursts of four; the side that is not memory is the client's
// peripheral and paces the transfer with its request line.
TInt TPmb8876Dmac::InitHwDes(const SDmaDesHdr& aHdr, const TDmaTransferArgs& aTransferArgs)
	{
	const TDmaTransferConfig& src = aTransferArgs.iSrcConfig;
	const TDmaTransferConfig& dst = aTransferArgs.iDstConfig;
	if ((aTransferArgs.iTransferCount % KTransferWidth) != 0)
		return KErrArgument;

	const TDmaClient& client = KDmaClients[aTransferArgs.iChannelCookie];
	TBool srcIsMemory = (src.iFlags & KDmaMemAddr) != 0;
	TBool dstIsMemory = (dst.iFlags & KDmaMemAddr) != 0;
	TUint32 control = (aTransferArgs.iTransferCount / KTransferWidth) | KDmacControlSbSize4 |
		KDmacControlDbSize4 | KDmacControlSWidth32 | KDmacControlDWidth32 | KDmacControlI;
	if (src.iAddrMode == KDmaAddrModePostIncrement)
		control |= KDmacControlSi;
	if (dst.iAddrMode == KDmaAddrModePostIncrement)
		control |= KDmacControlDi;
	if (!srcIsMemory && client.iPeripheralOnAhb2)
		control |= KDmacControlSAhb2;
	if (!dstIsMemory && client.iPeripheralOnAhb2)
		control |= KDmacControlDAhb2;

	TUint32 config = KDmacChConfigIntMaskErr | KDmacChConfigIntMaskTc;
	if (srcIsMemory && dstIsMemory)
		config |= KDmacChConfigFlowMemToMem;
	else if (srcIsMemory)
		config |= KDmacChConfigFlowMemToPer | (client.iRequest << KDmacChConfigDstPeriphShift);
	else if (dstIsMemory)
		config |= KDmacChConfigFlowPerToMem | (client.iRequest << KDmacChConfigSrcPeriphShift);
	else
		return KErrNotSupported;

	TDmaDesc* pD = HdrToHwDes(aHdr);
	pD->iSrcAddr = (src.iFlags & KDmaPhysAddr) ? src.iAddr : Epoc::LinearToPhysical(src.iAddr);
	__DMA_ASSERTD(pD->iSrcAddr != KPhysAddrInvalid);
	pD->iDstAddr = (dst.iFlags & KDmaPhysAddr) ? dst.iAddr : Epoc::LinearToPhysical(dst.iAddr);
	__DMA_ASSERTD(pD->iDstAddr != KPhysAddrInvalid);
	pD->iLli = 0;
	pD->iControl = control;
	pD->iConfig = config;
	return KErrNone;
	}

// Within a request only its last item raises the terminal count interrupt
void TPmb8876Dmac::ChainHwDes(const SDmaDesHdr& aHdr, const SDmaDesHdr& aNextHdr)
	{
	TDmaDesc* pD = HdrToHwDes(aHdr);
	pD->iLli = HwDesLinToPhys(HdrToHwDes(aNextHdr));
	pD->iControl &= ~KDmacControlI;
	}

// The new request is not linked to the running one: it waits until the running request has ended. If
// that has already happened and its interrupt has run too, nothing is left to start it, so it starts here.
void TPmb8876Dmac::AppendHwDes(const TDmaChannel& aChannel, const SDmaDesHdr& /*aLastHdr*/,
	const SDmaDesHdr& aNewHdr)
	{
	TPmb8876SgChannel& channel = iChannels[aChannel.PslId()];
	const TInt irq = NKern::DisableAllInterrupts();
	if (channel.iPending == NULL)
		{
		if (!IsIdle(aChannel) || IsInterruptPending(channel))
			channel.iPending = &aNewHdr;
		else
			Start(channel, aNewHdr);
		}
	NKern::RestoreInterrupts(irq);
	}

void TPmb8876Dmac::UnlinkHwDes(const TDmaChannel& /*aChannel*/, SDmaDesHdr& aHdr)
	{
	TDmaDesc* pD = HdrToHwDes(aHdr);
	pD->iLli = 0;
	pD->iControl |= KDmacControlI;
	}

inline TDmaDesc* TPmb8876Dmac::HdrToHwDes(const SDmaDesHdr& aHdr)
	{
	return static_cast<TDmaDesc*>(TDmac::HdrToHwDes(aHdr));
	}

TBool TPmb8876Dmac::IsInterruptPending(const TPmb8876SgChannel& aChannel)
	{
	TUint32 channelBit = 1u << aChannel.iClient->iChannel;
	TUint32 status = AsspRegister::Read32(KHwBaseDmac + KHoDmacTcStatus) |
		AsspRegister::Read32(KHwBaseDmac + KHoDmacErrStatus);
	return (status & channelBit) != 0;
	}

void TPmb8876Dmac::TcIsr(TAny* aChannel)
	{
	TPmb8876SgChannel& channel = *static_cast<TPmb8876SgChannel*>(aChannel);
	TUint32 channelBit = 1u << channel.iClient->iChannel;
	if ((AsspRegister::Read32(KHwBaseDmac + KHoDmacTcStatus) & channelBit) == 0)
		return;

	AsspRegister::Write32(KHwBaseDmac + KHoDmacTcClear, channelBit);
	Controller.StartPending(channel);
	HandleIsr(channel, EDmaCallbackRequestCompletion, ETrue);
	}

void TPmb8876Dmac::ErrIsr(TAny* aThis)
	{
	TPmb8876Dmac& me = *static_cast<TPmb8876Dmac*>(aThis);
	TUint32 status = AsspRegister::Read32(KHwBaseDmac + KHoDmacErrStatus);
	for (TInt i = 0; i < EDmaChannelCount; ++i)
		{
		TPmb8876SgChannel& channel = me.iChannels[i];
		TUint32 channelBit = 1u << channel.iClient->iChannel;
		if ((status & channelBit) == 0)
			continue;

		AsspRegister::Write32(KHwBaseDmac + KHoDmacErrClear, channelBit);
		me.StartPending(channel);
		HandleIsr(channel, EDmaCallbackRequestCompletion, EFalse);
		}
	}

TDmaChannel* DmaChannelMgr::Open(TUint32 aOpenId, TBool aDynChannel, TUint aPriority)
	{
	__KTRACE_OPT(KDMA, Kern::Printf(">DmaChannelMgr::Open aOpenId=%d", aOpenId));
	if (aDynChannel || aOpenId >= static_cast<TUint32>(EDmaChannelCount))
		return NULL;

	TDmaChannel* pC = Controller.iChannels + aOpenId;
	if (pC->IsOpened())
		return NULL;

	pC->iController = &Controller;
	pC->iDmacCaps = &TPmb8876Dmac::KCaps;
	pC->iPslId = aOpenId;
	pC->iDynChannel = EFalse;
	pC->iPriority = aPriority;
	return pC;
	}

void DmaChannelMgr::Close(TDmaChannel* /*aChannel*/)
	{
	}

TInt DmaChannelMgr::StaticExtension(TInt /*aCmd*/, TAny* /*aArg*/)
	{
	return KErrNotSupported;
	}

DECLARE_STANDARD_EXTENSION()
	{
	__KTRACE_OPT2(KBOOT, KDMA, Kern::Printf("Starting DMA Extension"));
	TInt r = DmaChannelMgr::Initialise();
	if (r != KErrNone)
		return r;
	return Controller.Create();
	}
