# Microphone capture on Siemens SG2

Implementation plan for E71 and EL71 v45, DSP 0801, starting at Simba
`87a1f64` and BSP `8c28842`. The first client target is RM-170 on E71.
Check RM-133 separately before claiming compatibility. The checklist below tracks the wider application work.

Build the internal microphone first, then [wired routing and headsets](ACCESSORIES.md).
Voice Recorder, video with sound and future headset input need a common capture
service. Calls and Bluetooth SCO also need a voice transport and their own routes.

## Implemented and verified

The DSP 0801 recorder and ISI slot 3 deliver signed 16-bit mono PCM at
8000 Hz. SCU DSP3 wakes the same deferred dispatcher as DSP1 playback.
The driver copies the 1280 words before clearing COM bit 6. The ISI
service owns the pending request, mapping, timeout and ring cursor.
Capture reserves the DSP playback memory until close. Only the ISC
session that started slot 3 can consume its blocks or stop the stream.
Closing that session or unmapping the ring schedules shutdown on the
router queue. A failed start reply also releases the recorder. PCM and
AMR starts check the ISC session before opening the DSP. A new session
can reclaim a detached owner's stream even if its cleanup is still queued.

QEMU results from `tools/test-audio.sh mic` with the v45 base images
include cancellation during the first block, a complete ring wrap,
rejection of stale positions and foreign reads and stops, stop and reopen. Each timed run reads 6400 samples.

| Board | 1 kHz input | 500 Hz input after reopen |
|---|---:|---:|
| E71 | 807625 us | 807625 us |
| EL71 | 807625 us | 812240 us |

These are driver tests with synthetic input. Physical input, full duplex,
and 48 kHz capture remain unverified.

## Native AMR-NB

The same Record / AMR script supplies all six DSetVmPar words for AMR.
PCM follows the firmware's gain override. In AMR mode the DSP driver
prepends 0x0100 | (mode << 12) and passes the six words unchanged to
DConfAux on pipe 2. E71 v45 amr_recorder_start at 0xa01b82f2 and the
mode table at 0xa01b86d8 establish the command. The handlers at 0xa01b855c
(E71) and 0xa06e0da0 (EL71) use COM bit 14. Copy a 20 ms frame from
D:0xd0f0 (ARM 0xf60011e0) before acknowledging it. The low byte contains
the frame header. E71's size table at 0xa01ea600 includes the header.

RM-170 uses a separate ISI resource 0xe8 for AMR. AAMdaif at 0xf83b1a24
maps 4750 through 12200 bit/s to codes 3 through 10. Aamm sends a
big-endian 16-bit code in 0x1c and stops with 0x1e. Its 0x1d handler
at 0xf817e6f8 reads the frame count at byte 14 and 36-byte records from
byte 16 of the ISI message. AAMdaif at 0xf83b192a takes the frame header
from byte 1 of each record and the payload from byte 2. The service
delivers one record per message. The client owns the file container.
The recorder stops if eight messages are already queued on its ISC
channel. Other ISI replies retain their original delivery behaviour.

On E71, RM-170 Camera sent 0xe8/0x19 on ISC 36 with words 2, 10, 0,
then 0x1c on ISC 40 with mode 10 (12.2 kbit/s) and 0x1e on stop.
The stock app saved a 3GP on C:. FFmpeg decoded 56 H.263 frames
(9.025 s) and 73600 AMR-NB samples (9.200 s). The decoded signal
alternated between 500 Hz and 1 kHz at one-second intervals. A
second run on a clean image with the bounded queue saved 105 H.263
frames (16.9054 s) and 137760 AMR-NB samples (17.220 s). FFmpeg decoded
both tracks without errors. The tone began after the initial silence and
alternated every second. Audio exceeded video by 175 ms and 314.6 ms
respectively. Check longer clips with shared markers for A/V drift.

## RM-170 Voice Recorder

VoiceRecorderRecView calls RFile::Temp on D:\ before activating the
recording view. Without the RAM drive it leaves with KErrNotReady and
only the title and softkeys appear. ESTART now mounts the standard
Symbian medint drive as D: on local drive 3. The app copies the result
to C:\Data\Sounds\Digital when saving.

