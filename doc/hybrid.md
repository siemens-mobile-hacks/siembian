# Hybrid ROM with a donor user side

The hybrid ROM runs the user side of a Nokia S60 3rd Edition firmware (the donor) on our kernel and base services.
The default donor is the Nokia N73 RM-133 v4.0839.42. The E50 build is experimental.
The donor's files never go into the repository: give the build your own copy of the firmware package.

## E50 on the EL71 16/64 emulator

Use the Nokia E50 RM-170 v07.36 package containing `RM170p_0736.C01` and `RM170p_0736.L14` and install the host library `liblz4.so.1`.

```sh
export BOARD=siemens-el71
export SIMBA_BASE_FULLFLASH=/path/to/EL71.bin
export SIMBA_DONOR=/path/to/RM-170
tools/build-bootstrap.sh && tools/build-kernel.sh && tools/build-user.sh
tools/build-hybrid.sh --rm170
tools/run.sh build/simba-hybrid-rm170-sg2-16m.bin build/hybrid-rm170/run.log
```

The XIP files stay at their ROM addresses in NOR. The complete ROFS and ROFx volume keeps its original offsets and files, including media and languages. The build adjusts `Wsini.ini` for the EL71 portrait display.
The last bytes of the ROM contain independent 16 KiB LZ4 blocks, a little-endian 32-bit offset table including the end offset, `RFL4` and the uncompressed byte count. Blocks that do not shrink are stored verbatim.
`medrofs.pdd` exposes local drive 2 with one decompressed block in RAM. The standard ROFS and Composite file systems combine it with the XIP tree on `Z:`. No SD card is required.

- The 38 MiB volume takes 25.65 MiB including the index. The linked ROM takes 54.38 MiB of the 54.5 MiB allowance starting at flash offset `0x80000`.
- `C:` occupies `0x3700000` through `0x3f3ffff` on 64 MiB flash. The test boot reported 7,820,456 free bytes after formatting. Changing from the TextShell layout moves the start of `C:` and can destroy existing data. Build from a backup and use the emulator.
- The E50 display client 1.1.1063 uses 88 bytes for control 11 and word 12 for 64K colour. The N73 client 1.1.1071 uses 92 bytes and word 13. The sizes and indices come from the donor `r_display.dll` and `ScDv.dll`.
- The window server displays the Nokia logo. The hybrid excludes the donor kernel drivers. Loading `AAMdaifDriver.ldd` returns `KErrNotFound` and `!AudioServer` exits with `MdaifApi Panic 2`. Hardware boot is untested.
- The linker reports unresolved references in 14 donor modules.

For the storage regression, keep the same build environment and run the test image in place of S60 startup.

```sh
tools/build-hybrid.sh --rm170-test
tools/run.sh build/simba-hybrid-rm170-test-sg2-16m.bin build/hybrid-rm170-test/run.log
```

Expect `ROFS PASS` on the serial port. The test verifies `Z:` is composite, the kernel is in ROM, `C:` is mounted, and files from both ROFS layers have the expected CRC32. It reads the entire write-protected local drive in unaligned chunks and checks CRC32 `9f4c3a43` for this donor and display configuration.

## N73 build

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

## N73 limits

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
python3 tools/mmpbuild.py build -I baseport/siemens-sg2 baseport/drivers/s60display/test/layout.mmp
python3 tools/mmpbuild.py build -I baseport/siemens-sg2 baseport/drivers/s60hwa/test/catalog.mmp
python3 tools/mmpbuild.py build -I baseport/siemens-sg2 baseport/drivers/isi/test/audio.mmp
python3 tools/mmpbuild.py build -I baseport/siemens-sg2 baseport/drivers/isi/test/startup.mmp
```

Build a separate TextShell ROM for each test, using its executable as the source for `\sys\bin\eshell.exe` and keeping the system files from `system.oby`.

- For `displaylayout.exe`, include the `d_display.ldd` line from `hybrid.oby`. Expect `Display layout regression result 0` for E50 and N73 version selection, response sizes, colour flags and rotation controls.
- For `hwacatalogtest.exe`, include both Hwa device lines from `hybrid.oby` and the donor's `baseimage.dof` at `\resource\plugins\baseimage.dof`. Expect `Hwa catalog regression result 0` for the catalog, image and processor validation, descriptor sizes, loader teardown, TestServer messages and EAP stream ownership.
- For `isiaudiotest.exe`, include the `_sg2_isi.dll` extension line from `hybrid.oby`. Expect `ISI audio regression result 0` for channel ownership, client lifetime, queued replies and cancellation across ISC close, per-device parameters, resets, mask updates, readback and atomic rejection of failed writes.
- For `isistartuptest.exe`, include the same `_sg2_isi.dll` line and use an EL71 fullflash with readable factory identity. Expect `ISI startup regression result 0` for SIM absence, security, line selection, network and packet status, self-tests and rejection of a truncated MTC state request.
