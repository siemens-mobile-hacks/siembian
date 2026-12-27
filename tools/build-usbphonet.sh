#!/bin/sh
# Build the USB Phonet link of SymbianSource, which takes the place of Nokia's USBISA.LDD in the PC Suite mode.
set -eu
cd "$(dirname "$0")/.."
. tools/board.sh
MMPBUILD="python3 tools/mmpbuild.py"
SOURCES=symbian/FCL.sf.incubator.modemadaptation/connectivitylayer/usbphonetlink
USBMGR=symbian/oss.FCL.sf.os.usb/usbmgmt/usbmgr
PUBLIC_API=symbian/oss.API_REF.Public_API/epoc32/include
LINKS=build/usbphonet/links
DRIVER=baseport/drivers/usbphonet

includes="$SOURCES/usbpnserver_exe/traces $USBMGR/device/classcontroller/public $USBMGR/usbman/server/public
	$USBMGR/usbman/client/public build/epoc32/include $PUBLIC_API"
# shellcheck disable=SC2086
python3 tools/header-links.py --source "$SOURCES" --source "$USBMGR/device/classcontroller/public" "$LINKS" $includes
headers="--headers $LINKS"
for directory in $includes; do
	headers="$headers --headers $directory"
done

$MMPBUILD build baseport/drivers/s60import/*.mmp
# shellcheck disable=SC2086
$MMPBUILD build -I "$VARIANT_DIR" $headers --library simba_drtaeabi.lib --library simba_scppnwdl.lib \
	$DRIVER/usbpnserver.mmp $DRIVER/usbpnclient.mmp $DRIVER/usbpnclasscontroller.mmp