The donor AMR controller at 0xf8ef856e splits packets into 1024-byte
blocks and flushes a partial block on LastBuffer. Stop and pause ended
capture without that callback. In a trace with 343 frames the file sink
received only four blocks, cutting a 14-byte frame after eight bytes.
Both RM-170 mixer builds adapt the controller at 0xf8ef85bc to submit
each complete nonempty input packet through its existing buffer rotation.
This costs one asynchronous RAM file write per 20 ms frame. Empty and
final buffers retain the original handling.

On E71 v45 in QEMU, 311 frames produced 311 writes and a 4360-byte AMR
file including its six-byte header. Pause followed by stop saved 128
frames. Without debugger breakpoints the stock app saved and played
380 frames at 5.15 kbit/s (7.60 s). FFmpeg decoded all three files
with -xerror. Both the 60800 decoded samples of the last clip and
the speaker output showed the expected alternating 500 Hz and 1 kHz.

## What we know

* On E71 with RM-170 v07.36, the original build reset with
  sound enabled. GDB caught `User::Panic` in Lac.dll, category LAC, reason 0,
  return PC 0xf8182785, caller Aamm.dll 0xf817d4f5. Options > Mute produced
  a 176x144 H.263 3GP on C: with 49 decodable frames in 7.283 s. This isolates
  a failing audio path. The rejected request was an ISI Audio write to device 5, parameter 0.
  With this parameter implemented the stock client reaches route 18 to 5
  and requests unity gain on sink 5. No slot 3 start was observed in that
  session. Camera uses the AMR factory described above.
* [ECam](baseport/drivers/camera/ecam.cpp) delivers video buffers. The stock
  recorder owns audio, encoding and muxing. Preserve preview, stills, muted
  video and buffer release. Never open a microphone from the camera driver.
* The SG2 board definition in the sibling emulator,
  `hwdb/board/include/siemens-sg2-elka.toml`, connects the built-in
  microphone to `DSP:AFE_MIC1`. Its evidence refers to EL71 L3 section 12.1
  and the E71 schematic, XG2001, MICP1/MICN1 and VMICP. PASIC ADC rate and
  MICBIAS commands alone do not provide this stream.

## Two interfaces to join

### Siemens DSP

BSP paths below are relative to [pmb887x-dev](third_party/pmb887x-dev).

| Evidence | Contract to verify in Simba |
|---|---|
| `unit/dsp/hle/user-rom.c` | Siemens 0801 PCM recorder, COM bit 6, 1280 signed 16-bit samples at D:0xD6DB. E71 firmware pcm_recorder_start 0xa06d8e58 and pcm_recorder_hisr 0xa06d9080 |
| `unit/dsp/audio/recorder.{c,h}` | 8000 Hz mono, 2560 bytes or 160 ms per block. Identify first valid block, final partial block, overwrite deadline and acknowledgement order |
| `lib/siemens/audio-route.c` | AUDIO_ROUTE_MIC_RECORD selects Record and AMR for PMB8876. The script format selector and the DSP transfer format are separate |
| `unit/dsp/audio/board/siemens/siemens.c` | Keep six DSetVmPar words locally. Start DConfAux on pipe 2 with PCM_REC, gain 0x7fff and words 1 through 5. Stop with the single VM_OFF word. Confirm the selected route supplies the parameters before use |
| `unit/dsp/lle/afe-mic.c` and `unit/dsp/audio/mic-record/test.c` | Independent input selection, level and recorder checks. Preserve the measured expectations |

**Shared memory prevents naive duplex.** In DSP word addresses the recorder
occupies [0xD6DB, 0xDBDB). [PCM0 and PCM1](baseport/siemens/dsp/audio.cpp)
use 640 words each at 0xD6DB and 0xD95B. The ranges coincide exactly.
Reserve the whole recorder region before changing the route. Initially reject
conflicting starts without disturbing the current owner. Include pending opens,
MIDI, tones, uploads and close in the ownership review. Determine whether the
stock apps need a start or stop sound while recording. A serial handover may
suffice. Establish a separate supported layout or mode before allowing duplex.
Splitting a received block into smaller pieces cannot reduce first-block delay.

