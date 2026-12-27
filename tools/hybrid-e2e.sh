# Sourced by build-hybrid.sh: add HTI, which lets the end-to-end tests control S60 over USART0.
tools/build-hti.sh
plugins="HtiAutoStart HtiSerialCommEcomPlugin HtiAppServicePlugin HtiAudioServicePlugin HtiCameraServicePlugin
	HtiEchoServicePlugin HtiFtpServicePlugin HtiKeyEventServicePlugin HtiMessagesServicePlugin HtiPIMServicePlugin
	HtiScreenshotServicePlugin HtiSysInfoServicePlugin"
files="HtiCfg.dll HtiFramework.exe HtiStartupWait.dll HtiAppControl.dll HtiDeviceRebootUI.exe HtiNpdHlp.exe"
{
	# An executable that imports a DLL of the donor cannot run in place, so the loader copies it to RAM.
	for file in $files; do
		echo "data= build/epoc32/release/armv5/urel/$file \\sys\\bin\\$file"
	done
	for plugin in $plugins; do
		echo "data= build/epoc32/release/armv5/urel/$plugin.dll \\sys\\bin\\$plugin.dll"
	done
	echo 'data= tests/hti/hti.cfg \hti.cfg'
} >> "$OUT/files.oby"
# shellcheck disable=SC2086
python3 tools/ecom-register.py "$DONOR/rofs.img" $plugins
