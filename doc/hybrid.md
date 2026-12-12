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

- The 38 MiB volume takes 25.65 MiB including the index. The linked ROM takes 54.42 MiB (80 KiB free) of the 54.5 MiB allowance starting at flash offset `0x80000`.
- `C:` occupies `0x3700000` through `0x3f3ffff` on 64 MiB flash. The test boot reported 7,820,456 free bytes after formatting. Changing from the TextShell layout moves the start of `C:` and can destroy existing data. Build from a backup and use the emulator.
- The E50 display client 1.1.1063 uses 88 bytes for control 11 and word 12 for 64K colour. The N73 client 1.1.1071 uses 92 bytes and word 13. The sizes and indices come from the donor `r_display.dll` and `ScDv.dll`.
- The EL71 emulator reaches standby and Menu with a virtual SIM and enters Offline without a SIM. The E50 startup sound plays through the EL71 loudspeaker on DSP mask 0801. Hardware boot is untested.
- The linker reports unresolved references in 14 donor modules.

For the storage regression, keep the same build environment and run the test image in place of S60 startup.

```sh
tools/build-hybrid.sh --rm170-test
tools/run.sh build/simba-hybrid-rm170-test-sg2-16m.bin build/hybrid-rm170-test/run.log
```

Expect `ROFS PASS` on the serial port. The test verifies `Z:` is composite, the kernel is in ROM, `C:` is mounted, and files from both ROFS layers have the expected CRC32. It reads the entire write-protected local drive in unaligned chunks and checks CRC32 `9f4c3a43` for this donor and display configuration.

### E50 audio startup

`AAMdaifApi.dll` loads `AAMdaifDriver.ldd` and opens `MdaifDriver` 1.0.1 with a process-owned handle, no unit, no PDD and no extra data. The original LDD checks both policies at `0xf83b2bfc`. The client needs SID `0x101f457f`, vendor `0x101fb657`, MultimediaDD and CommDD. The Siemens channel checks the running PMB8876 DSP and allocates 30 KiB of shared audio slots in a zeroed 32 KiB mapping. The ISI router applies the same policies to stream control and writes before queueing them.

1. `Aamm.dll` sends ISI resource `0xf3`, message `0x30` (16 bytes on the ISC channel). Its `0x31` handler at `0xf817f9dc` reads four big-endian offsets starting at frame byte 12 and four sizes starting at byte 28.
2. The port advertises four 7680-byte slots. This is a local allocation choice. `AAMdaif.dll` calls the mapping API at `0xf83b0d84` once per slot. Synchronous control 2 takes four 32-bit words in order, `0x10000000 + offset`, size in bytes, address of the result word and writable flag 1. Only complete slots can be mapped. The result is a user address in the channel's buffer. Closing the channel releases the mapping.
3. `MmfAudioServer.exe` calls `RProcess::Rendezvous(0)` **before** the first open. Check the subsequent semaphore signal at `0xf83b329e`, scheduler entry at `0xf83b32a2` and return from the startup wait at `0xf83b3356` in `AudioServer.dll`. The EL71 trace then shows Starter changing `0x101f8766/0x41` from 201 to 202.

The pending receive belongs to ISC. Unsupported asynchronous LDD requests complete with `KErrNotSupported`. Controls 0, 1 and 3 remain unsupported.
During playback `EapDsp.dll` looks up entry 2 at `0xf83be52a`. Control 2 maps an empty 80-byte directory at selector `0x08000000` with writable flag 0 on a separate read-only page. The client copies the directory even if the mapping fails (`0xf83b280c`). The selectors never grant access to arbitrary physical memory.

### Siemens DSP User ROM

The Siemens variant selects `pmb8876-0800.bin` or `pmb8876-0801.bin` by DSP mask ID at boot.
The E71 and EL71 fullflashes contain identical copies of both images.
The EL71 loudspeaker route requires mask 0801 and the EL71 hardware ID.

To check model independence, build the ISI startup test below once for 16 MiB and use the same test ROM on both boards.
After the EL71 run, set `E71_FULLFLASH` to an E71 dump and run the following commands.

```sh
python3 tools/mkflash.py "$E71_FULLFLASH" "$out/test.img" "$out/e71.bin" --flash-size 0x4000000 --rom-size 0x2F80000
BOARD=siemens-e71 tools/run.sh "$out/e71.bin" "$out/e71.log"
```

Expect HWID 28 on EL71 and 2d on E71, followed by `DSP mask 0801, User ROM 14742 bytes, READ_DSP 0` and `ISI startup regression result 0` on both.

