#include <kernel/kern_priv.h>
#include <assp.h>
#include <drivers/dma.h>
#include <drivers/dma_hai.h>
#include <pmb8876.h>
#include <pmb8876_clock_client.h>
#include <pmb8876_dma.h>

const TUint KWordSize = 4;
const TUint KMaxDifTransferLength = 0xFF0 * KWordSize;
const TUint KMaxTransferLength = DMAC_CH_CONTROL_TRANSFER_SIZE * KWordSize;
// Shared by the channels: opening a channel reserves the descriptors its client asks for
const TInt KDesCount = 192;

// Memory is on AHB master 1. A peripheral that ends the transfer itself (flow controller) gets one descriptor for the
// whole transfer, since the DMAC ignores the transfer size then.
struct TDmaClient {
	TInt iChannel;
	TUint iRequest;
	TUint iRequestSource;
	TBool iPeripheralOnAhb2;
	TBool iTxFlowControl;
	TBool iRxFlowControl;
	TUint iWidth;
};

// The MCI serves both directions on request 6 with source select 1 (pmb887x-emu bsp/unit/mmci/dma.c)
static const TDmaClient KDmaClients[EDmaChannelCount] = {
	{1, 4, 0, ETrue, EFalse, EFalse, KWordSize},		// EDmaChannelDifTx
	{2, 6, 1, ETrue, ETrue, ETrue, KWordSize},		// EDmaChannelMciRx
	{3, 6, 1, ETrue, ETrue, ETrue, KWordSize},		// EDmaChannelMciTx
	{0, SIM_DMA_TX_REQUEST, SIM_DMA_TX_SELECT, EFalse, EFalse, ETrue, 1},
	{7, 0, 0, EFalse, EFalse, EFalse, KWordSize},
};

const TUint KMaxFlowControlledLength = 0x00FFFFFC;

class TDmaDesc {
public:
	TPhysAddr iSrcAddr;
	TPhysAddr iDstAddr;
	TPhysAddr iLli;
	TUint32 iControl;
	TUint32 iConfig;
};

// The hardware runs one request at a time: a request queued behind a running one waits in iPending
// until the terminal count interrupt of the running request starts it.
class TPmb8876SgChannel : public TDmaSgChannel {
public:
	RPmb8876Clock iClock;
	const TDmaClient* iClient;
	const SDmaDesHdr* iPending;
};

