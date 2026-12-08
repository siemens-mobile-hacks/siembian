#!/bin/sh
# Build the user side of the TextShell ROM with tools/mmpbuild.py, after the kernel side: the GCCE run-time
# DLLs, euser, the file server, the domain manager, the text window server and shell, and the PMB8876 HAL
# and keyboard data. Import libraries come from frozen .def files first, as Raptor builds them, so that the
# run-time DLLs can link against each other.
set -eu
cd "$(dirname "$0")/.."
KERNELHWSRV=symbian/oss.FCL.sf.os.kernelhwsrv
EKA="$KERNELHWSRV/kernel/eka"
F32="$KERNELHWSRV/userlibandfileserver/fileserver"
DOMAINMGR="$KERNELHWSRV/userlibandfileserver/domainmgr"
MMPBUILD="python3 tools/mmpbuild.py"

$MMPBUILD export "$F32/group/bld.inf" "$F32/sfat32/bld.inf" "$DOMAINMGR/group/bld.inf"
$MMPBUILD extension baseport/pmb8876/bld.inf
for mmp in "$EKA/euser/euser_lib.mmp" "$EKA/compsupp/symcpp/scppnwdl_lib.mmp" \
		"$KERNELHWSRV/halservices/hal/src/hal_lib.mmp" "$EKA/euser/epoc/edllstub.mmp" "$EKA/euser/edll.mmp" \
		"$EKA/euser/eexe.mmp" "$EKA/compsupp/gcce/drtaeabi.mmp" "$EKA/compsupp/symcpp/scppnwdl.mmp" \
		"$EKA/euser/euser.mmp" "$F32/sfsrv/efsrv.mmp" "$F32/sfile/efile.mmp" "$DOMAINMGR/group/domaincli.mmp" \
		"$DOMAINMGR/group/domainsrv.mmp" "$DOMAINMGR/group/domainpolicy.mmp" "$F32/estart/estart.mmp" \
		"$EKA/ewsrv/econs.mmp" "$EKA/ewsrv/ektran.mmp" "$EKA/ewsrv/ewsrv.mmp" "$EKA/drivers/edisp/edisp.mmp" \
		"$F32/etshell/eshell.mmp" "$F32/sfat32/efat32.mmp" baseport/pmb8876/hal/hal.mmp baseport/pmb8876/ekdata.mmp; do
	$MMPBUILD build -I "$F32/group" -I "$DOMAINMGR/group" -I baseport/pmb8876 "$mmp"
done
