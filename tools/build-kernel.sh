#!/bin/sh
# Build the kernel side of the ROM with tools/mmpbuild.py: the epoc32 tree (product configuration, exports,
# generated headers), the kernel libraries, the kernel, its import library, the PMB8876 variant, the DMA and LCD
# extensions, the keyboard, the local media subsystem with the internal RAM drive, and EXSTART.
set -eu
cd "$(dirname "$0")/.."
KERNELHWSRV=symbian/oss.FCL.sf.os.kernelhwsrv
EKA="$KERNELHWSRV/kernel/eka"
MMPBUILD="python3 tools/mmpbuild.py"

$MMPBUILD prepare
$MMPBUILD export "$EKA/bld.inf" "$EKA/compsupp/bld.inf" "$KERNELHWSRV/halservices/hal/bld.inf" baseport/pmb8876/bld.inf
$MMPBUILD extension "$EKA/bld.inf"
for mmp in "$EKA/compsupp/gcce/ksrt_gcce.mmp" "$EKA/kernel/kc_exe.mmp" "$EKA/kernel/evar.mmp" \
		"$EKA/kernel/eext.mmp" "$EKA/kernel/edev.mmp" "$EKA/kernel/ekern_lib.mmp" "$EKA/kernel/ekern.mmp" \
		baseport/pmb8876/kapmb8876.mmp "$EKA/drivers/dma/dma2_lib.mmp" baseport/pmb8876/dma.mmp \
		baseport/pmb8876/lcd.mmp baseport/pmb8876/ekeyb.mmp "$EKA/drivers/locmedia/elocd.mmp" \
		"$EKA/drivers/medint/medint.mmp" "$EKA/kernel/exstart.mmp"; do
	$MMPBUILD build -I baseport/pmb8876 "$mmp"
done