### Nokia user side

RM-170 donor observations from AAMdaif selection at 0xf83b0aba and dispatch
at 0xf83b1016. These identify candidate paths, not live app traces.

| Slot | Direction | Transport |
|---|---|---|
| 0 | 48 kHz media output | F3/34 write |
| 1 | 48 kHz capture | F3/36 read, may start stereo even for a mono client |
| 2 | 8 kHz voice output | F3/34 write |
| 3 | 8 kHz voice capture | F3/36 read |
| 4 | Special AMR selection, code 0x524D4120 | Factory at 0xf83b1828, no fifth ring |

[ISI MDAIF](baseport/drivers/isi/mdaif.cpp) handles F3/32 start and stop
with F3/33 replies. Slot 3 accepts mono 8 kHz on route 18 to 5. Slot 1
remains unsupported. Aamm ordinal 44 at 0xf817ecc4 sends F3/36. Its F3/37
handler at 0xf817f8c8 reads a big-endian slot, 32-bit byte position,
channel code and rate code. Each successful read advances 2560 bytes in
a 7680-byte ring. A slow reader receives the latest complete block.
A stopped or unmapped stream cancels a pending read.

Run `tools/test-audio.sh mic` with the selected board and its base image.
The test writes a 1 kHz tone to the QEMU WAV input after capture starts,
then 500 Hz after reopening. The input backend seeks to EOF on enable.
The guest checks the signal relative to its mean to tolerate AFE DC bias.
For AMR the guest sends the compressed frames over the test serial port.
The host writes build/audio/mic.amr and uses FFmpeg to decode it. Check
32 frames per mode, 20 ms pacing and the 500 Hz tone in each decoded segment.
The test also closes ISC 40 after requesting 12.2 kbit/s and immediately
reopens it at 4.75 kbit/s. The first frame must belong to the new session.

Keep the [AAMdaif LDD](baseport/drivers/s60mdaif/aamdaifdriver.cpp) responsible
for mapping. Keep Nokia IDs, ring protocol and policy out of DSP and PASIC.

## Delivery sequence

### 1. Capture the two failing client sessions

- [ ] Boot the normal RM-170 image on E71. Trace Camera with sound off and
  on, then Voice Recorder start, pause if supported, stop and save. Record
  the first divergent request, return status, thread, selected slot, codec,
  requested rate, channels, ring geometry, first-read deadline and call stack.
- [ ] Follow the LAC assertion back through Aamm, AAMdaif, DevSound and MMF.
  Check route, gain, permission and factory requests before assuming a missing
  F3/36 handler is the first failure. Establish the stock error and cancel
  sequence, including requests pending when the client goes away.
- [x] Trace the Camera AMR factory and cover its ISI requests and replies
  in [mic.cpp](baseport/drivers/s60mdaif/test/mic.cpp).

### 2. Establish signal and resource ownership

- [ ] Compare v45 record open, volume and close traces on both models against
  the BSP. Check AFE input, bias, gain, mute, DSP job selection and clock holds.
  Confirm the 0801 recorder descriptor against the loaded user ROM.
- [ ] Run only the existing BSP AFE and recorder tests with known input. From
  the emulator checkout use `tools/unit.py -d siemens-el71 -u dsp-lle-afe-mic --audio-input`
  and `tools/unit.py -d siemens-el71 -u dsp-hle-mic-record --audio-input`.
  Check the matching BSP revision and board applicability before repeating on E71.
- [ ] [Measurement ADC](baseport/pmb8876/specific/adc.cpp) already powers the
  bandgap and observes a 150 us settling delay. Coordinate shared ownership
  with the [clock tree](CLOCKS.md). Do not copy the BSP standalone shutdown
  that disables ADC_CLC and BG_PWUP. Check battery and thermal readings during
  capture and after failure. The board owns physical input and power wiring.

Exit when a known microphone signal reaches DSP memory with measured block
period, level and silence floor, and resource release leaves other clients intact.

