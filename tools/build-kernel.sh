#!/bin/sh
# Build the kernel side of the ROM with tools/mmpbuild.py: the epoc32 tree (product configuration, exports,
# generated headers), the kernel libraries, the kernel, its import library, the PMB8876 ASSP and DMA extension,
# the board variant (BOARD, tools/board.sh) with its LCD and keyboard extensions, the local media subsystem with
# the internal RAM drive, and EXSTART.
set -eu
cd "$(dirname "$0")/.."
. tools/board.sh
KERNELHWSRV=symbian/oss.FCL.sf.os.kernelhwsrv
EKA="$KERNELHWSRV/kernel/eka"
MMPBUILD="python3 tools/mmpbuild.py"

$MMPBUILD prepare
$MMPBUILD export "$EKA/bld.inf" "$EKA/drivers/locmedia/bld.inf" "$EKA/compsupp/bld.inf" "$KERNELHWSRV/halservices/hal/bld.inf" "$VARIANT_DIR/bld.inf"
$MMPBUILD extension "$EKA/bld.inf"
$MMPBUILD extension baseport/siemens/siemens.inf
for mmp in "$EKA/compsupp/gcce/ksrt_gcce.mmp" "$EKA/kernel/kc_exe.mmp" "$EKA/kernel/evar.mmp" \
		"$EKA/kernel/eext.mmp" "$EKA/kernel/edev.mmp" "$EKA/kernel/ekern_lib.mmp" "$EKA/kernel/ekern.mmp" \
		baseport/pmb8876/kapmb8876.mmp "$EKA/drivers/resourceman/resmanpsl_lib.mmp" "$EKA/drivers/resourceman/resman_lib.mmp" \
		baseport/pmb8876/resmanpsl.mmp "$EKA/drivers/dma/dma2_lib.mmp" baseport/pmb8876/dma.mmp baseport/pmb8876/gpio.mmp \
		"$EKA/drivers/iic/iic.mmp" baseport/pmb8876/i2c.mmp baseport/siemens/pasic/pasic.mmp baseport/siemens/power.mmp "$EKA/drivers/ecomm/ecomm.mmp" baseport/pmb8876/uart.mmp \
		baseport/siemens/siemens.mmp "$VARIANT_DIR/ecust.mmp" baseport/siemens/dsp.mmp "$VARIANT_DIR/lcd.mmp" "$VARIANT_DIR/ekeyb.mmp" "$EKA/drivers/locmedia/elocd.mmp" \
		"$EKA/drivers/pbus/mmc/sdcard/sdcard3c/epbussd.mmp" \
		"$EKA/drivers/pbus/mmc/epbusmmc.mmp" "$EKA/drivers/medmmc/emmcptn_lib.mmp" "$EKA/drivers/medmmc/emmcptn.mmp" \
		"$EKA/drivers/medmmc/medmmc.mmp" "$VARIANT_DIR/mci.mmp" "$VARIANT_DIR/mednor.mmp" "$VARIANT_DIR/medrofs.mmp" \
		"$VARIANT_DIR/ehwaomap.mmp" "$VARIANT_DIR/ehwa.mmp" "$VARIANT_DIR/s60display.mmp" "$VARIANT_DIR/aamdaifdriver.mmp" "$VARIANT_DIR/isi.mmp" \
		"$EKA/kernel/exstart.mmp"; do
	$MMPBUILD build -I "$VARIANT_DIR" "$mmp"
done