class TPmb8876Dmac : public TDmac {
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

const SDmacCaps TPmb8876Dmac::KCaps = {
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

const TDmac::SCreateInfo TPmb8876Dmac::KInfo = {
	ETrue,										// iCapsHwDes
	KDesCount,									// iDesCount
	sizeof(TDmaDesc),							// iDesSize
	EMapAttrSupRw | EMapAttrFullyBlocking		// iDesChunkAttribs
};

static TDmaTestInfo TestInfo = {
	KMaxTransferLength,		// iMaxTransferSize
	KWordSize - 1,			// iMemAlignMask
	0,						// iMemMemPslInfo
	0,						// iMaxSbChannels
	NULL,					// iSbChannels
	0,						// iMaxDbChannels
	NULL,					// iDbChannels
	0,						// iMaxSgChannels
	NULL					// iSgChannels
};

EXPORT_C const TDmaTestInfo& DmaTestInfo() {
	return TestInfo;
}

static TDmaV2TestInfo TestInfoV2 = {
	KMaxTransferLength,		// iMaxTransferSize
	KWordSize - 1,			// iMemAlignMask
	0,						// iMemMemPslInfo
	0,						// iMaxSbChannels
	{0},					// iSbChannels
	0,						// iMaxDbChannels
	{0},					// iDbChannels
	0,						// iMaxSgChannels
	{0}						// iSgChannels
};

EXPORT_C const TDmaV2TestInfo& DmaTestInfoV2() {
	return TestInfoV2;
}

TPmb8876Dmac::TPmb8876Dmac()
	: TDmac(KInfo) {
}

TInt TPmb8876Dmac::Create() {
	TInt r = TDmac::Create(KInfo);
	if (r != KErrNone)
		return r;

	DMAC_CONFIG = DMAC_CONFIG_ENABLE;
	for (TInt i = 0; i < EDmaChannelCount; ++i) {
		const TDmaClient& client = KDmaClients[i];
		if (i != EDmaChannelFill) {
			TUint32 sourceBit = 1u << client.iRequest;
			AsspRegister::Modify32(reinterpret_cast<TLinAddr>(&SCU_DMARS), sourceBit, client.iRequestSource ? sourceBit : 0);
		}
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

void TPmb8876Dmac::Start(TPmb8876SgChannel& aChannel, const SDmaDesHdr& aHdr) {
	const TDmaDesc* pD = HdrToHwDes(aHdr);
	__KTRACE_OPT(KDMA, Kern::Printf(">TPmb8876Dmac::Start channel=%d des=0x%08X", aChannel.iClient->iChannel, pD));
	TInt n = aChannel.iClient->iChannel;
	DMAC_CH_SRC_ADDR(n) = pD->iSrcAddr;
	DMAC_CH_DST_ADDR(n) = pD->iDstAddr;
	DMAC_CH_LLI(n) = pD->iLli;
	DMAC_CH_CONTROL(n) = pD->iControl;
	DMAC_CH_CONFIG(n) = pD->iConfig | DMAC_CH_CONFIG_ENABLE;
}

// Start the request waiting behind the one that has just ended; the PIL links the descriptor headers of
// the queued requests, and a request ends with the descriptor that has no linked list item.
void TPmb8876Dmac::StartPending(TPmb8876SgChannel& aChannel) {
	const SDmaDesHdr* pending = aChannel.iPending;
	if (pending == NULL)
		return;

	const SDmaDesHdr* last = pending;
	while (HdrToHwDes(*last)->iLli != 0)
		last = last->iNext;
	aChannel.iPending = last->iNext;
	Start(aChannel, *pending);
}

void TPmb8876Dmac::Transfer(const TDmaChannel& aChannel, const SDmaDesHdr& aHdr) {
	TPmb8876SgChannel& channel = iChannels[aChannel.PslId()];
	const TInt irq = NKern::DisableAllInterrupts();
	Start(channel, aHdr);
	NKern::RestoreInterrupts(irq);
}

void TPmb8876Dmac::StopTransfer(const TDmaChannel& aChannel) {
	TPmb8876SgChannel& channel = iChannels[aChannel.PslId()];
	TUint32 channelBit = 1u << channel.iClient->iChannel;
	__KTRACE_OPT(KDMA, Kern::Printf(">TPmb8876Dmac::StopTransfer channel=%d", channel.iClient->iChannel));

	const TInt irq = NKern::DisableAllInterrupts();
	channel.iPending = NULL;
	DMAC_CH_CONFIG(channel.iClient->iChannel) = 0;
	DMAC_TC_CLEAR = channelBit;
	DMAC_ERR_CLEAR = channelBit;
	NKern::RestoreInterrupts(irq);
}

TBool TPmb8876Dmac::IsIdle(const TDmaChannel& aChannel) {
	const TPmb8876SgChannel& channel = iChannels[aChannel.PslId()];
	return (DMAC_CH_CONFIG(channel.iClient->iChannel) & DMAC_CH_CONFIG_ENABLE) == 0;
}

TUint TPmb8876Dmac::MaxTransferLength(TDmaChannel& aChannel, TUint aSrcFlags, TUint aDstFlags,
	TUint32 aPslInfo) {
	const TDmaClient& client = *iChannels[aChannel.PslId()].iClient;
	if (aChannel.PslId() == EDmaChannelDifTx)
		return aPslInfo ? Min(aPslInfo, KMaxDifTransferLength) : KMaxDifTransferLength;
	if (client.iRxFlowControl && !(aSrcFlags & KDmaMemAddr))
		return KMaxFlowControlledLength;
	if (client.iTxFlowControl && !(aDstFlags & KDmaMemAddr))
		return KMaxFlowControlledLength;
	return DMAC_CH_CONTROL_TRANSFER_SIZE * client.iWidth;
}

TUint TPmb8876Dmac::AddressAlignMask(TDmaChannel& aChannel, TUint /*aSrcFlags*/, TUint /*aDstFlags*/,
	TUint32 /*aPslInfo*/) {
	return iChannels[aChannel.PslId()].iClient->iWidth - 1;
}

TInt TPmb8876Dmac::InitHwDes(const SDmaDesHdr& aHdr, const TDmaTransferArgs& aTransferArgs) {
	const TDmaTransferConfig& src = aTransferArgs.iSrcConfig;
	const TDmaTransferConfig& dst = aTransferArgs.iDstConfig;
	const TDmaClient& client = KDmaClients[aTransferArgs.iChannelCookie];
	if (aTransferArgs.iTransferCount % client.iWidth)
		return KErrArgument;

	TBool srcIsMemory = (src.iFlags & KDmaMemAddr) != 0;
	TBool dstIsMemory = (dst.iFlags & KDmaMemAddr) != 0;
	TUint32 count = Min<TUint32>(aTransferArgs.iTransferCount / client.iWidth, DMAC_CH_CONTROL_TRANSFER_SIZE);
	TUint32 control = count | DMAC_CH_CONTROL_I;
	if (client.iWidth == 1) {
		control |= DMAC_CH_CONTROL_S_WIDTH_BYTE | DMAC_CH_CONTROL_D_WIDTH_BYTE | (1u << DMAC_CH_CONTROL_PROTECTION_SHIFT);
		control |= srcIsMemory ? DMAC_CH_CONTROL_SB_SIZE_SZ_4 : DMAC_CH_CONTROL_DB_SIZE_SZ_4;
	} else {
		control |= DMAC_CH_CONTROL_S_WIDTH_DWORD | DMAC_CH_CONTROL_D_WIDTH_DWORD;
		control |= client.iRxFlowControl && !srcIsMemory ? DMAC_CH_CONTROL_SB_SIZE_SZ_8 : DMAC_CH_CONTROL_SB_SIZE_SZ_4;
		TBool burst8 = !dstIsMemory && (client.iTxFlowControl || aTransferArgs.iChannelCookie == EDmaChannelDifTx);
		control |= burst8 ? DMAC_CH_CONTROL_DB_SIZE_SZ_8 : DMAC_CH_CONTROL_DB_SIZE_SZ_4;
	}
	if (src.iAddrMode == KDmaAddrModePostIncrement)
		control |= DMAC_CH_CONTROL_SI;
	if (dst.iAddrMode == KDmaAddrModePostIncrement)
		control |= DMAC_CH_CONTROL_DI;
	if (!srcIsMemory && client.iPeripheralOnAhb2)
		control |= DMAC_CH_CONTROL_S_AHB2;
	if (!dstIsMemory && client.iPeripheralOnAhb2)
		control |= DMAC_CH_CONTROL_D_AHB2;

	TUint32 config = DMAC_CH_CONFIG_INT_MASK_ERR | DMAC_CH_CONFIG_INT_MASK_TC;
	if ((srcIsMemory || aTransferArgs.iChannelCookie == EDmaChannelFill) && dstIsMemory)
		config |= DMAC_CH_CONFIG_FLOW_CTRL_MEM2MEM;
	else if (srcIsMemory)
		config |= (client.iTxFlowControl ? DMAC_CH_CONFIG_FLOW_CTRL_MEM2PER_PER : DMAC_CH_CONFIG_FLOW_CTRL_MEM2PER) |
			(client.iRequest << DMAC_CH_CONFIG_DST_PERIPH_SHIFT);
	else if (dstIsMemory)
		config |= (client.iRxFlowControl ? DMAC_CH_CONFIG_FLOW_CTRL_PER2MEM_PER : DMAC_CH_CONFIG_FLOW_CTRL_PER2MEM) |
			(client.iRequest << DMAC_CH_CONFIG_SRC_PERIPH_SHIFT);
	else
		return KErrNotSupported;

	TDmaDesc* pD = HdrToHwDes(aHdr);
	pD->iSrcAddr = (src.iFlags & KDmaPhysAddr) ? src.iAddr : Epoc::LinearToPhysical(src.iAddr);
	__DMA_ASSERTD(pD->iSrcAddr != KPhysAddrInvalid);
	if (aTransferArgs.iChannelCookie == EDmaChannelDifTx && aTransferArgs.iPslRequestInfo) {
		TUint rowBytes = aTransferArgs.iPslRequestInfo;
		TPhysAddr first = src.iPslTargetInfo;
		TUint stride = dst.iPslTargetInfo;
		if (rowBytes != aTransferArgs.iTransferCount || rowBytes > KMaxDifTransferLength ||
			rowBytes > stride || stride % KWordSize || pD->iSrcAddr < first)
			return KErrArgument;
		TUint row = (pD->iSrcAddr - first) / rowBytes;
		pD->iSrcAddr = first + row * stride;
	}
	pD->iDstAddr = (dst.iFlags & KDmaPhysAddr) ? dst.iAddr : Epoc::LinearToPhysical(dst.iAddr);
	__DMA_ASSERTD(pD->iDstAddr != KPhysAddrInvalid);
	pD->iLli = 0;
	pD->iControl = control;
	pD->iConfig = config;
	return KErrNone;
}

void TPmb8876Dmac::ChainHwDes(const SDmaDesHdr& aHdr, const SDmaDesHdr& aNextHdr) {
	TDmaDesc* pD = HdrToHwDes(aHdr);
	pD->iLli = HwDesLinToPhys(HdrToHwDes(aNextHdr));
	pD->iControl &= ~DMAC_CH_CONTROL_I;
}

// The new request is not linked to the running one: it waits until the running request has ended. If
// that has already happened and its interrupt has run too, nothing is left to start it, so it starts here.
void TPmb8876Dmac::AppendHwDes(const TDmaChannel& aChannel, const SDmaDesHdr& /*aLastHdr*/,
	const SDmaDesHdr& aNewHdr) {
	TPmb8876SgChannel& channel = iChannels[aChannel.PslId()];
	const TInt irq = NKern::DisableAllInterrupts();
	if (channel.iPending == NULL) {
		if (!IsIdle(aChannel) || IsInterruptPending(channel))
			channel.iPending = &aNewHdr;
		else
			Start(channel, aNewHdr);
	}
	NKern::RestoreInterrupts(irq);
}

void TPmb8876Dmac::UnlinkHwDes(const TDmaChannel& /*aChannel*/, SDmaDesHdr& aHdr) {
	TDmaDesc* pD = HdrToHwDes(aHdr);
	pD->iLli = 0;
	pD->iControl |= DMAC_CH_CONTROL_I;
}

inline TDmaDesc* TPmb8876Dmac::HdrToHwDes(const SDmaDesHdr& aHdr) {
	return static_cast<TDmaDesc*>(TDmac::HdrToHwDes(aHdr));
}

TBool TPmb8876Dmac::IsInterruptPending(const TPmb8876SgChannel& aChannel) {
	TUint32 channelBit = 1u << aChannel.iClient->iChannel;
	TUint32 status = DMAC_TC_STATUS | DMAC_ERR_STATUS;
	return (status & channelBit) != 0;
}

void TPmb8876Dmac::TcIsr(TAny* aChannel) {
	TPmb8876SgChannel& channel = *static_cast<TPmb8876SgChannel*>(aChannel);
	TUint32 channelBit = 1u << channel.iClient->iChannel;
	if ((DMAC_TC_STATUS & channelBit) == 0)
		return;

	DMAC_TC_CLEAR = channelBit;
	Controller.StartPending(channel);
	HandleIsr(channel, EDmaCallbackRequestCompletion, ETrue);
}

void TPmb8876Dmac::ErrIsr(TAny* aThis) {
	TPmb8876Dmac& me = *static_cast<TPmb8876Dmac*>(aThis);
	TUint32 status = DMAC_ERR_STATUS;
	for (TInt i = 0; i < EDmaChannelCount; ++i) {
		TPmb8876SgChannel& channel = me.iChannels[i];
		TUint32 channelBit = 1u << channel.iClient->iChannel;
		if ((status & channelBit) == 0)
			continue;

		DMAC_ERR_CLEAR = channelBit;
		me.StartPending(channel);
		HandleIsr(channel, EDmaCallbackRequestCompletion, EFalse);
	}
}

TDmaChannel* DmaChannelMgr::Open(TUint32 aOpenId, TBool aDynChannel, TUint aPriority) {
	__KTRACE_OPT(KDMA, Kern::Printf(">DmaChannelMgr::Open aOpenId=%d", aOpenId));
	if (aDynChannel || aOpenId >= static_cast<TUint32>(EDmaChannelCount))
		return NULL;

	TPmb8876SgChannel* pC = Controller.iChannels + aOpenId;
	if (pC->IsOpened())
		return NULL;

	if (pC->iClock.Open(EClkDma) != KErrNone)
		return NULL;
	if (pC->iClock.Enable() != KErrNone) {
		pC->iClock.Close();
		return NULL;
	}
	pC->iController = &Controller;
	pC->iDmacCaps = &TPmb8876Dmac::KCaps;
	pC->iPslId = aOpenId;
	pC->iDynChannel = EFalse;
	pC->iPriority = aPriority;
	return pC;
}

void DmaChannelMgr::Close(TDmaChannel* aChannel) {
	static_cast<TPmb8876SgChannel*>(aChannel)->iClock.Close();
}

TInt DmaChannelMgr::StaticExtension(TInt /*aCmd*/, TAny* /*aArg*/) {
	return KErrNotSupported;
}

DECLARE_STANDARD_EXTENSION() {
	__KTRACE_OPT2(KBOOT, KDMA, Kern::Printf("Starting DMA Extension"));
	TInt r = DmaChannelMgr::Initialise();
	if (r != KErrNone)
		return r;
	return Controller.Create();
}