### 3. Implement an asynchronous PCM source

- [x] Extend the [DSP interface](baseport/pmb8876/inc/pmb8876_dsp.h) with
  capture open, ready notification, block retrieval, stop and close. Expose
  signed PCM and a fixed block size. Keep the mailbox, bit 6,
  script selectors and DSP memory private. Start with one owner.
- [x] Extend [script execution](baseport/siemens/dsp/audio.cpp) for record
  parameters and explicit stop. Keep state per session. Never replay a
  previous session's VM parameters. Clean up partial opens.
- [ ] Use the DSP interrupt and a DFC to transfer a completed block to a
  bounded queue. Verify the DSP acknowledgement ordering against firmware.
  Keep client callbacks and conversions off the ISR. Detect overruns and
  stalled input, finish each request once and invalidate late completions.
- [ ] Stop production before freeing buffers. Cancel pending notifications,
  release the route, bias and clock holds on every exit. Reopen after timeout,
  owner death and stop during the first block. Verify recording followed by
  PCM, MIDI and receiver playback and the reverse order.

Exit when an independent kernel test recovers a known tone, silence and a
timed transition with correct sample count, no repeated blocks and clean restart.

### 4. Deliver reads through MDAIF and DevSound

- [x] Dispatch by direction before playback channel selection. Implement
  the 8 kHz mono capture format. Preserve
  playback slots 0 and 2. Reject capture writes and playback reads.
- [ ] Apply MdaifAccessAllowed and owner checks to reads, enforce the stock
  recording permission path and test denied clients. Validate mapping lifetime,
  request size, alignment, ring wrap, offsets and outstanding read ownership.
  Synchronize unmap and cancellation before releasing a mapping.
- [ ] Reblock DSP samples to the actual donor request size. Track samples
  delivered separately from wall time. If slot 1 needs 48 kHz, investigate
  native recording rates and existing donor conversion first. Where compatible,
  convert explicitly with continuous filter state and accurate timing. Document
  an 8 kHz source as narrowband even when the output container is 48 kHz.
- [ ] Update CheckCaptureSlots in [startup.cpp](baseport/drivers/s60mdaif/test/startup.cpp)
  only for supported configurations. Retain wrong-direction checks, add exact
  read replies, wrap, cancellation, remap, slow reader and client-death tests.
  Verify a stock DevSound recording before relying on application UI.

### 5. Close the application issues separately

| Client | Required evidence |
|---|---|
| Voice Recorder | Record two distinct signals separated by silence. Save, reopen and play in the stock app. Decode independently, verify order, duration, level and final samples. Repeat stop/start and test cancellation and storage failure |
| Camera with sound | Record a scene with known visual and acoustic markers. Verify a decodable 3GP with both tracks, correct timestamps, first and last audio, no accumulating drift or reset. Compare short and minute-long clips and inspect startup delay against the 160 ms source block |
| Camera muted | Keep H.263 video working without opening the microphone. Check preview, stills and repeated transitions between photo and video |
| Error paths | Missing input, busy DSP, denied access, stop before first block and interruption return recoverable errors. No stale samples, stuck microphone or critical-thread panic |

Use the normal `tools/build-hybrid.sh --rm170` image for the application checks.
Use `tools/test-camera.sh` and the RM-170 ECam test from the
[README](README.md#camera) for video regressions. Inspect saved files with
ffprobe and decode both tracks with FFmpeg. A speaker WAV alone cannot verify
capture. Run matching audio tests such as `tools/test-audio.sh script`,
`startup` and `shared` separately as each path changes. Reuse the main build
and `build/audio/` sequentially. Record QEMU and handset evidence separately.

Track any codec, muxer, timestamp or policy failures independently. Verify
physical input, gain, noise, charging coexistence and power release on both
handsets before claiming hardware support.

### 6. Extend the working input

Add wired microphone selection, hotplug and independent gain through the
[accessory plan](ACCESSORIES.md). Investigate a proven duplex DSP mode,
then call routing and Bluetooth SCO. A working file recorder alone does
not establish full-duplex voice support.
