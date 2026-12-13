#ifndef __PMB8876_DMA_H__
#define __PMB8876_DMA_H__

const TInt KMaxDifDmaRows = 160;

enum TPmb8876DmaChannel {
	EDmaChannelDifTx,
	EDmaChannelMciRx,
	EDmaChannelMciTx,
	EDmaChannelSim,
	EDmaChannelFill,
	EDmaChannelCount
};

#endif
