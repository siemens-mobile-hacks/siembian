# Siembian

Symbian OS for PMB8876 phones.

[PMB8876 clocks](CLOCKS.md) covers the kernel request API, CPU floors,
standby constraints, hardware evidence and diagnostic tests.

## Build on Linux

Requires g++ with 32-bit support, Arm GNU Toolchain 14.2 (`arm-none-eabi`), Python 3, Perl, GNU Make, curl and xxd.
The speaker driver also needs `teak-assembler` from
<https://github.com/siemens-mobile-hacks/teakra> on PATH.

```sh
git clone --recurse-submodules https://github.com/siemens-mobile-hacks/siembian.git   # about 4 GB
cd siembian

tools/build-hosttools.sh
tools/build-binutils.sh
tools/build-gcc-runtime.sh

export BOARD=siemens-el71
export SIMBA_BASE_FULLFLASH=/path/to/EL71.bin

tools/build-bootstrap.sh
tools/build-kernel.sh
tools/build-user.sh
tools/build-rom.sh
```

The kernel build extracts the Siemens MIDI bank and synthesis tables from
`SIMBA_BASE_FULLFLASH`. Use a 64 MiB EL71 or E71 v45 fullflash. The extractor
checks the firmware identity and table hashes before writing generated
includes under `build/epoc32/include`.

TextShell output is `build/simba-sg2-16m.bin`.

The SG2 bootstrap reserves the first 64 KiB of the ROM. All SG2 images
report SIEMENS EL71 version 00 for emulator autodetection. Select
`--device siemens-e71` or `--device siemens-el71_32m` explicitly when
running those variants. The Siemens
v2.0 table provides the read-only BKEY callback for EL71 and E71.
Bootcore handles authorization. The write service remains unavailable.
Run `python3 tools/check-bootcore.py build/simba-sg2-16m.bin`
to check the entry point, table and directory placement in a fullflash.
The same check accepts SG2 hybrid images and EL71 firmware slices
starting at 0xA0080000. A layout pass does not establish that the phone
can be reflashed. If your recovery procedure depends on the firmware
BKEY service, keep the stock firmware installed.

On 64 MiB phones the Symbian ROM overlaps the stock file systems. When the
remaining C: area contains only recognized FFS_0, FFS_1, FFS_2 blocks or fully erased blocks,
mkflash.py erases the stock blocks in the output image so Symbian can format
FFS_C on first boot. If any block has an FFS_C header or an unrecognized header,
the builder preserves the entire C: area. Keep the original phone dump as a backup.

### Drives and file names

D: is the Symbian RAM drive for temporary files. ESTART formats it on
cold boot. Local drive 3 uses medint.pdd and FAT. C: stays on SieFFS,
E: uses the SD card and the RM-170 composite Z: uses local drive 2 for ROFS.

