#!/bin/sh
# Build HTI, the Harmonized Test Interface of S60, for the RM-170 image of the end-to-end tests.
set -eu
cd "$(dirname "$0")/.."
MMPBUILD="python3 tools/mmpbuild.py"
HTI=symbian/oss.FCL.sf.os.ostesttools/testconns/hti
SERVICES="$HTI/HtiServicePlugins"
HTI_UI=symbian/oss.FCL.sf.app.testtools/testconnuis/htiui
UI_SERVICES="$HTI_UI/HtiServicePlugins"
PUBLIC_API=symbian/oss.API_REF.Public_API/epoc32/include
PACKAGE=symbian/oss.FCL.sf
OUT=build/hti
INCLUDE="$OUT/epoc32/include"
PLATFORM="$INCLUDE/platform"

# The headers of S60 and HTI stay out of build/epoc32, where the other images would find them.
rm -rf "$OUT"
$MMPBUILD export --to "$OUT" \
	"$HTI/hti_plat/group/bld.inf" \
	$PACKAGE.app.messaging/email/pop3andsmtpmtm/clientmtms/group/bld.inf \
	$PACKAGE.app.messaging/messagingappbase/obexmtms/obexmtm/obexclient/group/BLD.INF \
	$PACKAGE.app.messaging/mobilemessaging/smsmtm/clientmtm/group/bld.inf \
	$PACKAGE.app.messaging/msg_plat/mms_server_settings_api/group/bld.inf \
	$PACKAGE.mw.appinstall/appinstall_plat/sw_installer_launcher_api/group/bld.inf \
	$PACKAGE.mw.appinstall/installationservices/swi/group_ncp/bld.inf \
	$PACKAGE.mw.appinstall/installationservices/swcomponentregistry/group/bld.inf \
	$PACKAGE.mw.appsupport/appfw/apparchitecture/group/bld.inf \
	$PACKAGE.mw.appsupport/appsupport_pub/network_status_api/group/bld.inf \
	$PACKAGE.mw.classicui/classicui_plat/avkon_ui_server_api/group/bld.inf \
	$PACKAGE.mw.classicui/commonuisupport/uikon/group_ncp/bld.inf \
	$PACKAGE.mw.classicui/commonuisupport/uilaf/GROUP/bld.inf \
	$PACKAGE.mw.drm/drm_plat/drm_legacy_api/group/bld.inf \
	$PACKAGE.mw.drm/drm_plat/drm_rights_api/group/bld.inf \
	$PACKAGE.mw.messagingmw/messagingfw/biomsgfw/BIFU/BLD.INF \
	$PACKAGE.mw.messagingmw/messagingfw/msgsrvnstore/server/group/bld.inf \
	$PACKAGE.mw.messagingmw/msgfw_pub/send_ui_api/group/bld.inf \
	$PACKAGE.mw.uiresources/uiresources_plat/extended_skins_api/group/bld.inf \
	$PACKAGE.mw.uiresources/uiresources_plat/personalisation_and_skins_settings_api/group/bld.inf \
	$PACKAGE.mw.uiresources/uiresources_plat/wallpaper_configuration_api/group/bld.inf \
	$PACKAGE.mw.uiresources/uiresources_pub/skins_api/group/bld.inf \
	$PACKAGE.os.cellularsrv/telephonyserver/etelmultimode/group/bld.inf \
	$PACKAGE.os.cellularsrv/telephonyserver/etelpacketdata/group/bld.inf \
	$PACKAGE.os.cellularsrv/telephonyserver/etelserverandcore/group/bld.inf \
	$PACKAGE.os.cellularsrv/telephonyserverplugins/common_tsy/group/bld.inf \
	$PACKAGE.os.commsfw/commsfwsupport/commselements/Helpers/group/bld.inf \
	$PACKAGE.os.commsfw/commsfwsupport/commselements/NetMeta/group/bld.inf \
	$PACKAGE.os.commsfw/commsfwsupport/commselements/serverden/group/bld.inf \
	$PACKAGE.os.commsfw/datacommsserver/esockserver/compatibility_headers/group/bld.inf \
	$PACKAGE.os.devicesrv/devicesrv_plat/display_language_definition_api/group/bld.inf \
	$PACKAGE.os.devicesrv/devicesrv_plat/syslangutil_api/group/bld.inf \
	$PACKAGE.os.devicesrv/resourcemgmt/hwresourcesmgr/group/bld.inf \
	$PACKAGE.os.devicesrv/sysstatemgmt/systemstatereferenceplugins/clayer/group/bld.inf \
	$PACKAGE.os.mmaudio/mmaudio_plat/audio_policy_header_api/group/bld.inf \
	$PACKAGE.os.mmaudio/mmlibs/mmfw/group/bld.inf \
	$PACKAGE.os.security/contentmgmt/contentaccessfwfordrm/group/bld.inf \
	$PACKAGE.os.persistentdata/featuremgmt/featuremgr/group/bld.inf \
	$PACKAGE.os.persistentdata/loggingservices/filelogger/group/bld.inf \
	$PACKAGE.os.textandloc/textrendering/texthandling/group/bld.inf

