# Siembian

Symbian OS for PMB8876 phones.

[PMB8876 clocks](CLOCKS.md) covers the kernel request API, CPU floors,
standby constraints, hardware evidence and diagnostic tests.

## Build on Linux

Requires g++ with 32-bit support, Arm GNU Toolchain 14.2 (`arm-none-eabi`), Python 3, Perl, GNU Make, curl and xxd.
The speaker driver also needs `teak-assembler` from
<https://github.com/siemens-mobile-hacks/teakra> on PATH.

```sh
git clone --recurse-submodules https://github.com/siemens-mobile-hacks/siembian.git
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
Run `tools/test-bootcore-arm.sh` with qemu-arm installed to exercise
the linked callback against synthetic EELITE records.
Run `python3 tools/test-bootcore.py build/simba-sg2-16m.bin`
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

### F32 on TextShell

Keep the same BOARD setting used to build the bootstrap and TextShell.
The runner rebuilds a temporary ROM with the selected Symbian test and
its data files. TextShell launches it on C: through AUTOEXEC.BAT.
The tests can format C: inside the temporary image. The supplied
fullflash stays unchanged.

```sh
python3 tools/test-f32.py build/simba-sg2-16m.bin t_rename
```

The runner accepts `t_rename`, `t_dirs`, `t_rdsect` and `t_file`.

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
Rebuild F32 and its tests with the same generated product header.

```sh
unset F32_MAX_SYSTEM_NAME
tools/build-kernel.sh
tools/build-user.sh
tools/build-rom.sh
python3 tools/test-f32.py build/simba-sg2-16m.bin t_file
```

`t_file` checks the longest valid name and one unit beyond it in the root
and a subdirectory. The nested case uses three-byte UTF-8 characters
and checks the name returned by F32.

### SD replacement on TextShell

EL71 and E71 route MMCI_CD to DAT3. With the card supply off this pin
cannot distinguish an empty slot from an inserted card. The next access
to E: powers the slot and identifies the card. After idle power-down
the media driver compares the CID and sector zero before resuming I/O.
If both match, a swap without an observed empty interval can go undetected.

The `[DriveE]` section of `estart.txt` sets `RetryMountNotReady ON`.
This keeps an empty slot from exhausting F32's mount retries. Other
drives retain their default retry limit.

Build TextShell first and install `dosfstools` and `mtools`. The test uses
two temporary FAT16 images, exercises surprise removal and idle replacement,
tries to write through a handle opened on the previous card and checks
the resulting files and both filesystems from the host.

```sh
python3 tools/test-sd.py build/simba-sg2-16m.bin
```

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

Run the host regression from the repository root with a C17 compiler.
It cuts power between NOR operations during replacement and recovery,
in the same directory and across directories. It also checks a log spanning
two pieces, a full volume, unrelated temporary files, a damaged path and
conflicting object IDs.

```sh
d=baseport/siemens/sieffs
s=third_party/sieffs
mkdir -p build
cc -std=c17 -O2 -Wall -Wextra -Werror -DSIEFFS_NAME_MAX=256 -DSIEFFS_PATH_MAX=1024 -I"$d" -I"$s/include" -I"$s/src" -I"$s/tests" \
    "$d/test/replace.c" "$d/replace.c" "$s/tests/nor_sim.c" "$s"/src/*.c -o build/test-replace
build/test-replace
```

### Nokia E50 (RM-170)

See [SIM support](SIM.md) for virtual card profiles, supported services and focused tests.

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

Run the two camera checks from the Simba checkout.

```sh
export BOARD=siemens-e71
export SIMBA_BASE_FULLFLASH=/path/to/E71v45.bin
tools/test-camera.sh
tools/build-hybrid.sh --rm170-ecam
python3 tools/test-ecam.py
```

The first test checks the CAMIF CPU floor, the P4 and sensor clocks,
last release, pin restoration and PASIC access after a camera NACK.
Lines starting with `CLK ` in `build/camera.serial` show the clock tree.
The test continues in TextShell and checks sensor color bars in all
three planes at 320x240, 640x480 and 1280x1024. The second boots a diagnostic
RM-170 image, supplies an RGB test chart and checks bitmap and planar
viewfinders, cancellation across size changes, JPEG decoding with Pillow,
video buffer ownership, monotonic timestamps and power cycling.
Both tests write to their generated test images in build/.

The public formats are JPEG and planar YUV420 for stills, RGB565 bitmaps
or planar YUV420 for preview and one planar YUV420 frame per video buffer
at 320x240, 176x144 or 128x96. One recorder can open a duplicate handle
while the owner runs the viewfinder. Return borrowed buffers with Release().
The recorder can request one or two buffers. The nominal video mode is
15 fps. Single-shot capture delivered about 6.7 fps in the E71 emulator.

For the stock application build with `tools/build-hybrid.sh --rm170`.
Stock Camera on E71 in QEMU records H.263 video with DSP-encoded AMR-NB
audio to a 3GP file. Options > Mute records video only. MDAIF slot 3
also supports mono PCM at 8 kHz. Run `tools/test-audio.sh mic` with FFmpeg
installed to check PCM and all eight AMR-NB rates. Direct screen access,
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
for complete frames on stop. With the original 48 kHz mixer, run
`python3 tools/test-rm170-native.py build/simba-hybrid-rm170-sg2-16m.bin --amr-only`.

#### Native playback

The [native audio study](AUDIO_NATIVE.md) covers rate selection and donor patches.
The [DevSound implementation plan](DEVSOUND.md#implementation-plan) tracks
the source-built DevSound endpoint in the stock MMF host and its separate
`simbaplayback.exe` mixer. These standalone tests
use the RM-170 donor and NumPy. Run them sequentially on EL71. They share
`build/audio/` and omit the native and AMR binary adaptations.

```sh
tools/build-hybrid.sh --rm170-streams-test donor
tools/build-hybrid.sh --rm170-streams-test simba
tools/build-hybrid.sh --rm170-session-test
tools/build-hybrid.sh --rm170-effects-test simba
tools/build-hybrid.sh --rm170-speech-test
tools/test-audio.sh history
tools/build-hybrid.sh --rm170-wired-test
tools/build-hybrid.sh --rm170-record-test simba
tools/build-hybrid.sh --rm170-tone-test simba
tools/build-hybrid.sh --rm170-decoder-test
tools/build-hybrid.sh --rm170-native-test simba
tools/build-hybrid.sh --rm170-position-test simba-player
```

Use `tools/build-hybrid.sh --rm170-simba` to build a standalone
S60 image in `build/audio/test.bin` with the same server and no
native playback or AMR controller adaptations. This uses the regular
S60 startup. The next standalone audio test overwrites the image.
Stock Camera saved H.263 and AMR-NB on E71. DevSound accounts for
the [RM-170 controller preroll](MICROPHONE.md#video-capture-preroll)
when the client selects the video AMR recording preference. The source-built
[recording input](MICROPHONE.md#voice-recorder-with-simba-devsound)
flushed the final AMR block on Stop, Pause then Stop and timeout.

The [speech test](DEVSOUND.md#handset-speech-handoff) opens the Siemens
handset call route during media playback and checks preemption and
restart. It drives the audio boundary directly. The ISI call service
cannot establish a GSM call yet.

The record test uses the stock speech encoder interface to select all
eight AMR-NB rates and replay a 5.15 kbit/s clip. It cancels during
video preroll, reopens and checks the first frame times for both the
camera and recorder profiles in one client. It needs FFmpeg to
decode and check the recordings.
The [wired test](ACCESSORIES.md#wired-pcm-regression) boots with an
HHS-150, changes volume, unplugs during playback, restarts on the speaker
and checks the HHS-100/110 mono mix. It checks accessory notifications,
the selected PASIC path and the recorded signal on EL71 and E71.
The tone test checks single and dual tones, DTMF and a sequence on both
speaker channels. The streams tests check admission and simultaneous tones. The session
test taps PMIC stereo to check native and mixed rates, channel separation,
pause, final position and a live 6 dB boost at 910 Hz. Simba accepts the
E50 five-band equalizer through the stock DevSound custom interface at
44.1 and 48 kHz. Playback clients share the [media equalizer](E50_EQ.md).
Run `tools/build-hybrid.sh --rm170-eq-test donor` and then
`tools/build-hybrid.sh --rm170-eq-test simba` to compare update rights,
notifications and the response of both streams.
The standalone MP3 decoder test uses FFmpeg and xxd
to generate two short stereo fixtures. Run
`tools/build-hybrid.sh --rm170-position-test simba` to check direct
SetPosition during playback. The [Simba MP3 plug-in](DEVSOUND.md#active-mp3-seek-in-simba)
uses the Nokia controller through its factory and flushes queued audio
on an active seek. The stock player uses Stop, SetPosition and Play.

The [mixer and resampler plan](AUDIO_MIXER.md) prioritizes Siemens DSP
mixing and rate conversion, with ARM926 fallback for unsupported routes.

Check the donor adaptations on a 16 MiB build with Python Unicorn installed.

```sh
tools/build-hybrid.sh --rm170-donor
python3 tools/test-rm170-native.py build/simba-hybrid-rm170-sg2-16m.bin
```

For a standalone rebuild of the audio drivers and emulator image,
use the same RM-170 v07.36 inputs with `--rm170-native`.
After updating the DSP or ISI exports, run `tools/build-kernel.sh` once
to refresh the import libraries for the standalone audio drivers.

```sh
tools/build-hybrid.sh --rm170-native
python3 tools/test-rm170-native.py "${SIMBA_AUDIO_TEST_DIR:-build/audio}/test.bin"
```

Audio tests and standalone builds share one locked directory, `build/audio/`
by default. Set `SIMBA_AUDIO_TEST_DIR` to override it. Each run replaces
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
Use the isolated EQ test for gain measurements. Speaker captures
include level-dependent factory processing and differ between rates.

Run `tools/build-hybrid.sh --rm170-native-test` with ffmpeg and OpenSSL
available to build and boot the MMF regression. It verifies that a generated
OMA DRM file without rights fails with KErrCANoRights. It checks ID3 title delivery,
the playback intent on an unrestricted MP3, the speaker rate,
MIDI in both start orders, WAV alerts and simultaneous stereo MP3s
in the combinations above. The host checks captured tones and
durations. With `--rm170-native-test simba` the host also compares
the five-band response of the six stock Music Player presets with
the expected relative gains. The Unicorn test exercises mixer selection, recovery and
decoded frame conversion with simulated DevSound, HAL, IPC and decoder
calls. Rebuild with `--rm170-native` after testing to restore regular
startup.

Run `tools/build-hybrid.sh --rm170-position-test` with ffmpeg and
NumPy to diagnose MP3 playback separately. Select one variant per run.

| Argument | Source | MP3 bitrate | Mixer |
| --- | --- | --- | --- |
| `44100` (default) | 44.1 kHz | 128 kbit/s | native |
| `64k` | 44.1 kHz | 64 kbit/s | native |
| `48000` | 48 kHz | 128 kbit/s | native |
| `original` | 44.1 kHz | 128 kbit/s | original 48 kHz |
| `simba` | 44.1 kHz | 128 kbit/s | Simba |
| `original-player` | 44.1 kHz | 128 kbit/s | original 48 kHz, stopped seek |
| `simba-player` | 44.1 kHz | 128 kbit/s | Simba, stopped seek |

Both `-player` variants use Stop, SetPosition and Play for the
[Music Player sequence](DEVSOUND.md#music-player-versus-a-direct-controller-seek).
The other variants call SetPosition directly. The original and Simba
comparisons omit both native and AMR adaptations.

The guest plays a 24 s reference, seeks to 17 s during a second
playback, compares a 2 s track with a silence-padded copy, then
pauses and resumes the short track. The host checks both channels
in 10 ms windows and measures the final 100 ms tone in 5 ms windows.
The WAV can omit the pause while the DAC is off,
so the checker looks for a repeated opening tone across the whole
paused track. It compares elapsed time since Play returned with
time since the first audible marker. The reported difference includes
startup uncertainty and any silence when restarting the stream. Both
the call and the marker delay must be within 300 ms. The command
fails if any position, seek, resume or tail check fails, even when
the guest exits cleanly. Inspect `boot.log` and `test.wav` in the audio build directory
before the next run. Restore regular startup with `--rm170-native`.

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
The modem accepts POWER_OFF and SHUTDOWN_SYNC from the same ISC session
with PowerMgmt. The platform consumes the confirmed request on the next
power transition and converts standby to power-off before notifying drivers.

#### SD replacement on RM-170

Run the same SD test with the hybrid ROM to verify that F32 can read
the drive settings from the linked ROM.

```sh
tools/build-hybrid.sh --rm170-sd
python3 tools/test-sd.py --rm170 build/simba-hybrid-rm170-sd-sg2-16m.bin
```

#### Restart and power-off diagnostic

Use the EL71 and RM-170 environment above with the PMB887x emulator.
The diagnostic replaces sysstart.exe and runs before the S60 UI.
The SD variant also requires mkfs.fat.

```sh
tools/build-hybrid.sh --rm170-power
image=build/simba-hybrid-rm170-power-sg2-16m.bin
python3 tools/test-power.py "$image"
python3 tools/test-power.py "$image" --sd
```

The runner uses a temporary writable flash copy and an optional FAT16 card.
It checks PM_WADOG, the flash bus reset sequence, the SCU reset cause, the
seven-byte EL71 reset record in SRAM and file contents on C: and the optional
E: after restart. The runner uses the default pmb887x-emu clock and
requires HDRST. On cold boot it checks the saved data, rejects MTC sync
after reopening the channel and checks that another session cannot change
the radio state during shutdown. Closing the owner before the kernel
transition cancels the pending shutdown. Ordinary standby must return
both after that close and after explicit wakeup cancellation. A fresh
POWER_OFF and SHUTDOWN_SYNC pair
must turn the final standby request into a PMIC power-off.

The emulated PMIC records the power-off
request but leaves the CPU running. The runner stops QEMU through its monitor
after that write and boots the same images again to verify persistence.
Actual power removal requires a phone test.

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

To test a normal E50 hybrid, start the emulator and the test peer in separate terminals.

```sh
BOARD=siemens-el71 tools/run.sh build/simba-hybrid-rm170-sg2-16m.bin stdio --bt-usb-ip 127.0.0.1:33415 --qemu-monitor unix:/tmp/simba-bt.sock,server,nowait
```

```sh
python3 tools/test-bt-peer.py 33415 --echo --stay
```

For N73 use `BOARD=siemens-el71_32m` and `build/simba-hybrid-sg2-32m.bin`.
Use the QEMU monitor for `sendkey` and `screendump` in headless mode.
In Bluetooth settings turn Bluetooth on, open Paired devices, choose New paired
device, select Simba Test PC and enter PIN `1234`. The peer checks the ACL
connection, an L2CAP Echo Request and Response, and authentication. Confirm
that the peer remains in the paired devices list after disconnection.

The H4 writer accepts up to 32 packets including the active write. It returns
`KErrOverflow` on saturation. A write stalled for five seconds stops the
transport and reports a hardware error to the stack.

The E50 diagnostic loads the Hci.dll factory at ordinal 1 without starting S60.
It checks queue saturation and timeout with CTS low, fragmented events and ACL packets, command encoding, error callbacks
and truncated responses. It checks that opening USART1 leaves CTS inactive,
then observes CTS rise and fall as the power channel starts and stops the
controller with USART1 still open. It verifies transmission after disabling
CTS gating, a reset reply after changing baud with manual RTS, and a busy UART.
It cancels startup, immediately starts again, calls RestartController at
ordinal 2 and forces a receiver error by leaving the version callback.
A cold start verifies recovery. Use the same build environment as above.

```sh
export BOARD=siemens-el71
tools/build-hybrid.sh --rm170-bt
python3 tools/test-rm170.py build/simba-hybrid-rm170-bt-sg2-16m.bin bt
```
