# Microphone capture on Siemens SG2

Implementation plan for E71 and EL71 v45, DSP 0801, starting at Simba
`87a1f64` and BSP `8c28842`. The first client target is RM-170 on E71.
Check RM-133 separately before claiming compatibility. The checklist below tracks the wider application work.

Voice Recorder, video with sound and [wired headsets](ACCESSORIES.md) share the capture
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

## Headset capture

On EL71 and E71 the audio service selects the input on each PCM or AMR
start. The DSP retains that choice through close. RecordWrd uses Action 7,
Format 2, MMiOpt 2 and WiredAcc 7 or 8. DConf2S word 6 is 0x1A30
(TXINSEL MIC2). The wired script sets PASIC MUX3 to 0x18 and clears
it on close. The board attaches HEADSET_MIC only for a headset.
The [bias circuit and gain settings](E50_ACCESSORIES.md#headset-microphone-supply)
come from the schematics, AFE specification and v45 scripts. The
mic regression reads DSP.AFE writes at D:0xDE75 and checks the full
sequence of AFE_VTXCTRL states, including power-down (0) between
recordings and at the end. Physical levels and the effect of ExtLSMic
remain unverified.

| Input | AFE_VTXCTRL | TX gain | Nominal VMIC |
|---|---|---|---|
| EL71 MIC1 | 0x1C30 | +24 dB | 2.2 V |
| E71 MIC1 | 0x142C | +18 dB | 2.0 V |
| Both boards MIC2 | 0x1A30 | +24 dB | 2.2 V |

Run tools/test-audio.sh mic on each board. During 1 kHz PCM capture,
insertion leaves MIC1 active. The next open captures 500 Hz from the
mono headset. Both boards delivered 6400 samples per pass in 812240 us.
The second pass starts route 11 on ISC 37 and reads on ISC 36. It queues
a sixth read at offset 5120 before removal. The reader receives a rejection
before the disconnect indication. A retry at the same offset fails. The
test restores route 18 before AMR restarts internally for modes 0 through
3 and uses the stereo headset for modes 4 through 7. FFmpeg decoded
32 frames per mode with the expected 500 Hz component. The host feeds
MIC1 and MIC2 through independent WAV backends. During PCM the inputs
are 1 kHz and 500 Hz respectively. For AMR the selected input receives
500 Hz and the other 1 kHz. The 1 kHz amplitude must stay below 10%
of the wanted tone. The host also checks start/stop pairs and MUX3.

### Stock Camera with a stereo headset

Boot --rm170-simba with headset-stereo. On E71 use F5, on EL71 F9.
Open Media > Camera first. Wait for the viewfinder, switch right to
Video, record with the centre key and stop with the right softkey.
Return to Video and repeat with Options > Mute. The host appends
alternating 1 kHz and 500 Hz PCM16 at 16 kHz after capture starts.
The sensor has no scene. This checks audio selection and finalization,
not visual timing.

On E71, FFmpeg with -xerror decoded the 14817-byte 3GP. Its 43 H.263
frames lasted 6.922767 s. AMR decoded to 54880 samples (343 frames,
6.86 s) including the alternating tones. The muted file was 3004
bytes with 38 H.263 frames (6.119733 s) and no audio stream. Only
the first recording opened HEADSET_MIC, once at 8 kHz.

On EL71 the 14833-byte video had 43 H.263 frames (6.9274 s) and
55040 decoded AMR samples (344 frames, 6.88 s) with the same tone
sequence. The 3012-byte muted clip contained only 38 H.263 frames
(6.179733 s). Both decoded with -xerror. One HEADSET_MIC start and
stop covered the two clips.

Switching to Video after Music Player and Recorder in another E71
boot showed System error even after headset removal. It left empty
3GPLibTmpDir entries. Launching Camera first on a clean boot worked.

### Stock Recorder with a stereo headset

On E71 v45 boot --rm170-simba with headset-stereo and open Media >
Recorder. Start, append alternating 1 kHz and 500 Hz PCM16 at 16 kHz,
pause with the left softkey, resume and append a new sequence. Stop
with the right softkey. HEADSET_MIC started twice at 8 kHz and stopped
twice. The internal microphone never started. Play completed with 554
Mdaif writes, zero silence blocks and close 0.

The extracted C:\\Data\\Sounds\\Digital\\Sound clip.amr was 7664 bytes.
After the six-byte header all 547 frames were 14 bytes with header
0x0c. FFmpeg with -xerror decoded 87520 samples (10.94 s). The FFT
in 250 ms windows showed 1000/500/1000/500 Hz before Pause and
1000/500/1000 Hz after resume.

On EL71, repeat after both Camera captures in the same boot.
The 7566-byte file held 540 complete 0x0c frames. FFmpeg decoded
86400 samples (10.8 s) with both tone sequences. The two capture
intervals each opened and closed HEADSET_MIC once. Playback finished
after 547 writes with zero silence blocks and close 0.

## Native AMR-NB

The selected Record or RecordWrd script supplies all six DSetVmPar words for AMR.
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
channel. On producer failure, MDAIF sends one E8/1F after the queued
records. DevSound interprets this unsolicited stop during a read as
KErrAbort. Explicit Stop still receives its own E8/1F. This is a Simba
recovery contract. Other ISI replies retain their original delivery behaviour.

DevSound stages up to 16 encoded frames (512 bytes) privately while
the client owns the shared chunk. This absorbs slow controller writes
without enlarging the kernel queue of 2048-byte ISI messages. Stop
and Pause discard unread data. On a producer abort, report RecordError
after delivery of the queued frames. SamplesRecorded counts only
frames actually delivered through the client event.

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

## Simba DevSound Camera

On E71, `tools/build-hybrid.sh --rm170-simba` uses the stock camera
and video controller with the source-built DevSound server. Switch to
Video, press the centre key and stop with the right softkey. The first
attempt before mixer arbitration showed Already in use after the start
sound. Two subsequent recordings with arbitration saved both tracks.
The sensor had no scene, so both videos were black.

| E71 QEMU LLE | H.263 176x144 | AMR-NB mono 8 kHz | Audio minus video |
| --- | --- | --- | --- |
| Cold boot | 80 frames, 12.880967 s | 104000 samples, 13.000 s | 119 ms |
| Reboot | 74 frames, 11.911767 s | 96640 samples, 12.080 s | 168 ms |
| Source input | 905 frames, 145.701167 s | 1168160 samples, 146.020 s | 319 ms |

Both tracks started at zero and decoded with FFmpeg `-xerror`.
QEMU's WAV input seeks to EOF on enable. The first run with a prefilled
file captured silence. Appending alternating 500 Hz and 1 kHz PCM16
at 16 kHz during the second recording produced five consecutive one-second
tone intervals starting at 6.9 s. The source input run captured two minutes
of alternating tones. A black scene cannot establish synchronization
within the clip. No AMR controller adaptation was applied to the Simba image.

### EL71 camera and recorder in one boot

In the EL71 v45 production hybrid with `--rm170-simba`, use the
same alternating video source and microphone tones described below.
The first Camera file was 58509 bytes. FFmpeg decoded 143 H.263
frames at 176 by 144 (23.015867 s) and 184320 AMR-NB samples
(23.040 s, 1152 frames) with -xerror. All 17 measured transitions
between the injected tones were 1 s apart at 100 ms resolution.
The video had 23 brightness transitions. The microphone stimulus
started during capture. The 24 ms track length difference is not
a measurement of absolute synchronization.

Return to the viewfinder, select Mute and record a second clip.
The 11921-byte file decoded to 77 H.263 frames in 12.414833 s
without an audio stream. All four camera sounds closed after 16
writes each with no silence blocks.

Exit Camera and open Voice recorder without rebooting. Append the
test tones to the microphone input during capture. The 12914-byte
file contained 922 complete AMR frames, 147520 decoded samples,
18.44 seconds. The stimulus began about 8.6 s into the clip.
The recorded file and the subsequent in-app speaker replay both
contained alternating 500 Hz and 1 kHz intervals. MDAIF closed after
928 writes with no silence blocks. The separate FaxModem startup
exception was still present.

### Camera marker measurements

Use E71 v45 in QEMU LLE with a 10 fps MJPEG AVI looping every ten
seconds via `--camera video:build/audio/scene.avi`. Alternate full
frames of Y=44 and Y=210 every second, neutral chroma. Append a mono
16 kHz PCM16 WAV payload alternating 500 and 1000 Hz every second
after starting capture. Measure H.263 changes halfway between the
timestamps of the last old and first new frame. Compare 500/1000 Hz
FFT bins in 20 ms decoded AMR windows. FFmpeg decoded both clips
with -xerror. Both tracks started at timestamp zero.

| Clip | H.263 | AMR | Paired marker transitions |
| --- | --- | --- | --- |
| Long | 731 frames, 117.687 s | 117.960 s | 89 |
| Calibrated | 174 frames, 28.005 s | 28.280 s | 20 |

The long clip contained a 90 s active sound interval. The 89 matched
edges were consecutive and the relative offset spanned 158 ms, within
one 161 ms video period. Linear fit over the interval changed by 2.3 ms.
The two inputs started independently, so this measures drift only.

For the short clip use the launcher's --qemu-run-with-gdb. Observe
videodev_start and videodev_read_frame in the host debugger. At each
read, take the guest timestamp argument relative to the first read
and subtract the consumed input WAV duration, (file position - 44)
divided by 32000. Exclude positions at the header and after stop.
There was one sensor start. Across 257 samples the median source
offset was 22.154 s, 5th to 95th percentiles 22.149 to 22.158 s.
The first change to white paired with a change to 1 kHz at source
times 23 and 23.154 s. Subtract the source phase from the measured
video minus audio differences. Video led audio by 135 to 286 ms,
median 213 ms, first 215 ms and last 219 ms. The frame spacing
limits individual edge precision to roughly 81 ms. The original recording showed stable cadence with a startup offset.

### Video capture preroll

With sound enabled, CAMCMEDIARECORDER.DLL selects -330 ms at code
offset 0x3660, scales the adjustment to microseconds and releases the
first two ECam buffers before reading any image. In a separate muted
run the first frame reached DataL. On E71 the video recording client
requested 80/0x00950001, the voice recorder 80/0x00060001. CCapture
reserves the worker immediately and defers the video AMR route until
the controller preroll has elapsed. Stop and Pause cancel this wait.
There is no adjustment for a PCM request or for regular AMR.

Repeat with the production Simba E71 image. The recording used the
second sensor start. Across 382 reads the median source offset was
62.791423 s (5th and 95th percentiles 62.786922 and 62.795543).
The first 1 kHz edge corresponds to a source time of 63.791423 s,
paired with the dark transition at 64 s. The two tracks started at
zero. FFmpeg decoded 237 H.263 frames in 38.153667 s and 1906 AMR
frames in 38.120 s without error. After the first active window at
7.38 s the stronger FFT bin exceeded the other by at least 4.33x.
All 30 changes from 8.38 to 37.38 s were exactly 50 AMR frames apart.
Two quiet windows just before transitions fell below the absolute
onset threshold. The 28 pairs above that threshold gave a median
video minus audio residual of +43 ms. Using the dominant frequency
throughout the active interval gave all 30 pairs and a median of
+47 ms (range -25 to +130 ms, first +21 ms and last below 1 ms
in magnitude). The maximum residual was below one video frame.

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

### Voice Recorder with Simba DevSound

The unadapted controller in `--rm170-simba` requests AMR-NB at 5150
bit/s. A key tone was still using the DSP when the app started capture.
The first recording returned -14 and saved only the six-byte header.
Tracking tone ownership in the mixer allowed the same E71 app to record
and save. Use F5 on E71, then Media > Recorder.

On Stop, the stock client sent IPC 29 directly, followed by cancellation
of events 19 and 21. The trace contained 1138 RecordData calls. The
saved clip contained 15360 payload bytes, exactly fifteen 1024-byte
blocks. Of those, 1097 complete frames occupied 15358 bytes. FFmpeg
reported a two-byte fragment. A server callback after Stop arrives too late.

The Simba ROM now provides DevSoundAudioInput.dll from
[the recording input source](baseport/drivers/s60devsound/input.cpp).
The AMR and 3GP controllers both import only factory ordinal 11. The
input finishes pending work and requests Pause before closing the codec.
The codec receives the final buffer while the sink is still available.
The input suppresses new reads during drain. The donor comparison builds
keep their previous behavior.

On E71 v45 in QEMU LLE with no debugger, all three clips decoded with
FFmpeg `-xerror`. Every frame had the 5.15 kbit/s header 0x0c.

| End condition | File bytes | Frames | Decoded samples |
| --- | ---: | ---: | ---: |
| Stop | 21818 | 1558 | 249280 |
| Pause then Stop | 2022 | 144 | 23040 |
| Automatic timeout | 43266 | 3090 | 494400 |

The direct Stop clip contained the injected alternating 500 Hz and 1 kHz
tones and 308 payload bytes beyond the last full block. The timeout clip
lasted 61.8 s with a 60 s UI limit. The timer discrepancy remains open.
After the delayed initialization fix and mixer priority change, a fresh
E71 boot and direct Stop produced 846 complete frames (11850 bytes).
FFmpeg decoded 135360 samples with the two alternating input tones.

### Stop between AMR frames in Simba DevSound

The RM-170 v07.36 input closes before the server sees Stop. The following
addresses refer to that donor only.

1. DevSoundAudioInput Stop at 0xf8eeadaa clears its running state at
   +20, calls the codec's Stop, then calls CMMFDevSound::Stop (IPC 29).
   BufferToBeEmptied at 0xf8eeb2aa ignores callbacks in state zero.
2. AdvancedAudioController at 0xf8ee7a00 marks an input buffer final
   and processes it only if the pointer at +44 exists and the pending
   flag at +28 is one. The AMR codec clears the flag at 0xf8ef864e
   after consuming each buffer, including when it retains output bytes.
3. With no pending input, Stop skips the codec pass that would flush
   the file buffer at 0xf8ef8634. Changing IPC 29 handling is too late.

On E71 v45 in QEMU LLE with `--rm170-simba`, start Voice Recorder,
feed alternating 500 Hz and 1 kHz tones and press Stop. For the diagnostic
only, break at 0xf8eeadb4 before the state clear. The input in r4 was
running (state 2), and its codec at +12 had pending = 0. Call the existing
input Pause at 0xf8eead56 once with that input and return to 0xf8eeadb4.
CMMFDevSound::Pause at 0xf8217dba delivers an empty LastBuffer synchronously.
On return, the input was paused (3) and pending was one. Resume Stop.
The codec saw pending = 1 and the file contained ten full blocks plus
64 bytes. All 736 frames decoded to 117760 samples (14.72 s). The tones
alternated in the decoded audio. This run verifies the ordering only.
It does not count frames lost before the callback or change normal boots.

Check the exported clip from this run with the following commands.
For regression runs use the independent count of nonempty input callbacks
for the expected frame count, since a whole number of frames can be lost.

```sh
python3 - <<'PY'
from pathlib import Path
import subprocess

path = Path("build/audio/devsound.amr")
clip = path.read_bytes()
frames = 736
assert clip[:6] == b"#!AMR\n"
assert len(clip) == 6 + frames * 14
assert clip[6::14] == b"\x0c" * frames
pcm = subprocess.check_output(["ffmpeg", "-v", "error", "-xerror", "-i", path, "-f", "s16le", "-"])
assert len(pcm) == frames * 160 * 2
PY
```

A source implementation of the recording input must drain before closing
the sink. Keep an already pending frame intact, avoid a second final
callback when paused and suppress RecordData during finalization. Test a
Stop on a packet crossing the output block boundary separately. The AMR
codec can rotate the output buffer and receive LastBuffer in the same pass.
Keep debugger addresses and private field offsets out of production code.

### Why Stop loses audio with the donor controller

For the E71 QEMU comparison, restore the eight donor bytes
`88 47 3f 1a be 42 25 dd` at 0xf8ef85bc in the RM-170 v07.36 hybrid.
Count controller callbacks and audio writes to the temporary file,
excluding its six-byte header. With Stop, 238 callbacks of 14 bytes
produced three 1024-byte writes. The missing 260 bytes left the last
frame incomplete. Pause also lost data (3220 bytes in, 3072 written).

* Aamm at 0xf817e6f8 decodes the big-endian field at offset 10 of
  E8/1D. AAMdaif stores it at MMF buffer offset 28 (0xf83b19ac).
  DevSound reads LastBuffer at offset 36 (0xf821af32). The controller
  checks that flag at 0xf8ef8634 before flushing a short block.
* AAMdaif sets its stopped flag at 0xf83b1a9e–0xf83b1aa6 before
  requesting E8/1E. The producer and consumer check it at 0xf83b19c4
  and 0xf83b19fc. On Pause, ISC 40 detached before the E8/1F reply.
  Even if delivered, the E8/1F handler at 0xf817e6f0 calls the queue
  cleanup at 0xf83b19e4, which discards buffers without delivering a
  final one.
* In one GDB run, forcing the decoded field to 0xffff in r0 at
  0xf817e71a changed offset 28 to 0xffff. All 210 callbacks still
  had LastBuffer clear. In a separate run, setting only LastBuffer
  at 0xf821af16 on frame 50 immediately produced a 700-byte write.

These checks isolate the missing flush in the hybrid. They do not
establish how a physical E50 with the original modem ends recording.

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
suffice. Establish a separate supported layout or mode before allowing simultaneous PCM streams.
The [Call script test](DEVSOUND.md#handset-speech-handoff) records MIC2
while the DSP generates a headset tone without using either PCM buffer.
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
with F3/33 replies. Slot 3 accepts mono 8 kHz on routes 18 and 11 to
sink 5. On route 11 RM-170 opens from ISC 37 and sends F3/36 from
ISC 40. The first valid read from the same process binds the reader.
Only the opener may stop capture. After explicit Stop the route 11
reader retains its ring cursor. Its first F3/36 may specify offset 0,
2560 or 5120. Later requests must use the previous F3/37 position.
Route 18 uses one session and always starts at zero. Slot 1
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

### Voice Recorder time limit

In RM-170 VoicerecorderRecview.DLL the callback at 32f4 runs every
500 ms. At 315a, virtual slots +40 and +48 update the time fields
at +16 and +8. In state 3 the comparison at 32e6 checks the latter
against the field at +24, initialized to 60000000 at 38f0. At or
above the limit it calls 2e98. These offsets are relative to the
DLL code section.

On E71, log User::NTickCount and SamplesRecorded on Position,
OutputReady and Pause. With 5.15 kbit/s AMR, frames are 14 bytes
and last 20 ms. The sink writes 1024-byte blocks. Write 41 at tick
56336 corresponds to 479840 captured samples. Input polls returned
480480, 484480 and 488480 before write 42 at 56656. Poll 56680
returned 492480, Pause at 56682 saw 492640, and a short final write
followed. The saved 43112 bytes include the six-byte header. All
3079 frame headers were 0x0c and FFmpeg decoded 61.58 seconds.
The time that triggers Stop tracks completed output blocks rather
than the first input poll beyond the limit. The earlier 61.8 s clip
also falls inside the 61.44 to 61.94 s window. Do not truncate the
last block or rescale the input counter. The timing run had no usable
stimulus because the host wrote the WAV before capture was active.

Repeat with the alternating 500/1000 Hz WAV appended after the second
input poll. The 42nd write at tick 55540 corresponded to 491680 input
samples. Position at 55623 saw 494560, Pause at 55625 saw 494720 and
the final write at 55626 saved exactly 43294 bytes including the
header. All 3092 frames had header 0x0c. FFmpeg decoded 494720 samples
(61.84 s). The dominant FFT bin in each 0.5 s window starting at
0.7 s and stepping by 1 s alternated correctly in all 61 windows.