# The bld.inf file of esockserver includes ../etc/bld.inf, which is ../etc/BLD.INF.
cp $PACKAGE.os.commsfw/datacommsserver/esockserver/inc/ES_SOCK.INL "$INCLUDE/es_sock.inl"
# logwrap.h includes the resource identifiers of the event logger, and HTI uses none of them.
: > "$INCLUDE/logwrap.rsg"

includes="$PLATFORM $PLATFORM/mw $PLATFORM/app $PLATFORM/ssm $PLATFORM/hwrm $PLATFORM/featmgr $PLATFORM/ctsy
	$INCLUDE $INCLUDE/mw $INCLUDE/app $PUBLIC_API $PUBLIC_API/mw $PUBLIC_API/app"
# shellcheck disable=SC2086
python3 tools/header-links.py --source "$HTI" --source "$HTI_UI" "$OUT/links" $includes
headers="--headers $OUT/links"
for directory in $includes; do
	headers="$headers --headers $directory"
done

$MMPBUILD build baseport/drivers/s60import/simba_*.mmp baseport/drivers/s60import/donor/*.mmp \
	tests/hl/import/*.mmp tests/hti/import/*.mmp
# shellcheck disable=SC2086
$MMPBUILD build $headers --library simba_drtaeabi.lib --library simba_scppnwdl.lib \
	"$HTI/HtiCfg/group/HtiCfg.mmp" \
	"$HTI/HtiFramework/group/HtiFramework.mmp" \
	"$HTI/HtiAutoStart/group/HtiAutoStart.mmp" \
	"$HTI/HtiCommPlugins/HtiSerialCommPlugin/group/HtiSerialCommEcomPlugin.mmp" \
	"$SERVICES/HtiAppServicePlugin/group/HtiAppServicePlugin.mmp" \
	"$SERVICES/HtiEchoServicePlugin/group/HtiEchoServicePlugin.mmp" \
	"$SERVICES/HtiFtpServicePlugin/group/HtiFtpServicePlugin.mmp" \
	"$HTI_UI/HtiDeviceReboot/group/HtiDeviceReboot.mmp" \
	"$HTI_UI/HtiStartupWait/group/HtiStartupWait.mmp" \
	"$UI_SERVICES/HtiAppServicePlugin/group/HtiAppControl.mmp" \
	"$UI_SERVICES/HtiAudioServicePlugin/group/HtiAudioServicePlugin.mmp" \
	"$UI_SERVICES/HtiCameraServicePlugin/group/HtiCameraServicePlugin.mmp" \
	"$UI_SERVICES/HtiKeyEventServicePlugin/group/HtiKeyEventServicePlugin.mmp" \
	"$UI_SERVICES/HtiMessagesServicePlugin/group/HtiMessagesServicePlugin.mmp" \
	"$UI_SERVICES/HtiPIMServicePlugin/group/HtiNpdHlp.mmp" \
	"$UI_SERVICES/HtiPIMServicePlugin/group/HtiPIMServicePlugin.mmp" \
	"$UI_SERVICES/HtiScreenshotServicePlugin/group/HtiScreenshotServicePlugin.mmp" \
	"$UI_SERVICES/HtiSysInfoServicePlugin/group/HtiSysInfoServicePlugin.mmp"