### EL71 Audio Script

`baseport/siemens/dsp/el71-audio.bin` contains 0x3836 little-endian words from EL71 v45 at 0xa080ec66 (version 0x25, SHA-256 `c31519851e11a1c3b6293b9317bc818127be82766147fe57eb0e0f767eba538e`).
The DSP extension runs the bytecode in ROM with the PCM0, PlaySpk, StdHdsfre, 48 kHz, stereo and volume step 7 selectors.
Each open uses the EL71 BSP audio test's IDLE and reset sequence before enabling PCM.
The script controls the job table, I2S, PASIC DAC, mixer and amplifier.
The driver keeps the PCM address and block size from DConfPcmA and enables transfer only after publishing the first block.

- Firmware references in Ghidra are `AudioRouting_MsgProc` (0x1641 open and 0x1640 close), `audio_routing_interpret` at 0xa051201e, `audio_routing_interpret_commands` at 0xa051137e and `audio_routing_execute_command` at 0xa04b33e0.
- The interpreter handles selector branches, calls, packed arguments, templates, header scaling, job numbering and bank selection.
The command handlers cover the built-in loudspeaker route.
The EL71 external accessory callbacks and level readback have no consumer here.
Other routes, EEPROM overrides, mask 0800 playback and physical hardware are unverified.
- DSP RAM starts at peripheral offset 0x1000.
The 640-word block at D:0xd6db extends into the third 4 KiB page.
The SIM mapping follows that page.
- E50 writes 240 left samples followed by 240 right samples in 32-bit little-endian containers.
The startup samples have eight low zero bits.
Each 1920-byte group becomes 240 interleaved stereo PCM16 frames after shifting right by eight.
The original 4096-byte slot split a group across the ring boundary and produced unequal channels in the mono startup sound.
A 7680-byte slot holds four groups, exactly three DSP blocks at 48 kHz.
- The driver copies data while the LDD mapping is protected.
The ISI worker checks DSP communication flag 8 before reusing shared RAM and retains up to 80 ms of PCM across writes.
A write reply releases the producer's buffer and does not guarantee that the loudspeaker has drained.
Closing the LDD detaches the ring and schedules shutdown on the same worker as stop and refill.
A short write waits for the next group to complete the DSP block.
On underrun the worker pads the last block and sends silence because the DSP repeats its last block.

To capture the output, use a fresh copy of the fullflash and append `-- -audio wav,path=build/e50.wav,out.frequency=48000` to the emulator command.
If QEMU leaves both RIFF sizes at zero on exit, remux the capture with `ffmpeg -i build/e50.wav -c:a copy build/e50-fixed.wav`.

### E50 GSM SIM

The default is no card. To use the emulator's GSM SIM, run one of these commands with GSM still disabled.

```sh
image=build/simba-hybrid-rm170-sg2-16m.bin
SIMBA_SIM=virtual tools/run.sh "$image" build/hybrid-rm170/sim.log
SIMBA_SIM=virtual tools/run.sh "$image" build/hybrid-rm170/pin.log --sim-pin1 1234
```

- The driver powers the slot through PASIC, reads the ATR by interrupt and uses the PMB8876 T=0 engine and DMAC for commands and responses. The ISI extension must start after DMA and PASIC in the ROM extension list.
- The E50 prompted for the configured PIN in the second run. Verification sends one CHV1 command per valid submission. The driver never supplies a PIN by itself. A transport failure ends the SIM session because the card may have processed the command before the response was lost.
- With either virtual card configuration the E50 reached startup event 15, published `0x102071c0/1 = 1` and opened Menu. The network service reports no service and no search with the radio on, and power off in Offline.
- ISI reads the IMSI and supports whole-file reads of EF LP, SST and SPN under DF GSM. The virtual card has no SPN. The IMSI comparison reports a change because no previous identity is stored.
- Only direct-convention GSM SIMs using T=0 at the default rate are supported. No hot swap, PUK entry, PIN changes, USIM application selection, network registration or data calls. Real cards and the physical EL71 remain untested.

The hardware references are the EL71 v45 SIM routines at `0xa06294f0` (ATR), `0xa06298c4` (DMA enable), `0xa0629970` (status), `0xa0629e8c` and `0xa062a098` (T=0), and PASIC supply selection at `0xa04f9274`.
The KE970 routines at `0xa266cda4` and `0xa266ce54` use request 8 for SIM RX and TX. The PMB8876 BSP test `bsp/unit/sim/test-card.c` supplies the clock, reset sequence and DMA settings. This port assigns channel 0 to SIM, 1 to DIF and 2–3 to MCI.
The RM-170 security and card status consumers are in NokiaDSY at `0xf81b63da`, `0xf81b64ae` and `0xf81b6536`. The NokiaTSY read-field consumer at `0xf81d25ac` uses the length and data offsets from ISIMSG.