By default C: uses the Symbian limit of 256 UTF-16 code units for the
full path. The drive and root separator (`C:\`) leave 253 units for a
file name including its extension. Subdirectories reduce that budget.
SieFFS also limits the path to 64 components.

The private FFS_C volume uses `SIEFFS_NAME_MAX=256` and
`SIEFFS_PATH_MAX=1024` (UTF-8 bytes including the terminator). Build
host tools with the same [SieFFS build limits](third_party/sieffs/doc/build-limits.md).

```sh
make -C third_party/sieffs SIEFFS_NAME_MAX=256 SIEFFS_PATH_MAX=1024 img
```

To impose a shorter component limit on C: only, set `F32_MAX_SYSTEM_NAME`
to 1 through 253 before running `tools/build-kernel.sh`. Very short limits
can prevent startup. Unset the variable to restore the Symbian default.
Rebuild F32 with the same generated product header.

```sh
unset F32_MAX_SYSTEM_NAME
tools/build-kernel.sh
tools/build-user.sh
tools/build-rom.sh
```

### Low-level tests

The test image is TextShell with every test of `tests/ll` and a runner that prints TAP to USART0. C: is a RAM drive, so the tests do not touch the files of the phone.

```sh
tools/build-tests.sh
tools/test.sh                           # QEMU, from RAM through preloader89
tools/test.sh --nor                     # QEMU, from the flash
tools/test.sh --phone /dev/ttyUSB0      # EL71, from RAM
tools/test.sh --nor t_sd t_uart         # only these tests
```

Build the bootstrap, the kernel and the user side for `siemens-el71` first, with `SIMBA_BASE_FULLFLASH` set. The runner needs Node.js 22.18 or newer and pnpm. To add a test, create `tests/ll/NAME/t_NAME.mmp`. A kernel-side part goes to `tests/ll/NAME/d_NAME.mmp`. Tests that write to the SD card or the flash, or change the SIM, run only in QEMU and are skipped on a phone.

### High-level tests

The tests of `tests/hl` need Nokia's libraries or the drives of the RM-170 image, so they run inside it, in the place of the S60 start.

```sh
tools/build-hybrid.sh --rm170-tests
tools/test.sh --hl
```

The image needs the same files as [RM-170](#nokia-e50-rm-170) and `ffmpeg`. It runs only in QEMU. A test imports a Nokia DLL through a partial `.def` file in `tests/hl/import`.

### End-to-end tests

The scenarios of `tests/host/e2e` use the complete RM-170 image as a user does. The runner presses the keys and reads the screen, the sound and the memory card in QEMU. HTI, the Harmonized Test Interface of S60, runs on the phone, prepares data and tells which application is in front. It gives full control over the phone through USART0, so only this image has it.

```sh
tools/build-hybrid.sh --rm170-e2e
tools/e2e.sh                            # every scenario
tools/e2e.sh music card                 # only these scenarios
```

The image needs the same files as the high-level tests, the runner also needs `mtools` and `mkfs.fat`. It runs only in QEMU. After a failure the last screen and the log are in `build/e2e`. To add a scenario, create `tests/host/e2e/NAME.scenario.ts`.

### SD card slot

EL71 and E71 have no hot plug, and MMCI_CD is wired to DAT3, which is low while the card supply is off. So the first access to E: powers the slot and identifies the card. A slot without a card stays empty until the phone restarts.

A board with a card detect line returns its own `DMMCMediaChange` from `MciBoardNewMediaChange()` and reports the insertion and the removal through it.

### Recovering an interrupted RFs::Replace

On FFS_C the file server serializes replacements. A power cut between two
completed renames can leave the destination missing even when each rename
is individually recoverable. The adapter records the replacement before
moving either file when the destination already exists. It reserves two
names in the root. `$271081024.0` holds the destination path, both object
IDs and their CRC-32. `$271081024.1` holds the original destination until
the source takes its name. The number is the decimal UID of sieffs.fsy.
Keep these names free on existing volumes.

After SieFFS repairs its directory entries, the adapter checks the IDs
before exposing the volume. It restores the original if the destination
is missing, or removes the backup if the replacement owns the name.
It removes the log last, so another interruption can repeat recovery.
An unreadable log, a CRC mismatch or conflicting IDs stop the mount
without formatting. For volumes interrupted on the withdrawn build
`f2fd6fd`, finish recovery with that build before upgrading. Its log
has no checksum and this version rejects it.
An I/O error can occur after the new name is already durable.

### Nokia E50 (RM-170)

See [SIM support](SIM.md) for virtual card profiles and supported services.

The research documents mention tests that no longer exist. Commit 137e5f3 still has all of them.

Requires `liblz4.so.1` and the firmware files `RM170p_0736.C01` and `RM170p_0736.L14`.

```sh
export SIMBA_DONOR=/path/to/RM-170
tools/build-hybrid.sh --rm170
```

The RM-170 image uses Simba DevSound. The build recompiles DSP and
ISI drivers under `build/hybrid-rm170` and verifies the linked audio
components. `--rm170-donor` restores the previous Nokia comparison with
native playback adaptations. `--rm170-48k` selects the original 48 kHz
mixer. All three write `build/simba-hybrid-rm170-sg2-16m.bin` on a
16 MiB board. The two donor builds reuse the kernel drivers. Refresh
those after driver changes.

```sh
python3 tools/mmpbuild.py build -I baseport/siemens baseport/siemens/dsp.mmp baseport/siemens/isi.mmp
```

#### Camera

The RM-170 build provides ECam over the SG2 camera driver. The board controls
the sensor supply and CLKOUT2. The IIC channel switches pins for a complete
sensor transaction and restores the PASIC route on completion or timeout.
The driver probes OV9650 (PID/VER 0x9652) and captures planar Y, Cb, Cr
through the PMB8876 CIF. The emulator's E71 board has this sensor.

Build the kernel and user side first. For an E71 in QEMU use an E71 v45
base image, set SIMBA_DONOR as above, and provide a scene with the launcher
option `--camera image:FILE.png`. Without a scene the sensor sees black.

The emulator's `hwdb/board/siemens-e71.toml` routes the camera to
`I2C_2_CLK` and `I2C_2_DAT`. The PMIC uses the primary I2C pins.

The public formats are JPEG and planar YUV420 for stills, RGB565 bitmaps
or planar YUV420 for preview and one planar YUV420 frame per video buffer
at 320x240, 176x144 or 128x96. One recorder can open a duplicate handle
while the owner runs the viewfinder. Return borrowed buffers with Release().
The recorder can request one or two buffers. The nominal video mode is
15 fps. Single-shot capture delivered about 6.7 fps in the E71 emulator.

For the stock application build with `tools/build-hybrid.sh --rm170`.
Stock Camera on E71 in QEMU records H.263 video with DSP-encoded AMR-NB
audio to a 3GP file. Options > Mute records video only. MDAIF slot 3
also supports mono PCM at 8 kHz. Direct screen access,
manual image adjustments, zoom, flash and other sensor types are unsupported.
Physical handset operation has not been verified.

See the [microphone implementation and test plan](MICROPHONE.md) for Voice Recorder and
video with sound, and the [wired accessory plan](ACCESSORIES.md) for
headset detection, routing and button handling.

#### Voice Recorder

The RM-170 recorder needs the D: RAM drive. Rebuild the kernel drivers
with `tools/build-kernel.sh` to include `medint.pdd`. The stock app saves
AMR-NB files under `C:\Data\Sounds\Digital`. The default uses DevSoundAudioInput for final frames. Both donor builds include
the [AMR controller adaptation](MICROPHONE.md#rm-170-voice-recorder)
for complete frames on stop.

#### Native playback

The [native audio study](AUDIO_NATIVE.md) covers rate selection and donor patches.
The [DevSound implementation plan](DEVSOUND.md#implementation-plan) tracks
the source-built DevSound endpoint in the stock MMF host and its separate
`simbaplayback.exe` mixer.

Use `tools/build-hybrid.sh --rm170-simba` to build a standalone
S60 image in `build/audio/test.bin` with the same server and no
native playback or AMR controller adaptations. This uses the regular
S60 startup. The next standalone build overwrites the image.
Stock Camera saved H.263 and AMR-NB on E71. DevSound accounts for
the [RM-170 controller preroll](MICROPHONE.md#video-capture-preroll)
when the client selects the video AMR recording preference. The source-built
[recording input](MICROPHONE.md#voice-recorder-with-simba-devsound)
flushed the final AMR block on Stop, Pause then Stop and timeout.

Simba accepts the E50 five-band equalizer through the stock DevSound
custom interface at 44.1 and 48 kHz. Playback clients share the
[media equalizer](E50_EQ.md). The [Simba MP3 plug-in](DEVSOUND.md#active-mp3-seek-in-simba)
uses the Nokia controller through its factory and flushes queued audio
on an active seek. The stock player uses Stop, SetPosition and Play.

The [mixer and resampler plan](AUDIO_MIXER.md) prioritizes Siemens DSP
mixing and rate conversion, with ARM926 fallback for unsupported routes.

For a standalone rebuild of the audio drivers and emulator image,
use the same RM-170 v07.36 inputs with `--rm170-native`.
After updating the DSP or ISI exports, run `tools/build-kernel.sh` once
to refresh the import libraries for the standalone audio drivers.

```sh
tools/build-hybrid.sh --rm170-native
```

Standalone builds share one locked directory, `build/audio/`
by default. Set `SIMBA_AUDIO_TEST_DIR` to override it. Each build replaces
`test.bin`. Keep the bootstrap, host tools and link libraries in `build/`.
Do not flash the emulator image to a handset.

#### Nokia donor mixer

The read-only MDAIF directory exposes media progress in entry 2.
It advances by five for every 240 stereo frames released by the DSP
input at either mixer rate. MMF uses the difference from the EAP
counter to estimate queued audio. Receiver audio and DSP fill do
not advance the media counter. DSP input release precedes physical
speaker output.

On E71, the factory speaker script waits 200 ms before setting the
amplifier gain. MDAIF can play silent PCM0 buffers during this wait
once the DSP input is configured. The first buffer with a nonzero
sample waits for the gain update. Volume changes during active
playback keep the refill path running.

On an idle mixer, a stereo 44.1 kHz MP3 can use a second EAP engine
and feed speaker PCM0 at 44.1 kHz without sample rate conversion.
The second engine costs RAM even while idle. If opening the native
link fails, the mixer retries once at 48 kHz. A running mixer keeps
its rate until idle.

| Playback order | Speaker | Conversion |
| --- | --- | --- |
| 44.1 kHz stereo MP3 alone or with another such track | 44.1 kHz | Neither track needs conversion |
| 44.1 kHz stereo MP3 then 48 kHz stereo MP3 | 44.1 kHz | Nokia MMF converts the second track after decoding |
| 48 kHz stereo MP3 then 44.1 kHz stereo MP3 | 48 kHz | Nokia EAP converts the second track |
| Native music then 48 kHz PCM16 WAV | 44.1 kHz | MMF converts the alert to 44.1 kHz |
| Native music then 8 kHz PCM16 WAV with unchanged channel count | 44.1 kHz | MMF requests half a buffer and converts the alert to 11.025 kHz |

The MMF stereo downsampler selects samples without interpolation or
anti-alias filtering. Other compressed formats and rates have no
equivalent compatibility path. The speaker rate query is a snapshot.
Two clients opening simultaneously can race.

During active MP3 playback, seeking restarts that controller's stream.
Paused players stay paused. The native adapter suspends the stream
before stopping it while DevSound is still accepting data. After the
last input buffer, the mixer retains its normal drain. The adapter
also skips AudioServer's 150 ms wait when the selected stream is MP3.
MPEG-1 Layer III seeks allow up to 511 bytes of decoder preroll.
The audible start can differ from the requested time by several frames.

When the last native MP3 stream finishes, AudioServer takes a snapshot
of the EAP write position and waits for MDAIF to release those frames.
It checks every 10 ms for up to 16 intervals. This count tracks DSP
input consumption. It cannot measure the exact speaker output time.
Paused streams and streams with another mixer client skip this wait.
The original mixer option keeps the donor's seek and stop behavior.

MIDI uses the independent DSP synthesizer. Its pitch and event timing
follow the active PCM clock during mixed playback. Starting MIDI first
keeps the speaker at 48 kHz when music joins.

The [five-band DSP EQ](DSP_EQ.md) runs before the factory speaker
jobs on compatible PCM0 streams at 44.1 and 48 kHz. The Simba
server shares one [media profile](E50_EQ.md) across playback clients.
An existing PCM1 overlay follows that profile in software.
Bypass preserves the factory speaker script and ASP calibration.
Speaker captures include level-dependent factory processing
and differ between rates.

#### EL71 keys in S60

See [S60 keypad on Siemens phones](KEYPAD.md) for the proposed compact layout, donor findings and model survey.

| Phone key | pmb887x-emu | S60 action |
| --- | --- | --- |
| Navigation and centre | Arrows and keypad Enter | Move and select |
| Left and right soft keys | F1 and F2 | Actions shown on the screen |
| Green and red keys | F3 and F4 | Send and End call |
| Browser | F9 | Menu, hold for the task list |
| Music | F5 | Power menu |
| Play/Pause | F6 | Clear one character |
| Volume up and down | Keypad + and - | Volume |
| Star and hash | Keypad `*` and `/` | `*` and `#` |

These host keys use the EL71 matrix in BSP ed6d39f or later. Enter `123`
on standby and tap F6 to leave `12`. F2 cancels the entry in S60 and
deletes a single character in TextShell. Use F1 then keypad Multiply
at the Unlock prompt.

The normal RM-170 build locks the keypad when the EL71 slider closes.
Opening it releases ordinary keypad lock, including a manual lock.
The initial switch position is sampled without generating an action.
In the QEMU monitor use `qom-set SLIDER open false` to close the phone
and `qom-set SLIDER open true` to open it. E71 has no slider.

Select **Switch off!** in the power menu to shut down.
The modem accepts SHUTDOWN_SYNC from the ISC session that sent the last
POWER_OFF. The platform consumes the confirmed request on the next
power transition and converts standby to power-off before notifying drivers.

#### USB

After the USB cable is plugged in, choose **Data transfer** to offer the memory card to the computer as a USB disk. The phone is offline in this mode. USB has been checked only in QEMU.

**PC Suite** gives the computer the Phonet link and the OBEX servers of the phone. The link is built from SymbianSource, in place of Nokia's `USBISA.LDD`. The modem port opens but does not answer AT commands, because Simba has no AT interpreter. The second serial port of the E50, which S60 applications use, is missing: the USB controller has five IN endpoints, and both ports need seven.

### Nokia N73 (RM-133, 32 MiB emulator)

```sh
export BOARD=siemens-el71_32m
export SIMBA_DONOR=/path/to/RM-133
tools/build-bootstrap.sh
tools/build-hybrid.sh
```

### Bluetooth on EL71

The E50 and N73 hybrids use Simba's `hci.dll` with the S60 `bt.prt` protocol module and
`btpm.dll` power manager. The factory at ordinal 1, the power client ordinals in
`baseport/drivers/bt/hciu.def` and the virtual method order in `frames.h` and
`events.h` are part of the S60 binary interface. The DLL sends plain H4 over
USART1 through ECOMM and EUART. USART0 and USART1 share a single EUART driver.
The board specifies pin routing and the available handshake lines. EUART reports
CTS changes through ECOMM and honors the requested handshake mode.

HCI opens a separate btpower.ldd channel to discover the port and control the
supply, clock and reset. It claims the serial port before applying power.
Closing the power channel releases the supply, restores the clock pin and
disables CLK32K only if this channel enabled it. The UART can stay open.

For PMB8876 USART1, CTS uses VIC IRQ 32 and USART_MIS bit 6. The BSP
bt-power test reads VIC_IRQ_CURRENT and USART_MIS on reset release. Its
hardware run on E71 (PMB8876 rev 10) passed both checks. The register
headers are pinned in `third_party/pmb887x-dev/lib/gen`. The USART
description lives in the emulator's `hwdb/ip/ifx/USART.cfg`.

The 16 MiB SG2 image includes the same drivers for E71 and EL71. Only EL71
enables Bluetooth at runtime. The build extracts the TI BRF6150 v007 service
pack from `SIMBA_BASE_FULLFLASH` (EL71 or E71 v45). The transport leaves HCILL disabled and uses the controller's address.
The driver checks the controller revision before loading the patch and reads back
the patch version afterwards.

To attach a peer to a normal E50 hybrid, expose the controller over USB/IP.

```sh
BOARD=siemens-el71 tools/run.sh build/simba-hybrid-rm170-sg2-16m.bin stdio --bt-usb-ip 127.0.0.1:33415
```

The H4 writer accepts up to 32 packets including the active write. It returns
`KErrOverflow` on saturation. A write stalled for five seconds stops the
transport and reports a hardware error to the stack.
