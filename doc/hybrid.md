# Hybrid ROM with a donor user side

The hybrid ROM runs the user side of a Nokia S60 3rd Edition firmware (the donor) on our kernel and base services.
Tested with the Nokia N73 RM-133 v4.0839.42 package.
The donor's files never go into the repository: give the build your own copy of the firmware package.

## Build

```sh
export BOARD=siemens-el71_32m
export SIMBA_BASE_FULLFLASH=/path/to/EL71.bin
export SIMBA_DONOR=/path/to/N73_RM-133_4.0839.42.2.1_Me_AR
tools/build-bootstrap.sh && tools/build-kernel.sh && tools/build-user.sh
tools/build-hybrid.sh
tools/run.sh build/simba-hybrid-sg2-32m.bin build/hybrid/run.log
```

- `SIMBA_DONOR` is the directory with the firmware's `.fpsx` (or `.C00`) and ROFX `.V08` files.
- `tools/donor-extract.py` unpacks it once into `build/donor`: the core XIP ROM `core.rom` and the files of the ROFS and ROFX images.
- `tools/donor-obey.py` lists the ROFS and ROFX files for our ROM part, `tools/romlink.py` links our part to the donor's core ROM.
- The output is `build/simba-hybrid-<image>.bin`, a fullflash for pmb887x-emu.

## First boot on the EL71 32 MiB emulator

The RM-133 hybrid with DSP Mask ROM 0801 reaches the S60 standby screen in the Offline profile without a SIM.
The ROM uses the donor's standard key storage on Siemens hardware. The BB5-specific module requires a Nokia driver absent on the EL71.
The emulator starts headless. For a test with a display capture, pass a local QMP socket after the serial log argument.

Use the right soft key (F2) to skip city selection, then accept the time and date with the navigation key (keypad Enter) or the left soft key (F1).
Decline the tutorial with F2. F5 opens Menu, the arrow keys move the selection and F2 returns to standby.

## Limits

- The hybrid ROM is about 61 MB: it needs the `siemens-el71_32m` board of pmb887x-emu (32 MiB RAM, 128 MiB flash), which no real phone has.
- Media, installation packages and the languages but English stay out of the ROM.
- The donor's window server configuration is changed to one portrait screen mode in 16-bit colour.
- The ISI model describes a phone without a SIM, with no pending security code, no alternate line and no network registration or data contexts. It has no SIM file store or support for network attachment.
- The EL71 self-tests check DSP startup, a live DSP command, factory identity and battery readings. The original Nokia group definitions remain unknown.
- Hwa supports TestServer trace masks and EAP component registration and removal for the basic stream mode. Mixing, codecs and PCM playback remain unsupported.
- The ISI audio service stores the routing parameters used at boot. Unsupported parameters, including the DosServer query for 0x06/0x01, return an error.
- Faxmodem, UsbWatcher, usbman and CalendarServerThread still report errors during startup.
- See the [RM-133 boot trace](rm133-bridge-stage.md) for the observed startup sequence and remaining work.

## Focused TextShell regressions

```sh
export BOARD=siemens-el71_32m
python3 tools/mmpbuild.py build -I baseport/siemens-sg2 baseport/drivers/s60hwa/test/catalog.mmp
python3 tools/mmpbuild.py build -I baseport/siemens-sg2 baseport/drivers/isi/test/audio.mmp
python3 tools/mmpbuild.py build -I baseport/siemens-sg2 baseport/drivers/isi/test/startup.mmp
```

Build a separate TextShell ROM for each test, using its executable as the source for `\sys\bin\eshell.exe` and keeping the system files from `system.oby`.

- For `hwacatalogtest.exe`, include both Hwa device lines from `hybrid.oby` and the donor's `baseimage.dof` at `\resource\plugins\baseimage.dof`. Expect `Hwa catalog regression result 0` for the catalog, image and processor validation, descriptor sizes, loader teardown, TestServer messages and EAP stream ownership.
- For `isiaudiotest.exe`, include the `_sg2_isi.dll` extension line from `hybrid.oby`. Expect `ISI audio regression result 0` for channel ownership, client lifetime, queued replies and cancellation across ISC close, per-device parameters, resets, mask updates, readback and atomic rejection of failed writes.
- For `isistartuptest.exe`, include the same `_sg2_isi.dll` line and use an EL71 fullflash with readable factory identity. Expect `ISI startup regression result 0` for SIM absence, security, line selection, network and packet status, self-tests and rejection of a truncated MTC state request.