### E50 Offline startup

The EL71 emulator with DSP mask 0801, no SIM, no SD card and GSM off reached `0x101f8766/0x41` states 201, 202, 211, 213, 212 and 203.

- The SIM status and IMSI requests reported a disconnected card (6). Security `08/11` returned `05 13`. The IMEI read `1b/00` for sub-block `41` succeeded. Self-tests for groups 1, 2 and 4 and `59/42` preceded state 211.
- Telephone published 213. SecurityObserver set `0x101f8767/0x301` to 1. The modem accepted state `0x0a` and reported RF inactive. Light control `3a/05` received `3a/06`. The unsupported display controls 3 and 5 came from the screensaver.
- Startup event 10 calls Play at `0xf9888e7c`. AudioServer waits at `0xf83b5308` for the first `f3/3c` callback. A generic unknown-message reply leaves the wait pending.
- Mdaif acknowledges channel setup and release (`3b/3c` and `3d/3e`), routes (`3f/40`) and effects (`51/52`). Effects and dynamic routing are still unavailable.
- Stream control `32/33` on ISC 37 selects a slot, operation 2 to start or 1 to stop and rate code `0200`. ISC 40 sends `34` with the ring position. The [EL71 audio path](#el71-audio-script) paces replies `35` from DSP consumption. Stop cancels a pending reply. Only one playback stream can run at a time.
- Key tones use resource `77` on ISC 38. The `01` request needs a `02` response. Status 1 reports the tone unavailable to the client at `0xf8182d72`. The stop request `07` receives `08`.
- Startup reached event 15 and Standby mode published `0x102071c0/1 = 1`. The trace also recorded panic reason 3 in Faxmodem and siprsvsrv, UsbWatcher exits with -1 and CalendarServerThread exits with -11. Some SIM and network requests still get the generic unknown-message reply.

To test persistence, use a disposable writable copy and run the second command twice.

```sh
cp build/simba-hybrid-rm170-sg2-16m.bin build/e50-user.bin
tools/run.sh build/e50-user.bin build/e50-user.log --rw
```

Select a city, accept the time and date, decline the tutorial with F2 and wait for the information note to close.
F5 opens Menu. Right moved the selection from Messaging to Tools. F2 returned to standby.
Both the traced and normal boots passed. In Menu, Options → Change view → List survived a cold restart. The city and tutorial prompts did not recur. Time and date returned to defaults and required confirmation again.

| EL71 16/64, no debugger | Minimum free RAM sampled during startup | Free RAM at standby | Free on `C:` |
| --- | ---: | ---: | ---: |
| First boot | 3472 KiB | 4440 KiB | 6,852,488 bytes |
| Cold restart | 3984 KiB | 4640 KiB | 6,852,116 bytes |

The monitor sampled the kernel free-page counter about every 100 ms. Shorter dips may be missed. The read-only volume check found a 131,072-byte `private/101f6efa/reserve.bin`. Both writable images retained the original bytes outside `C:`.

### SIM regression tests

Use the EL71 16/64 build and the same base fullflash as above. Make a separate guest test image under `build/`.

```sh
rom=baseport/siemens/rom
out=build/sim-test
mkdir -p "$out"
python3 tools/mmpbuild.py build -I baseport/siemens baseport/drivers/isi/test/sim.mmp
sed -e "s|^romname=.*|romname=$out/test.img|" -e 's|/eshell.exe|/isisimtest.exe|' "$rom/textshell.oby" > "$out/test.oby"
cat "$rom/system.oby" >> "$out/test.oby"
grep '_sg2_isi.dll' "$rom/hybrid.oby" >> "$out/test.oby"
build/hosttools/rombuild -logfile="$out/rombuild.log" "$out/test.oby"
python3 tools/mkflash.py "$SIMBA_BASE_FULLFLASH" "$out/test.img" "$out/test.bin" --flash-size 0x4000000 --rom-size 0x2F80000
SIMBA_SIM=virtual tools/run.sh "$out/test.bin" "$out/test.log" --sim-imsi 001010123456789
```

Expect `ISI SIM regression result 0` for the card status, IMSI, service table, language preferences, missing SPN, restricted and truncated file requests and network status. Repeat with `startup.mmp`, `isistartuptest.exe` and no SIM options for `ISI startup regression result 0`.

For the PIN test, substitute `simpin.mmp` and `isisimpintest.exe` and add `--sim-pin1 1234` to the virtual SIM command.
**Use only a disposable virtual SIM.** The test deliberately submits one wrong PIN.
Expect `ISI SIM PIN regression result 0` for malformed input without a lost attempt, one failed verification, a locked IMSI, successful verification and access to the expected IMSI.

### Audio regression tests

For the guest regression, build a separate TextShell image after the kernel and user builds.

```sh
python3 tools/mmpbuild.py build -I baseport/siemens baseport/drivers/s60mdaif/test/startup.mmp
```

Build `baseport/siemens/dsp/test/script.mmp` and substitute `audioscript.exe` for `eshell.exe` in a temporary TextShell image.
Expect `Audio script regression result 0` for the speaker job sequence, gain, PCM parameters, close reset and a wired-call template decoded without executing that route.

In a temporary copy of `textshell.oby`, use `mdaifstartup.exe` as the source for `\sys\bin\eshell.exe`. Follow the SIM test build order above, appending the `_sg2_isi.dll` line from `hybrid.oby` and the `aamdaifdriver.ldd` line from `rm170.oby` after `system.oby`. Run with no SIM options. The test uses the audio server's identity only in this test image. Expect `Mdaif startup regression result 0` for the ISI reply, slot isolation, invalid mappings, close and reopen, the read-only directory, paced playback, ring wrap, stop and cancellation of an outstanding ISC receive. The playback test writes a 1 kHz sine, measures 72 single-group writes and 36 half-slot writes after warmup and closes the LDD during playback.
The emulated 0801 run took 360 ms for each series and the captured WAV peaked at 1 kHz. A clean E50 boot submitted 220 writes without inserting silence and reached Offline and Menu.
Repeat with `baseport/drivers/isi/test/audio.mmp` and `isiaudiotest.exe` for audio parameters, key tone replies and rejection of unauthorized stream and write requests. Expect `ISI audio regression result 0`.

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
- The N73 boot was checked without a SIM. The virtual SIM and PIN checks cover the E50 only. Network attachment and data contexts are unsupported.
- The EL71 self-tests check DSP startup, a live DSP command, factory identity and battery readings. The original Nokia group definitions remain unknown.
- Hwa supports TestServer trace masks and EAP component registration and removal for the basic stream mode. Mixing, codecs and PCM playback remain unsupported.
- The ISI audio service stores the routing parameters used at boot. Unsupported parameters, including the DosServer query for 0x06/0x01, return an error.
- Faxmodem, UsbWatcher, usbman and CalendarServerThread still report errors during startup.
- See the [RM-133 boot trace](rm133-bridge-stage.md) for the observed startup sequence and remaining work.

## Focused TextShell regressions

```sh
export BOARD=siemens-el71_32m
python3 tools/mmpbuild.py build -I baseport/siemens baseport/drivers/s60display/test/layout.mmp
python3 tools/mmpbuild.py build -I baseport/siemens baseport/drivers/s60hwa/test/catalog.mmp
python3 tools/mmpbuild.py build -I baseport/siemens baseport/drivers/isi/test/audio.mmp
python3 tools/mmpbuild.py build -I baseport/siemens baseport/drivers/isi/test/startup.mmp
```

Build a separate TextShell ROM for each test, using its executable as the source for `\sys\bin\eshell.exe` and keeping the system files from `system.oby`.

- For `displaylayout.exe`, include the `d_display.ldd` line from `hybrid.oby`. Expect `Display layout regression result 0` for E50 and N73 version selection, response sizes, colour flags and rotation controls.
- For `hwacatalogtest.exe`, include both Hwa device lines from `hybrid.oby` and the donor's `baseimage.dof` at `\resource\plugins\baseimage.dof`. Expect `Hwa catalog regression result 0` for the catalog, image and processor validation, descriptor sizes, loader teardown, TestServer messages and EAP stream ownership.
- For `isiaudiotest.exe`, append the `_sg2_isi.dll` extension line from `hybrid.oby` after `system.oby`. Expect `ISI audio regression result 0` for channel ownership, client lifetime, queued replies and cancellation across ISC close, per-device parameters, resets, mask updates, readback and atomic rejection of failed writes.
- For `isistartuptest.exe`, include the same `_sg2_isi.dll` line and use an EL71 fullflash with readable factory identity. Expect `ISI startup regression result 0` for SIM absence, security, line selection, network and packet status, self-tests and rejection of a truncated MTC state request.
