# A Simba DevSound backend for E50 RM-170 v07.36

## Decision

Start with the [implementation plan](#implementation-plan) and the
[measured five-client baseline](AUDIO_MIXER.md#nokia-e50-native-playback-concurrency).
Prototype **MmfDevSoundServer.dll** as the first DLL replacement. Keep the donor MMFDevSound client,
its proxy and MMFAudioServer.exe. Implement the existing DevSound session
protocol inside the stock host process. Put the mixer and transport under
Simba's control, before any Nokia conversion to 48 kHz. This supersedes
the initial AudioServer-first experiment in [the native audio study](AUDIO_NATIVE.md)
for the goal of bypassing Nokia's media backend.

The [server](baseport/drivers/s60devsound/server.cpp) runs in the S60
shell with `tools/build-hybrid.sh --rm170`. It supports PCM,
MP3, AMR, tones and microphone capture. The [recording input](baseport/drivers/s60devsound/input.cpp)
owns the controller-side drain. AMR and 3GP use the original controller
code. The hybrid still uses the E50 client, proxy, host, codec libraries
and policy. Use `--rm170-donor` for the native Nokia comparison.

### Playback path

```text
Stock player / MMF controller
    MMFDevSound.dll -> MmfDevSoundProxy.dll
        MMFAudioServer.exe launches the DevSound thread
        client session -> Simba MmfDevSoundServer.dll
            one session endpoint per client
            shared route owner in simbaplayback.exe
            codec -> PCM -> direct streams or ARM fallback mix
            MDAIF media stream + private EL71 stereo overlay
            Siemens audio scripts -> DSP A/B -> loudspeaker or wired headset
```

The test PCM path bypasses DevSoundAdaptationLayer, GenericHwDevice,
AudioServerProxy, Nokia AudioServer and EAP. Keeping Nokia policy initially
may still start AudioServer indirectly. The distinction between bypassing
the PCM path and removing every dependency is important.

## Evidence collected

Baseline 0677ff8. Static inspection used the extracted E50 v07.36 core
identified in [AUDIO_NATIVE.md](AUDIO_NATIVE.md) and the existing 16 MiB
E71 hybrid. The executable probes used original E50 client and proxy
instructions in Unicorn. The implementation results below refer to QEMU on the EL71 hybrid.

### The two servers

| E50 component | UID3 | Export slots | Role |
| --- | --- | ---: | --- |
| MMFDevSound.dll | 0x100058cc | 48 | Public CMMFDevSound, observer delivery and custom interfaces |
| MmfDevSoundProxy.dll | 0x101f4581 | 69 | Session, events, descriptors and requests |
| MmfAudioServerProxy.dll | 0x101f4580 | 3 | Connects to the MMF host |
| MMFAudioServer.exe | 0x101f457f | 0 | Hosts DevSound threads and imports mmrmserver |
| MmfDevSoundServer.dll | 0x101f4582 | 4 | Per-client endpoint, policy and hardware adaptation |
| AudioServerProxy.dll | 0x102020c6 | 104 | Private Nokia links and controls used by ten direct clients |
| AudioServer.dll | 0x102020b4 | 1 | Nokia mixer and device links |

A scan of the built hybrid using [romlink](tools/romlink.py) image words,
DLL references and its Thumb branch exclusion found **one** external word
inside the DevSound server range. MMFAudioServer.exe at 0xf8222ae0 holds
0xf82196c1, export 1. No direct DLL reference table entry to that image was
found. Keep the file name, UID and export order. Ordinary XIP rebinding
changes the resolved import in the output ROM. It needs no instruction
hook or fixed-address injection. A literal byte-for-byte unchanged XIP
image is a stricter goal and is outside this approach. Dynamic loads and
non-XIP clients still need a separate check.

### Thread contract

The stock launcher at 0xf822235e loads the import veneer at 0xf8222adc.
At 0xf8222380 it calls EUser ordinal 1158 (RThread::Create) with a 16 KiB
stack and the address of the launch record. It waits via EUser 1783.
The entry at 0xf82196c0 builds a scheduler and calls 0xf8219548 (export 2).
The data layout agrees with the open Symbian
[TDevSoundServerStart](https://github.com/SymbianSource/oss.FCL.sf.os.mmaudio/blob/a39c075cce88671b23d13598fda2f7cbf008f3bb/devsound/a3fdevsound/src/mmfdevsoundserver/mmfdevsoundserverstart.h)
and [thread entry](https://github.com/SymbianSource/oss.FCL.sf.os.mmaudio/blob/a39c075cce88671b23d13598fda2f7cbf008f3bb/devsound/a3fdevsound/src/mmfdevsoundserver/mmfdevsoundserverstart.cpp).

| Offset on E50 | Evidence |
| ---: | --- |
| 0 | Two words from RProcess::Id (EUser 1849). The entry passes the record address as the ID reference. |
| 8 | Parent server pointer loaded at 0xf82196fe. Treat it as opaque until its lifetime and uses are verified. |
| 12 | Pointer to the output handle. 0xf8219730–34 stores the server handle through it. |

The success path then calls RThread::Rendezvous(0) and
CActiveScheduler::Start (EUser 1153 and 426). Copy required data before
rendezvous. The record lives on the launcher's stack. Preserve the existing
handle handoff, client identity, version checks, session sharing, startup
errors and shutdown. Test client death during open and while holding a
buffer. Verify the last session releases the shared route.

### Why keep the client

The [public header](https://github.com/SymbianSource/oss.FCL.sf.os.mmaudio/blob/a39c075cce88671b23d13598fda2f7cbf008f3bb/devsound/devsoundapi/inc/SoundDevice.h)
and [EABI list](https://github.com/SymbianSource/oss.FCL.sf.os.mmaudio/blob/a39c075cce88671b23d13598fda2f7cbf008f3bb/devsound/devsoundapi/eabi/MMFDevSound.def)
are useful even though the open version is newer. The first 46 slots are
a plausible map. In particular the E50 RTTI and vtable at 45/46 are for
CMMFDevSound. **The two additional slots 47/48 are RTTI and the vtable for
CMMFDevSound::CBody**, confirmed by the string N12CMMFDevSound5CBodyE.
They are not two additional public sound operations. E50 NewL allocates
12 bytes and loads the body pointer at +8. Slots 39 and 40 alias.
Do not infer object layout or virtual dispatch from function names alone.

The donor scan found 34 XIP consumers, including 16 referencing
CustomInterface (14). The built hybrid had 33 consumers of ordinals
2–37 and 42–44. This includes phone, tones, streams, camera, codec
configuration and speech clients. The proxy also has direct DevSoundCI
and DevSoundEffectCI clients. Preserving the client, proxy and CI DLLs avoids
replacing their public ABI, but the server must still handle their IPC.

The open A3F tree has 67 proxy slots and 7 server slots, versus 69 and 4
on E50. The [server build](https://github.com/SymbianSource/oss.FCL.sf.os.mmaudio/blob/a39c075cce88671b23d13598fda2f7cbf008f3bb/devsound/a3fdevsound/mmpfiles/mmfdevsoundserver.mmp)
depends on mmfdevsoundadaptor, mmcommonutils and a3ffourcclookup.
Use the public contracts and startup design as references. Importing
A3F unchanged would introduce another adaptation layer and an incompatible
private protocol. The older [Bluetooth implementation](https://github.com/SymbianSource/oss.FCL.sf.os.mm/blob/ebaa78373866f90dbf706e8d4eeb59ff65f1e107/devsound/sounddevbt/PlatSec/src/Server/AudioServer/MmfBtAudioClientServer.h)
is also different. It has separate playback and recording event requests.
E50 uses four asynchronous requests in the main event block.

## IPC probes

Run the donor with Unicorn ARM little-endian, XIP mapped read/execute at
0xf8000000 and separate zeroed writable storage for the stack, instance
and descriptors. Enter Thumb via the export table. For facade probes set
object +8 to body, body +8 to proxy. Place the hidden result pointer in
r0 and this in r1 for Capabilities and Config. Stop at 0xf8223f74 or
0xf8223f7c, the veneers for EUser DoSendReceive ordinals 1547 (sync)
and 1548 (async), before entering the kernel. Read the function in r1
and TIpcArgs at r2. For proxy-only probes use a fresh proxy and valid
writable argument storage. No instructions were changed.

These are observed first sends, not complete request/response tests.
Methods requiring a live scheduler, allocated buffers or callback state
were not validated by invoking an empty object. Method labels combine
the public DEF, forwarding code and the observed request shape.

| Operation | E50 proxy ordinal(s) | IPC function(s) | Evidence |
| --- | --- | --- | --- |
| Initialize with state, UID, FourCC | 8, 5, 6 | 0, 1, 3 | Proxy probe. Track the reserved/other branch 2 separately. |
| Capabilities, Config, SetConfig | 11, 55, 2 | 4, 5, 6 | 104-byte packages. Public SetConfigL first queries capabilities. |
| MaxVolume, Volume, SetVolume | 61, 56, 65 | 7, 8, 9 | Client probes |
| MaxGain, Gain, SetGain | 57, 50, 58 | 10, 11, 12 | Client probes |
| GetPlayBalanceL, SetPlayBalanceL | 21, 25 | 13, 14 | Left and right at +60 and +64 in the settings package. Client enforces a sum of 100 at 0xf8217c9c. |
| Event subscriptions | 48, 42, 32, 39 | 17, 19, 21, 23 | All four async |
| Corresponding cancellation | 49, 46, 43, 44 | 18, 20, 22, 24 | All four synchronous |
| PlayInit, RecordInit | 62, 9 | 25, 26 | Proxy probes |
| PlayData | 59 | 27 | Static at 0xf822375c. Without a buffer at proxy +120 it returns without sending. |
| RecordData, Stop, Pause | 1, 52, 54 | 28, 29, 30 | Client and proxy probes |
| Supported input and output types | 45, 47 | 39, 40 | Initial count query. Follow-up copy 41 seen statically. |
| SamplesRecorded, SamplesPlayed | 23, 15 | 43, 44 | Four-byte results |
| SetPrioritySettings | 40 | 46 | 16-byte input |

For IPC 0/1/3/6 the descriptor in argument 1 had header 0x30000068.
For 4/5 it was in argument 2. At 0xf8223520 SetConfig copies four words
into the package starting at +28. The observed TIpcArgs flags for
17/21 were 0x36, for 19/23 were 0x136 and for the cancels were 0x06.
Validate lengths, descriptor directions and completion status against
real calls before implementing the wire structures. Capture the full
buffer exchange, including how the proxy obtains data and recycles it.
Never treat request 27 as an inline PCM packet based on its name.

The N73 prototype in Git revision f7893e0, path
`hybrid/mmfaudioserver/mmfaudioserver.cpp`, provides a reference for
the handoff and event lifetime. It made no sound. Its event labels suggest
initialization, buffers, completion and messages respectively. Verify these
on E50, including order and error delivery. The earlier N73 tone range
cannot be reused. E50 PlayToneL already sends 31. Never complete idle
event subscriptions in a loop or leave synchronous Pause/Stop pending.

## What the backend must own

See the [ARM926 mixer and resampler plan](AUDIO_MIXER.md) for the processing paths and benchmark design.

* **Identity and isolation.** The current [Mdaif check](baseport/drivers/s60mdaif/mdaif.h)
  requires SID 0x101f457f, VID 0x101fb657, MultimediaDD and CommDD.
  [ISI](baseport/drivers/isi/mdaif.cpp) applies it to AMR and protected
  stream operations. The original host has those credentials. Keep the
  DevSound endpoint in this process and enforce the original caller's recording,
  routing and priority permissions. Do not let a client inherit the
  host's privileges. Validate IPC handles and descriptor bounds.
* **Process limits.** The moving memory model allows 16 chunks per process.
  With AudioPolicyClient running, the in-process mixer failed to create
  the third client chunk with -9. Keep the mixer heap and audio mappings
  in `simbaplayback.exe` (SID 0x7f887603, VID 0x70000001). It accepts
  the MMF host identity only. MDAIF grants this process E9 playback and
  directory access. The F3 media, voice and capture mappings and AMR
  operations retain their original identity checks. ISC 62 and 63
  carry PCM0 and PCM1. The legacy ISC 37 and F3 slot 0 were busy with
  the stock policy stack active.
* **One shared output.** A thread entry per client does not provide a
  global mixer. First verify thread and process lifetime with two clients.
  Use a single process-owned audio service with asynchronous session
  endpoints. Serialize open, attach, stop and last close. Avoid sharing
  client heap pointers across threads. Preserve cancellation and recover
  from an owner dying while a buffer or open is outstanding.
* **Transport.** Map through [MdaifDriver](baseport/drivers/s60mdaif/aamdaifdriver.cpp).
  Use the existing ISI service for stream open, buffer ownership, progress,
  routing, gain, effects and close. See [startup](baseport/drivers/s60mdaif/test/startup.cpp)
  and [shared playback](baseport/siemens/dsp/test/shared.cpp) for wire examples.
  Keep scripts and register access below this boundary. Slot 0 uses
  240-frame stereo planar PCM32 blocks. Slot 2 is the separate voice path.
* **Clock and position.** Choose 44.1 kHz for a compatible first stream
  and retain 48 kHz where required. Keep rate fixed while active.
  Prefer DSP mixing and conversion for validated routes. A second PCM
  feed needs its own transport. Preserve the existing F3 slot 0 contract.
  Use software only for unsupported combinations or shared processing.
  Track source frames per client and
  subtract pending data using actual sink consumption. Carry fractional
  phase across blocks. Handle final partial data, seek, pause and drain.
  A correct SamplesPlayed result cannot fix a controller that seeks to
  the wrong compressed frame.
* **Codecs.** Do not reuse the stock GenericHwDevice, HwDeviceBase or
  RawHwDevice blindly. Each directly references AudioServerProxy.
  Mp3ToPcm16Codec and MmfMP3Codec have no such direct reference. Test
  standalone decoder instantiation, input framing, output size and flush
  before relying on them. Neither a FourCC match nor ECom registration
  proves suitability. Keep stock controllers, metadata and rights checks.
* **Policy.** The original endpoint calls AudioPolicyClient, the adaptation
  layer, AudioServerProxy, custom interfaces, effects and HWRM vibration.
  AudioPolicyServer and NokiaDSY themselves use AudioServerProxy. First
  establish whether policy grants can be used without opening a second
  route. Verify phone preemption, mixing rules, mute, focus, headset
  routing, notifications and disconnect. If grants require a live Nokia
  audio link, retain that control plane until an equivalent policy owner
  is available. Never run two independent owners of the playback ring.
* **Input.** PCM uses slot 3. AMR uses ISI E8 and DSP record scripts.
  See [microphone](MICROPHONE.md) and [mic tests](baseport/drivers/s60mdaif/test/mic.cpp).
  Check camera, recorder, and capture/playback exclusion. The donor
  recorder discards a partial block if no final callback reaches it.
  Trace whether Pause can deliver LastBuffer before teardown. Stop may
  already cancel the callback. Keep the existing safeguard until a clean
  controller or session solution preserves every frame.

### Donor observer and policy trace

EL71 RM-170, original server. A diagnostic kernel logged the target
thread, session, argument types, descriptor lengths and capacities at
DSession::Send. These are the descriptor sizes at submission. The
direction below describes their use. Input TPckgBuf arguments can
be writable at the transport layer. The original proxy supplies
a 20-byte destination at argument zero. Its constructor at F8223D1C
passes UID 0x10207aba and handle -3.

| Operation | IPC | Other arguments | Observer |
| --- | --- | --- | --- |
| Initialize PCM, initialize by FourCC | 0, 3 | 104 bytes in 1 | InitializeComplete scheduled by client |
| Set volume, start single tone | 9, 31 | 104 bytes in 1 | ToneFinished via 21 |
| Maximum volume | 7 | 104 bytes out in 2 | synchronous |
| Subscribe to buffer | 19 | 16 bytes out in 2 | BufferToBeFilled or BufferToBeEmptied |
| Subscribe to finish | 21 | 16 bytes in 1 | PlayError, RecordError or ToneFinished |
| Start playback or capture | 25, 26 | none | first buffer via 19 |
| Submit playback | 27 | 16 bytes in 1 | audio remains in client-mapped chunk |
| Stop and cancel | 29, 20, 22 | none | cancels outstanding requests |

The PCM and tone guest had SID and VID zero and capabilities 0x138.
MMFAudioServer used 101f457f/101fb657 and 0x4813e. Its DevSound
thread registered with AudioPolicyServer via 2 and 4, then after
PlayInit sent 0, 1, 2 and 2 before first refill. The two receives
had 41 bytes and capacity 128 in argument 2. Playback rearmed 19
before calling the observer. Marking the third 2048-byte buffer
last gave PlayError(-10). In a separate six-client trial client 5
received PlayError(-9). The 500 ms single tone completed with zero.
These were shortened diagnostic trials, separate from the ten-trial
streams regression.

The capture client had SID and VID zero and capabilities 0x80000.
With no bitrate override, AMR returned 32 bytes and PCM returned
2560 bytes. Both issued 19, 21, 26, 19, 29, 20 and 22 after
initialization. The diagnostic held the first buffer and stopped.
The client death test separately observed IPC 28 before exit.

MMFDevSound.dll uses proxy exports 42/46 for 19/20, 32/43 for
21/22 and 39/44 for 23/24. Successful IPC 23 dispatches through
observer offset 28 at F8218724 (SendEventToClient). Errors dispatch
through offsets 12 or 20 for playback and capture. The 17/18
pair exists at proxy exports 48/49 but has no import from this
MMFDevSound.dll. None of the observed initializations used 17.

A raw request without argument zero failed with -38 and handle zero
failed with -5. With handle -3 the donor initialized successfully.
Cancel 18, 22 and 24 completed with zero and their pending 17, 21
and 23 completed with -3. With two simultaneous 19 requests, 20
returned zero and the second completed with -3. The first was still
pending 200 ms later. Simba deliberately rejects the duplicate with
KErrInUse so the original request remains cancellable.

On the original playback path with the native adapter disabled, the
MP3 controller and two WAV alerts used three different DevSound
sessions in the same process (SID/VID zero, caps 0x8138). MP3 set
priority with 46 (16 bytes in 1), then issued 3, 4, 4, 6, 19, 21,
25. Both WAV controllers queried input types with 39 and 41 before
3, 4, 4, 6. The MP3 controller read 44 and 5, then stopped with
29, 20, 22. The traced route had 336 writes, two silence blocks
and close status zero. Repetitive 19, 27 and 28 were sampled.
The capture and MP3 probes ended intentionally at KErrCompletion,
and the shortened stream probe omitted later membership trials.
Use the normal guests for pass/fail results.

### Policy trace points in the E50 donor

Static calls from the donor MmfDevSoundServer into AudioPolicyClient
provide starting points for the grant trace. Export 3 reads a two-word
value through its second explicit argument. The four paths below all
call 0xf81852ce with a constructed message. The values in the final
column are passed to 0xf8185708. Their semantics still need a live
trace before using them to admit clients.

| Server call site | AudioPolicyClient ordinal | Message value |
|---|---:|---:|
| 0xf821bb5c | 3 | 0x107 |
| 0xf821bbd2 | 2 | 0x108 |
| 0xf821bc82 | 5 | 0x10a |
| 0xf821bd1c | 6 | 0x10b |

EL71 QEMU LLE with the E50 donor and the streams fixture gave the
following sequence. Hardware breakpoints pause the guest, so use these
runs for ABI evidence only. Spectral checks require a fresh untraced run.

- 0xf82196c0 received process ID 25 in two words, a parent pointer and
  an output pointer. The session version at 0xf82195aa was 8.0.1.
- 0xf821d93e connects AudioPolicyClient (7) to a two-slot observer.
  Export 1 returns the owned message. Export 10 at 0xf821daee registers
  the client with process ID 25, two zeros and a one-element UID array
  containing -1. The message type is 12. The return value is an ID.
- 0xf821b4e0 sends the message via export 9. At 0xf81852ce the first
  words after the vtable were 1 and the ID. The PCM device UID at +144
  was 0x1020659d. Without this send the client never receives a callback.
- 0xf8184fa6 invokes observer slot 1 with action 2 and the ID.
  0xf821cb4c acknowledges through export 4 with zero. At 0xf8184fb2
  slot 0 receives type 1 and the same ID. Registration and an event can
  both succeed even when a later playback stage returns -9.
- Stop sends type 4 with the same ID. 0xf821b742 disconnects via export 8.
- IPC 46 after initialization did not change registration. For priority
  and preference (7, 1) and (21, 2), 0xf8223aca saw four words with
  trailing values 1, 0. At 0xf81852ce the first two fields appeared
  at +12 (signed 16 bits) and +56 (32 bits). The setters called by
  0xf821c530 and 0xf821c53c are AudioPolicyApiMsgs 20 and 4.
  The donor admitted the three test streams together. Other preference
  classes and preemption still need coverage.

### Music Player versus a direct controller seek

The E50 MusicPlayerEngine.dll uses an adapter on the engine at +24.
The interface table at 0xf94c1a78 maps offsets 0/4 to Play/Stop
through the MediaClientAudio player vtable at +12/+16. Offset 20 is
Pause, offset 28 is GetPosition and offset 32 is SetPosition
(MediaClientAudio ordinal 15 via 0xf94bf65e).

Both scan directions save the previous state, read the current position
and call Stop (0xf94bbec8 and 0xf94bbf42). They schedule the callback
0xf94bb5a7 with a 300000 us interval and enter state 5 or 6.
The callback adjusts the stored position and calls SetPosition at
0xf94bb59a. On release 0xf94bb488 cancels the timer and tests the
previous state at +76. State 3 takes the play path at 0xf94bb2e2,
including Play at 0xf94bb44e. State 4 returns to paused state.
The player variants reproduce a single target change while stopped,
without the key hold interval, UI or acceleration.

The separate direct-call test exercises the public API during active
playback. In the EL71 hybrid with the original E50 audio stack and
no native or AMR adaptation, a direct request for 17000000 us at
5007 ms read back 21945192 us. The waveform changed at 10190 ms on
both channels, 5183 ms late. Pause read back 675000 us twice, but
the resumed waveform failed the duration or replay check. These
observations concern the hybrid, not a physical E50.

With `original-player`, Stop, SetPosition and Play returned 17000000 us.
The sequence took 595 ms. The marker arrived 543 ms late on both
channels. The 300 ms timing gates failed, as did resume and tail
(90 ms versus 105 ms padded). The marker itself was present.

### Active MP3 seek in Simba

With the original controller and Simba DevSound a 17 s seek from
4978503 us read back 21978503 us. No seek request reached DevSound.
An explicit Pause, SetPosition and Play flushed the previous read-ahead.
The resumed input had 272 bytes before its next valid header. Decoder
resynchronization alone cannot determine that a seek occurred.

The [MP3 plug-in](baseport/drivers/s60devsound/mp3.cpp) registers the
existing ECom implementation 101fafb7. The ROM directory keeps the
original factory under NokiaMp3Controller.dll. The plug-in loads it by
name and passes through requests, object handles and playback events.
The controller playback state follows Play, Pause, Stop, Reset, Prime and
playback completion. During playback only, validate the position and call
the backend's virtual PauseL, SetPositionL and PlayL in order before
completing the request. Stopped and paused requests retain their original
semantics. No frame heuristic or instruction patch is involved.
The image check verifies separate factories and the original entry
instructions at 0xf8ee5518. The general hybrid linker still resolves
the donor import veneers. It does not replace the seek routine.

| v45 | Seek call | Readback | WAV offset L/R | Final tone / padded | Frozen pause |
| --- | ---: | ---: | ---: | ---: | ---: |
| EL71 | 42 ms | 17000000 us | +3 ms | 100 / 100 ms | 780000 us |
| E71 | 42 ms | 17000000 us | −217 ms | 105 / 100 ms | 590000 us |

The stopped-seek variant also passed on both boards after adding the
plug-in. E71 native playback retained the title, denied the restricted
track, mixed concurrent tracks and passed the six preset checks
(worst relative error 0.94 dB).

The offset uses the first audible tone as WAV origin and Play as timer
origin. E71 reported 848979 us at the first one-second poll. The negative
offset includes the opening delay. Both channels had the 3200 Hz target
and no stale audio after it.

## Implementation plan

This is the delivery order. The [DSP work](AUDIO_MIXER.md#dsp-investigation-and-implementation-order)
can start alongside step 1. QEMU LLE with `tcg,vcpu-timers=on` is the
acceptance environment for Simba on both EL71 and E71. Validate each
fast path with the corresponding board, DSP firmware and Audio Scripts.
Record guest performance separately from any physical measurements.
Steps 1–4 originally used F3 slot 0. Policy integration now uses private
E9 slots 5 and 4. Keep donor files unchanged. Land each step with its focused test and recorded result.

### 1. Make the donor comparison repeatable

- [x] Add `streams.cpp` and `streams.mmp` under `baseport/siemens/dsp/test/`.
  Build a guest EXE following `position.mmp`. Load
  MMFDevSound.dll by ordinal as in the [concurrency measurement](AUDIO_MIXER.md#nokia-e50-native-playback-concurrency).
  Use one observer per client. Record trial, client ID, request result,
  first buffer, buffer count, asynchronous error and final stop in ticks.
  Keep a timeout for missing callbacks. Report the first failing trial.
- [x] Add `tools/build-hybrid.sh --rm170-streams-test donor` using the
  standalone RM-170 build and sysstart mechanism of the position test.
  Use the original 48 kHz playback path without the native or AMR adapter.
  Add a dedicated streams mode in `tools/check-audio.py`. Reuse the
  WAV capture runner and build/audio. Position-specific close counts
  and seek markers do not apply. Check every opened route closes cleanly.
- [x] Run a single 710 Hz control, then 3, 4, 5, 6, 8 and 16 clients.
  Repeat six in reverse start order
  with 400 ms of scheduler time between starts. Match the callback and
  client table below. Check 710 + 100 × ID Hz in both channels. Align by detected tone onset,
  excluding teardown. Require 40 consecutive 100 ms windows with all
  admitted tones present together. Compare each expected bin against
  the strongest unused test bin with at least 3:1 amplitude separation
  and a nonzero floor calibrated from the single-tone control.
  Report silence blocks separately, including startup and teardown.
- [x] Add a release case. Stop one of five, then open a fresh client.
  Establish the donor's callback sequence and verify the four survivors
  continue. Save the measured outcome before setting its expectation.

| Requested | Audible client IDs (zero based) | Asynchronous error -9 before first buffer |
|---|---|---|
| 3, 4, 5 | All | None |
| 6, 8, 16 | 0–4 | Every ID from 5 onward |
| 6 in reverse | 5–1 | 0 |

All synchronous initialization and PlayInitL calls must succeed for this
fixture. The exploratory run measured five active mono clients in one
process. Do not limit session creation to five. Measure stereo, mixed
formats, priority classes and multiple processes separately.

Verified on the 16 MiB EL71 hybrid with RM-170 v07.36 in QEMU using
`tools/build-hybrid.sh --rm170-streams-test donor`. All nine trials passed
the callback and stereo spectrum checks. After Stop on ID 0, the new ID 5
received a 2048-byte buffer and IDs 1–5 were audible together for at least
four seconds. Silence blocks were observed and reported separately.

### 2. Capture IPC and boot the endpoint

- [x] Boot MMFAudioServer.exe with the source-built server. Confirm
  that the linked image redirects the host launch import to ordinal 1.
  Open two clients using the original DLL, initialize and read back
  different volume settings. Verify buffer exchange, cancellation on
  Stop and asynchronous overflow on the sixth active source.

The host passes the handle through the launch record. Session version
8.0.1 matches the check at 0xf82195aa. In state 1 the client schedules
InitializeComplete locally after IPC 0. Request 19 carries a writable
16-byte package in argument 2. Its four words carry request size,
LastBuffer, capacity and a new-chunk flag. The first completion transfers
the shared chunk handle. IPC 27 supplies a 16-byte package in argument 1
with LastBuffer at +4 and the submitted byte count at +8. PCM stays in the
chunk. IPC 21 carries PlayError via the completion status. Stop 29 was
followed by cancellations 20 and 22 in the streams guest.

- [x] Trace the donor [session and observer protocol](#donor-observer-and-policy-trace)
  through first refill, LastBuffer, close, overflow, duplicate subscription,
  cancellation and client death. Compare PCM, tone, MP3 with alerts,
  PCM capture and AMR. See the separate donor close defect below.
- [x] Create `baseport/drivers/s60devsound/` with the server MMP, frozen
  four-slot DEF and source. Add the `simba` variant of the streams test.
  Include the DLL in the Simba variants. Verify UID3 0x101f4582 and the
  [host import and launch record](#thread-contract) in the linked image.
  Keep the stock host, client and proxy. No fixed-address hooks.
- [x] Check every Simba hybrid before creating the flash image. Verify
  the worker SID 0x7f887603, vendor 0x70000001 and exact capabilities
  MultimediaDD, CommDD and ProtServ in TRomImageHeader::iS. Check
  the host entry, both recording factory imports and original AMR
  instructions. Flipping one bit in each of the four security words,
  three imports and the AMR entry failed the check independently.
- [x] Open a raw session using MMFAudioServerProxy exports 3 and 2.
  On Simba, IPC 0 with 103 or 105 bytes returns -6. Unknown IPC 999
  returns -5. Two pending IPC 19 requests followed by IPC 20 give -3,
  -14 and 0 respectively. Continue with two stock clients after close.
- [x] On EL71, call StartThread through export 1 in an isolated thread
  with a private 16 KiB heap. Exhausting it before entry gave rendezvous
  and exit -4 with no published handle. A fresh thread returned 0 and
  published one server handle. Open two 8.0.1 sessions on it. Initialize
  and cancel a pending buffer on the first, close it, initialize the
  second and close it. The thread exited with 0. The regular stock proxy
  then passed the invalid-length, unknown-request, cancellation and
  client exit tests above and below, followed by all WAV checks.

### 3. Deliver one PCM client end to end

- [x] Run `tools/build-hybrid.sh --rm170-session-test`. Verify direct
  PCM16 through the stock CMMFDevSound client, actual speaker rate by
  HAL and stereo separation via the test-only PMIC stereo probe.
  Left/right tones are 1000/2000 Hz at 44.1 kHz and 1500/2500 Hz at
  48 kHz. The regular EL71 loudspeaker is mono.
- [x] Separate session IPC in `server.cpp`, the shared playback worker
  in `mixer.cpp`, its client in `playback.cpp` and asynchronous transport in `speaker.cpp`.
  Each active source has a private worker session. Stop cancels and
  closes that session before releasing the client chunk.
- [x] Verify pause and resume through the E50 client. Read IPC 44
  against the consumed MDAIF position, freeze after the queued audio
  drains and check the exact final counts of 88337 and 96137 frames.
  Both include a short tail of 137 frames. Resume via PlayInitL
  transfers a fresh handle on IPC 19 because the client closes its
  old one at 0xf82182b6. Both runs ended with KErrUnderflow.

- [x] Register with AudioPolicyClient, handle action 2, reserve the
  mixer input, acknowledge and wait for event 1 before issuing a buffer.
  On EL71, stereo playback with policy reached 88337 and 96137 frames.
  Release policy after the callback returns or on Stop.
- [x] Handle IPC 46 before playback. The stock client requested 7/1
  and 21/2 for the two stereo streams. Both completed at 96137 and
  240073 frames respectively. This establishes coexistence for this
  pair only. A raw IPC test also checks the synchronous result.
- [x] Exit a second process via User::Exit with a live first buffer
  and no Stop. The subsequent EL71 run admitted all five clients,
  passed the spectrum checks and reported 259/206/75/108 PCM1 writes.
- [x] Exit immediately after IPC 25, with a returned chunk, and
  immediately after submitting the last 2048 bytes on IPC 27. The
  three EL71 child processes exited cleanly without Stop. All five
  clients subsequently played and the session WAV passed.
- [x] Verify the DevSession guest without UserEnvironment cannot
  start PCM or AMR capture or request the next AMR buffer. IPC 26
  and 28 returned KErrPermissionDenied on both boards. The session
  could still play. The separate DevRecord guest with just
  UserEnvironment could capture. Direct access to the private
  worker was refused.
- [x] Compare [different client identities](#e50-focus-probes)
  across six music, phone and alarm pairings in both admission orders.
- [x] Verify [handset speech preemption](#handset-speech-handoff) with
  the Siemens Call script on EL71 and E71 v45 in QEMU LLE. Both
  returned KErrInUse for the interrupted stream, a new Play and
  capture. The WAV contained 15 and 13 qualifying 100 ms windows
  at 700 Hz respectively, then 19 at 1300 Hz on each board.
  All four wired regression stages also passed on both boards.
- [ ] Verify the handoff during a connected GSM call. The ISI call
  service in baseport/drivers/isi/call.cpp only implements emergency
  number checking. A Phone preference does not create a call.
- [x] Implement the traced initialization, config, volume, priority,
  event, playback and position subset. The CSession2 instance owns
  each generation as a separate CPlaybackRequest and private worker
  session. Stop synchronously retires the active objects and worker
  before returning. Disconnect during open, refill and drain is
  covered by the three child processes above.
- [x] On EL71, reject a 15-byte buffer event descriptor, obtain a
  chunk and post both refill and completion while holding it. Stop
  completes IPC 19 and 21 with KErrCancel before separate cancels
  arrive. A late submission returns KErrNotReady. Repeat on the same
  session with a fresh handle. The complete session WAV checks passed.
  E71 capture and replay passed all eight AMR modes. EL71 passed
  single, dual, DTMF and sequence checks after cancelling a repeat.
  The donor client normally sends explicit cancels after Stop. The
  raw IPC test specifies Simba's behavior without those cancels.
- [x] Open the original MediaClientAudioStream.dll through export 3
  and submit 96137 frames of stereo PCM16 in one descriptor. IPC 3
  accepts FourCC 0x36315020 at offset +8. The observer received open
  success, one copy callback and KErrUnderflow after consumption.
  The stream can stop feeding without LastBuffer. A separate drain
  request tracks this case even while the next buffer is with the
  client. The paused state suppresses starvation.
- [x] Set and read stereo balance through CMMFDevSound exports 18 and
  15 while paused. At 44.1 kHz, 25/75 yielded a left/right amplitude
  ratio of 0.5. At 48 kHz, 75/25 yielded 2. A fresh output stream
  played 1 kHz left and 2 kHz right at unity balance. Require 12
  consecutive 100 ms windows with the expected ratio within 15% and
  at least 10:1 channel separation. The gain law attenuates only the
  quieter side. Matching the donor gain curve remains unverified.
- [x] Trace every 14-byte stream request at DMdaifServer before
  channel and owner selection for DevSession. Both boards issued
  three 44.1 kHz and nine 48 kHz E9 slot 5 starts with matching
  stops. EL71 had four slot 4 pairs. Six E71 slot 4 attempts fell
  back to the shared worker. No F3 media start occurred on either
  board. No empty blocks. The linked MMFDevSoundServer, worker,
  MMFDevSound, AudioPolicyClient, MP3 and AMR decoders have no
  direct EAP conversion or Nokia AudioServerProxy export references.
  AudioPolicyServer still references the proxy. This rules out a
  duplicate physical media stream in this test, not all policy IPC.
- [x] Keep the native rate and advance SamplesPlayed at each
  volume step including mute. Check the exact final 6.5 s sample
  counts, with EQ trials before the sweep and concurrent playback
  after it. Use 1700 Hz left and 2700 Hz right at both sample rates.
  Verify the 11 speaker gain codes via the test HAL, including
  mute. The WAV probe mirrors the speaker amplifier on the stereo
  route. Require silence for at least 100 ms then compare ten steps
  against the measured LLE response. These are QEMU regression
  fixtures, not a physical calibration or a Nokia gain curve.

  | Device | Rate | Left dB relative to step 10 at steps 1 through 10 |
  | --- | ---: | --- |
  | EL71 | both | -30 -27 -21 -18 -12 -9 -6 -4.5 -1.5 0 |
  | E71 | 44100 | -36.2 -34.6 -27 -24.9 -18 -16 -9 -7.4 0 0 |
  | E71 | 48000 | -36 -33.7 -27 -24.4 -18 -15.6 -9 -6.9 0 0 |

  The E71 power detector makes the waveform history-dependent.
  The last two PASIC codes were 9 and 7 even when the measured
  levels agreed. On a separate mono speaker trial, 1900/2900 Hz
  gave a different gain state. Compare this with the stock Siemens
  firmware before changing the compressor or the volume script.

### 4. Match five-client playback on one output

- [x] Run `tools/build-hybrid.sh --rm170-streams-test simba` against
  the donor test matrix. The shared worker passed the callback
  and spectrum checks in all nine trials with zero MDAIF silence blocks.
  Mono PCM16 is summed at 8 kHz then interpolated to 48 kHz with six
  16-tap phases. Native stereo bypasses this filter. The initial prototype
  admitted one common format at a time.
  Its five-source cap is provisional outside the measured mono case.
- [x] Repeat after adding stereo, pause and position tracking. Reserve
  slots at configuration time. On EL71 with 16 MiB, all nine trials
  passed again with zero silence blocks, including the 5 → 4 → 5
  replacement and reverse order. No deterministic start race yet.

- [x] Check scalar Q14 accumulation, five signed peaks, cancellation,
  half-step rounding, mute and all six interpolation phases. The host
  test splits an impulse across two 240-frame output blocks, compares
  each channel to a floating-point Hann-windowed sinc and checks exact
  DC gain and a zero tail. Run from the repository root with
  `python3 tools/devsound-coefficients.py > build/devsound-coefficients.inc`
  followed by `g++ -Ibuild -std=c++17 -Wall -Wextra -Werror -fsanitize=undefined tools/test-devsound.cpp -o build/test-devsound && build/test-devsound`.
- [x] Reuse both stopped DevSound sessions at 48 kHz. Mix 750/1750 Hz
  and 1250/2250 Hz, pause the first and resume it muted. The paused
  position held while the other advanced. Both reached their exact
  final positions (96137 and 240073 frames). The second signal was
  continuous through the first source draining and stopping. The four
  MDAIF closes in the session test reported zero silence blocks.
- [x] Mix 8 kHz mono with 48 kHz stereo on one 48 kHz output.
  Add the six-phase interpolator output to the stereo accumulators
  before saturation. Clear filter history when the last mono client
  leaves. The host test includes cancellation above PCM16 full scale.
  The EL71 session test passed both orders with 16037 and 192037
  frames for mono first, 96037 and 32037 frames for stereo first.
  In both cases the WAV retained the surviving signal across EOS.
  All nine mono trials passed again with zero MDAIF silence blocks.
- [x] Keep the first output rate across mixed stereo starts. Run
  44.1 → 48, 48 → 44.1 and 8 → 44.1 kHz conversion. Verify the HAL
  rate before and after the first client stops. EL71 passed the
  1370/2370, 1100/2100 and 800 Hz WAV checks without empty blocks.
  Positions in start order were 88237/192037, 96037/176437 and
  88237/32037. The same run used 259/208/76/108 PCM1 writes in the
  native tests and at least 13910016 free bytes during five clients.
  E71 passed the same positions and spectra with zero empty blocks,
  no PCM1 writes and a minimum free RAM sample of 13950976 bytes.
  This standalone test ROM used 56627200 bytes with 520192 free.
- [x] On EL71, query the supported playback FourCCs using CMMFDevSound
  export 43 and IPC 39/41. Change speaker volume from 10 to 7 while
  paused and resume with asymmetric balance. Use sinusoidal tones
  to avoid the 39th harmonic of 1250 Hz aliasing to the paused
  750 Hz input. Give the first short non-final converted packet
  one write period to acquire its next packet. The 48 → 44.1 kHz
  stream completed at 192037 instead of 1024 frames. All position
  and spectral checks passed without empty blocks. E71 repeated
  the session test with zero empty blocks and no PCM1 writes.
- [x] Complete the [routing contract](AUDIO_MIXER.md#five-client-routing)
  for the admitted mixed rates and filter drain under membership
  changes. Account for the final 5 ms filter block when an empty
  LastBuffer arrives after scheduling the last input frames. Both
  boards passed DevSession with that termination, either stop order,
  five-client transitions and uninterrupted survivors. The indexed
  host test checks the final zero-padded samples separately.
- [x] Serialize admission in the mixer on policy action 2, before chunk
  allocation. The policy-enabled EL71 image passed all nine mono trials
  with zero silence blocks. The sixth client received asynchronous -9
  without PCM. Reversing start order reversed the rejected ID. After
  stopping client 0, IDs 1–5 were audible.
- [x] Issue two PlayInitL calls without dispatching callbacks in between
  after four clients have received buffers. EL71 Simba trial 9 started
  IDs 4 and 5 at tick 19555. ID 4 received 41 buffers, ID 5 received
  -9 at tick 19556 without a buffer. The WAV contained IDs 0–4.
  All ten Simba trials reported zero empty blocks. This tests two
  outstanding client requests, not simultaneous server execution.
- [x] Compare trial 9 with the donor on EL71. Both stacks played IDs
  0–4 and returned -9 to ID 5 without issuing a buffer. The donor
  started IDs 4 and 5 at tick 34911, then issued the first buffer
  and the error at 34912. ID 4 received 42 buffers against 41 with
  Simba. MDAIF reported 51 empty blocks with the donor and zero with
  Simba in this trial. Both passed all ten admission and tone checks.
- [x] Repeat the session fixtures after queue allocation changes.
  EL71 used PCM1 for 259, 208, 75 and 109 writes. E71 stayed on
  PCM0. Both passed mixed rates, pause, mute, EOS and restart.
- [x] Hold a PCM recording buffer and request playback from a second
  client. Both boards returned -14 with no playback samples and 1280
  recorded samples. Stop both sessions and play 800 samples on the
  same previously rejected device.
- [x] Extend pause, mute and short EOS to five clients. On EL71,
  four stereo sources continued through the mono pause, muted resume
  and EOS. Final positions were 16037, 192037, 240037, 288037 and
  336037 frames. All seven MDAIF closes in the initial single-feed test reported
  zero silence blocks. During the five-client test, 18 system samples
  at 100 ms intervals showed at least 14471168 bytes free on 16 MiB.
- [x] Sample User::AllocSize at PCM submissions on EL71. With five
  clients, the largest observed heap totals were 57816 bytes in the
  mixer and 12116 in DevSound. Mono reached 4096 queued bytes of 4096,
  stereo 12288 of 12456. Stack use at the two sample points was 552
  and 688 bytes respectively. GetCpuTime did not return a measurement.
  These samples exclude transient allocations between submissions and
  are not stack bounds. The diagnostic build had zero empty blocks
  and PCM1 writes 259/208/76/109. The WAV checker flagged a competing
  bin at the second overlay onset while the primary remained audible.

### 5. Enable validated DSP routes

- [x] Run the [QEMU LLE board comparison](AUDIO_MIXER.md#qemu-lle-validation)
  with rates, equalizer, shared and mixer. All eight board/test
  combinations passed.
- [x] Resolve the E71 PCM1 reopen stall and the EL71 shared replacement
  timing failure. The live transition can add 20 ms of PCM1 silence.
  The shared fixture measures 20 writes after six startup writes with
  the original timing bounds and spectral thresholds.

- [x] Add the [independent PCM1 transport](AUDIO_MIXER.md#devsound-stereo-overlay)
  for late 48 kHz stereo starts in the EL71 test ROM. Share the
  primary output clock. Use control 3 on another MDAIF handle and
  the Simba ISC extension. Keep the donor F3 slots intact. Refresh
  the platform export and DSP import library for ordinal 35 before
  standalone builds.
- [x] Exercise the two-client and five-client paths with both logical
  stop orders. Keep PCM0 clocked after its original client exits.
  Reject a non-server stop, force ISC 63 busy before the first add,
  cancel a subsequent feed and reopen it on the same primary.
  EL71 reported 259, 208, 75 and 108 PCM1 writes and zero empty
  blocks across twelve MDAIF closes. The five-client minimum free
  RAM sample was 14426112 bytes. E71 uses one feed because of the
  measured gain mismatch. E71 reported no PCM1 writes and no empty
  blocks in eight closes, with at least 14467072 bytes free in the
  five-client samples. Check routing in addition to the WAV.
- [x] Repeat with the separate mixer and stock policy. A direct mixer
  connection from the test process failed with KErrPermissionDenied on
  both boards. EL71 recorded 259, 206, 76 and 108 PCM1 writes. E71
  recorded none. Both passed the position and spectral checks. Minimum
  sampled free RAM was 13918208 and 13959168 bytes respectively.
  The stereo pause checker allows one transition window with only one
  paused bin below threshold if both survivor channels stay above it.
  Muting either survivor channel in that window failed as expected.
- [x] After the E71 gain wait, prime the speaker queue before
  consumption. The E71 startup test passed with 415350 us to first
  completion after a volume change.
- [x] Run `tools/test-audio.sh rates`, `shared` and `mixer` individually
  on EL71 and E71 in QEMU LLE. Both boards passed PCM1 admission,
  gain, oscillator pitch, MIDI overlap, reopen, DTMF over PCM and
  control comparisons. No empty MDAIF blocks in the shared and mixer
  logs. E71 released PCM 415350 us after the volume change.
  See the [driver admission matrix](AUDIO_MIXER.md#dsp-rate-matrix).
- [x] Characterize the [admitted DSP pairs](AUDIO_MIXER.md#signal-quality-of-the-admitted-dsp-pairs)
  separately from admission. Measure interpolation images on both
  converted inputs and peak headroom and impulse response on the
  native 48 kHz pair on both boards. Keep unverified pairs off PCM1.
  These measurements cover selected tones and levels only.
- [x] Exercise 1 → 2 → 5 → 2 → 1 → 0 with staggered starts and EOS.
  Check both channels at each stage. All five clients reached 16037,
  192037, 240037, 288037 and 384037 frames on both boards. The session
  guest also exits during open, buffer ownership and drain. No empty
  blocks. EL71 reported 259/307/75/109 PCM1 writes and E71 none.
  Raising mixer priority exposed an admission race. With eligibility
  fixed at admission instead of first packet, EL71 gave 258/308/75/108
  PCM1 writes and E71 again gave none. All position and WAV checks passed.
- [x] Compare five staggered, independently scaled rational converters
  with indexed scalar convolution, including the final zero-padded
  block. Verify each accumulator before clipping in tools/test-devsound.cpp
  under UBSan. This check covers the ARM arithmetic only.
- [x] Verify the EL71 48 kHz stereo overlay against PCM0 at the
  same level. After the -10 dB speaker trim, 1100 and 2100 Hz measured
  1.012 and 1.057 times the shared feed. PCM1 writes were 260, 310,
  75 and 111. Both overlay starts were continuous in 10 ms windows.
  The mixed-rate survivor used an empty LastBuffer.
- [x] Detect repeated or missing overlay blocks. Use 1307 and
  2307 Hz so 10 ms does not contain an integer number of cycles.
  On the final overlay, remove the expected phase advance per
  10 ms FFT window. Peak-to-peak phase residuals were 0.0125
  and 0.0035 rad on EL71 and 0.0089 and 0.0060 rad on E71.
  Substituting either adjacent 20 ms block in the E71 WAV
  produced 0.88 rad and failed the 0.4 rad limit.
- [x] Compare the admitted EL71 PCM1 route against a scalar sum.
  Only 48 kHz stereo at the same rate without an open effect can
  start on PCM1. Compare twelve full 100 ms windows at full gain.
  Use the isolated 600/1600 Hz PCM0 waveform at matching phase,
  including its 300 ms periodic components. Add a 1100/2100 Hz
  oscillator at the levels measured on the shared PCM0 route.
  Use only the first full overlay window for phase alignment.
  Left/right relative RMS errors were 0.97/4.01% and peak errors
  0.53/2.47%. Attenuating one window by 20% failed the 6% bounds.
  The preceding position, rate and phase checks cover independent
  progress, clock stability and repeated or missing blocks. E71,
  converted audio and sessions with open effects stay on one feed.
  This comparison covers bypass at admission. Opening an effect
  later on a running pair uses the software overlay filter.

### 6. Complete media and switch the ROM

- [x] Run `tools/build-hybrid.sh --rm170-decoder-test` on EL71.
  Mp3ToPcm16Codec.dll exports 3, 4, 5 and 10 create, reset, decode
  and destroy the decoder. A single decoder handled 44.1, 48 and
  44.1 kHz in order, resetting between tracks. Six MPEG-1 Layer III
  frames per pass consumed 417/418 or 384 bytes at 128 kbps and
  produced 4608 bytes of stereo PCM16 each. Check 1 and 2 kHz zero
  crossings and peak levels after the two priming frames.
- [x] Compare all 27648 PCM bytes of the last pass against the fresh
  decoder. The reset restored identical output. The same bytes matched
  after passing 419-byte packets with a 272-byte leading fragment through
  the server's frame parser.
- [x] Feed the E50 controller's FourCC 0x33504d20 through DevSound.
  The controller stripped ID3 and submitted 4096-byte packets. Stage
  incomplete MPEG-1 Layer III frames, support 44.1/48 kHz stereo and
  split decoded PCM at the worker packet limit. The EL71 control
  consumed 1060992 frames at 44100 Hz without MDAIF silence.
- [x] Reproduce the [Music Player sequence](#music-player-versus-a-direct-controller-seek)
  without changing the E50 controller. EL71 `--rm170-position-test simba-player`
  passed all five tracks. Stop, SetPosition and Play took 32 ms and
  returned 17000000 us. Both channels reached the marker within 13 ms
  of the expected WAV time. The paused position held at 724000 us
  for 512 ms. The final marker lasted 105 ms against 100 ms padded.
- [x] Repeat on E71. The position returned 17000000 us in 32 ms.
  Both markers were 203 ms early relative to the first recorded sound.
  The output wave omits part of startup. Both tails measured 105 ms.
  The paused position held at 560000 us for 508 ms. Recognize track
  openings at 500/1000 Hz after gaps as short as 30 ms. Removing the
  seek marker, tail or opening on one side failed the checker.
- [x] Cover decoder startup on E71. A single decoded frame supplied
  960 frames for one write and only 192 for the next. The remaining
  768 frames were silent even with zero MDAIF empty blocks. Two writes
  of prefill still left partial writes. With [six buffered writes](AUDIO_MIXER.md)
  the diagnostic found no partial writes on the five tracks. The WAV
  checker also rejects gaps inside the control and both tail tracks.
  Silencing 30 ms of the left channel between control samples failed
  the new check at 700 ms.
- [x] Repeat the player sequence without diagnostic logging. Both
  boards read back 17000000 us, kept the paused position and played
  100 ms of the final marker with and without padding on both channels.

  | Board | Stop through Play | WAV marker relative to elapsed seek time | Position across pause | Pause |
  | --- | ---: | ---: | ---: | ---: |
  | EL71 | 46 ms | +13 ms | 765000 us | 503 ms |
  | E71 | 42 ms | −202 ms | 580000 us | 512 ms |

  The WAV offset compares time from the first captured tone with
  elapsed time from Play. E71 reported 810884 us of progress at the
  first 1006 ms sample. The offset includes differences in startup
  and capture time. It does not measure the duration of the API call.
- [x] Fix direct active MP3 seeking at the controller boundary.
  `tools/build-hybrid.sh --rm170-position-test simba` passed the
  unmodified five trials on EL71 and E71 v45, including both channels.
  See [the controller sequence](#music-player-versus-a-direct-controller-seek).

- [x] Run `tools/build-hybrid.sh --rm170-native-test simba` on EL71.
  Stock MMF played MIDI before and after MP3, both mono WAV alerts
  (8 and 48 kHz), a native 48 kHz track, a same-rate MP3 overlay
  and overlapping 44.1/48 kHz MP3 in both orders. All ten spectrum
  checks passed. MDAIF reported 285/311/110/285/110 writes and no
  empty blocks. Keep PCM1 assigned to media through MIDI completion
  when MIDI owns PCM0 at start.
- [x] E71 native playback passed the ten spectrum checks with no
  empty blocks after matching the donor ISI speaker setting of 7
  (script step 11) and disabling it on close. MIDI-first overlap
  measured 140.5/123.2 at 1000/1320 Hz against 140.9/115.1 using
  the previous native adapter. That adapter failed the MIDI note
  interval check with 460 ms. Simba measured 490 ms.
- [x] Apply half gain per mono channel. At the same speaker level,
  the E71 alerts changed from 2059/1944 to 1029/972 against 995/970
  in the previous path. EL71 measured 3740/3568. Both boards passed
  all ten native checks, including the 210 ms duration and the
  0.5–0.9 alert/music amplitude ratio on each channel. No empty blocks.
- [x] Repeat native playback after the decoder queue change. Both
  boards passed all ten spectrum checks. Each reported 284/309/109/284/109
  MDAIF writes with zero empty blocks. The E71 MIDI-first overlap
  measured 140.6/118.6 at 1000/1320 Hz.
- [x] Repeat the native fixtures after the mixer priority and admission
  changes. Both boards passed all ten spectral checks, with MDAIF
  writes 284/309/109/284/109 and no empty blocks. The E71 MIDI-first
  overlap measured 140.6/118.6.
- [x] Run the [native fixtures](README.md#native-playback) on EL71
  and E71 with a title in both ID3v2.3 and ID3v1. MediaClientAudio
  ordinals 30 and 24 returned one entry, title Simba 44100. Ordinal
  27 returned the original DRM interface and EvaluateIntent(EPlay)
  succeeded for the generated unrestricted file. Keep automatic intent
  handling enabled. The MP3 framer holds a possible ID3v1 trailer
  across packets and accepts only a complete 128-byte tag at EOF.
  Each run passed all ten pitch and overlap checks including 48 kHz
  over 44.1 kHz and vice versa. A temporary trace at the stream
  dispatcher saw exactly two 44.1 kHz and three 48 kHz slot 5 starts
  with matching stops and no second F3 media route on either board.
- [x] Open a three-minute ID3-tagged MP3 in E71 Music Player on
  C:\Data\Sounds\Digital. Title, artist and duration appeared.
  Pause held 2:05. After resume the song finished, with 5750 and
  2509 writes, no silence blocks and both closes successful.
  Repeat with the five EQ probe frequencies. See the [S60 UI
  verification](E50_EQ.md#music-player-on-e71).
- [x] Verify rights refusal on both boards in `--rm170-native-test simba`.
  Wrap the generated 1400 Hz MP3 in an OMA DRM 1.0 DCF without issuing
  rights. Use the same stream layout as COma1DcfCreator in Symbian
  mw.drm, omadrm/drmengine/dm/src/Oma1DcfCreator.cpp. The original
  player returned KErrCANoRights (-17452) at open. Speaker rate
  stayed zero. EvaluateIntent(EPlay) on the next unrestricted track
  succeeded and the unprotected 1400 Hz file played in both overlays.
  This covers denial, not acquisition or playback with a license.
- [x] Measure one, two and five active streams at a fixed 104 MHz
  on EL71 using the DevSession guest. The entire guest was busy for
  18.83%, 36.94% and 82.80% of the respective sampling windows.
  The two-source case used PCM1. Five sources included 8 kHz mono.
  Collect elapsed and idle microseconds in Pmb8876ClockTick with the
  governor pinned in the diagnostic build. Reset just after routing
  the first two stages and before the five-client position loop.
  Read after the 500 and 400 ms waits and after nine 100 ms iterations,
  before pause. This measures system load in QEMU LLE, not phone or
  emulator throughput. No empty MDAIF blocks. Maximum heap samples at
  PlayInit and QueuedL were 12900 bytes for the server and 58420 bytes
  for the mixer. Stack fill scans reached 2392 and 4836 bytes of
  16384. These samples exclude other entry points and are not upper bounds.
- [x] Repeat the 104 MHz profile on E71 with the single-feed path.
  One, two and five clients measured 19.52%, 37.20% and 79.95%
  guest busy time. The same probes reached 12900/58420 bytes of
  heap and 2392/4836 bytes of stack for server/mixer. The diagnostic
  ROM used 56655872 bytes with 491520 free. DevSession and all WAV
  checks passed without empty blocks. This measures the test ROM,
  not a production image or an absolute worst-case bound.
- [x] Exercise `tools/build-hybrid.sh --rm170-tone-test simba` with
  the original tone client (state 2). IPC 31 and 32 use offsets
  68/72 for the frequencies and 80 for the 64-bit duration. IPC 37
  supplies three 32-bit intervals at 88, IPC 33 uses descriptor 2.
  Use the ISI tone service on channel 60 after a policy grant.
  The three ToneFinished callbacks returned zero. On both channels
  EL71 played 1 kHz, 1400 + 1800 Hz and DTMF 15# for 510, 410,
  220, 220 and 210 ms. E71 measured 510, 420, 220, 220 and 210 ms.
  The isolated donor run on EL71 completed the single tone with zero
  and logged KERN 4 after the second request began.
- [x] Send the E50 sequence 00 11 0a 6c 19 0b through ordinal 21
  and IPC 35. After the three earlier tones both channels reproduced
  784 Hz for 270 ms on EL71 and 260 ms on E71. All four completion
  callbacks returned zero.
- [x] Handle SetToneRepeats through ordinal 13. At 0xf8223abc the
  proxy sends IPC 45 with a four-byte count in argument 1 and an
  eight-byte silence interval in argument 2. Use the ISI repeat and
  rest instructions for fixed-unit note lists. One extra play with
  150 ms silence passed on both boards. E71 produced 260 and 270 ms
  of 784 Hz separated by 150 ms. One ToneFinished completed both notes.
- [x] Repeat the session, tone, record and native tests on both
  boards after adding AMR playback. The session test identifies the
  strongest secondary stereo pair and requires 10:1 separation above
  the noise floor. The earlier first-match test misidentified 1100 Hz
  at amplitude 100 during a 1300 Hz onset at 5867. The unchanged EL71
  capture passed the corrected spectrum check. Both native runs had
  zero empty blocks. The EL71 MP3 packet and reset test also passed.
- [x] Verify timer-based repeats and cancellation in the tone guest.
  Stop an infinite 1200 Hz tone during the second 700 ms gap. Both
  boards captured two complete tones followed by two 784 Hz notes
  with a requested 175 ms timer gap. The latter sequence took 844 ms
  on EL71 and 1255 ms on E71, including output setup and drain.
  Measure elapsed time with the kernel tick period. Standalone tone
  output closes after the 60 ms drain, so WAV omits inactive time.
- [x] Localize the donor dual-tone failure. On EL71 the original
  AudioServer thread panics with LAC 0 during IPC 32. The kernel
  restarts with KERN 4 even if the client runs as a child. The failed
  device 4 write combined parameters 02 and 05. Store 05 independently
  of device 5. The donor now completes IPC 31, 32, 33 and preset playback.
  It still fails the separate repeat duration check (609 ms including
  tracing for a requested 675 ms).
- [x] Verify live volume changes over 48 kHz media. The tone session
  owns its gain. Job 7 scales its oscillator seeds and PCM synthesis
  scales each sample. The original ISI request retains its level.
  DTMF uses 10 ms units. At volume 5/10/0/5 EL71 measured
  1944/3886/0/1944 for 1 kHz and 1666/3332/0/1666 for 5 kHz.
  E71 measured 194/389/2/194 and 246/492/0/246. Allow the initial
  speaker ramp to settle. Check both music components in all four
  windows on both outputs.
- [x] Extend single and dual tones past the 255 by 255 ms ISI limit.
  Use zero ticks for sustain. Start the timer after PlayResp, issue
  StopReq on expiry, and consume StopResp and Ended before repeating
  or closing. The 800/1600 Hz dual tone requested 65200 ms. Both boards
  captured 65200 ms per channel. Including setup, completion took
  65219 ms on EL71 and 65413 ms on E71. Check both frequencies in
  every second including the tail. A three-second loss of 1600 Hz
  in the right channel failed the test.
- [x] Query playback and recording formats successively through stock
  client ordinals 43 and 44. IPC 39/40 select the list and IPC 41
  copies it in both cases (0xf822394c and 0xf82239f2). Verify PCM16,
  MP3 and AMR for input, PCM16 and AMR for output. EL71 denied record
  initialization without UserEnvironment (-46).
- [x] Run `tools/build-hybrid.sh --rm170-record-test simba` on EL71
  and E71. The original CMMFDevSound client (state 3, ordinals 6/7/2/17)
  consumed five 2560-byte mono PCM16 buffers at 8 kHz through event 19
  and IPC 28. SamplesRecorded returned 6400. The final three buffers
  each contained 120 periods of the 1 kHz input over 960 samples.
  Reinitialize the same client through ordinal 5 with FourCC 0x524d4120.
  The DSP produced 32 AMR-NB frames at 12.2 kbit/s. FFmpeg decoded 5120
  samples and measured the 500 Hz input at 225.5 on EL71 and 96.0 on E71.
  Both modes returned an empty LastBuffer on pause after RecordData.
  No controller or codec patches were selected for this fixture.
  State 2 skips buffer handler creation at 0xf8217b58. The handler
  selects record at 0xf8218330 and calls observer slot 4 at 0xf82183f4.
- [x] Forward the controller's borrowed recording buffer array to
  the codec. In the E50 input at 0xf8eead66, codec slot +32 receives
  the array in r1. The codec stores it at +36 and later indexes it
  via RPointerArrayBase::At. Check array identity on the three drain
  paths in DevRecord. An untyped call used to lose r1 on logging.
- [x] Decode AMR-NB playback via the original AmrToPcm16Codec.dll.
  Its factory, decode method and destructor use ordinals 2, 3 and 4.
  The decoder at 0xf836ab54 reads the frame header and trusts its
  caller to supply the full frame. Validate the mode and length before
  calling it. Submit a 5150-bit/s recording through CMMFDevSound in
  83-byte packets crossing frame boundaries. Both boards reported 5120
  samples and reproduced the 500 Hz tone. The saved file from the
  unadapted recorder still contains a truncated final frame.
- [x] Verify pause during a held client buffer. At 0xf8217dca the
  E50 client itself calls observer slot 4 synchronously with its empty
  final buffer (allocated at 0xf8217d5a). Sending queued audio after
  that point would deliver data after EOS. Count only buffers delivered
  to the client and close the producer on pause. Holding a 20 ms AMR
  frame for 90 ms before Pause gave one LastBuffer and 160 samples
  on both boards. Frames waiting in ISC are discarded. The earlier
  attempt to drain after Pause advanced the server to 320 samples
  while the client had already finished with 160.
- [x] On EL71 and E71, query the E50 speech encoder through CMMFDevSound
  ordinal 14. The same IPC number can target different objects. Argument
  0 is a 20-byte destination. DevSound uses 0x10207aba, the builder
  0x10200017 and SpeechEncoderConfig 0x10207ab2. Camera requested
  the builder on handle -2 and passed the encoder UID to command 1.
  SpeechEncoderConfigProxy at 0xf943d2c4 uses 0 and 1 for the count
  and list, 2 and 3 to set and read the bitrate. Verify that 12345
  is rejected without changing the selected rate. All eight rates
  from 4750 through 12200 bit/s produced 32 frames each and decoded
  to 40960 samples in total with the expected 500 Hz input.
- [x] Between PCM, AMR 4.75 and AMR 5.15, play two 800-sample
  mono buffers through the same client. Verify drain and exact position
  before each new recording. Both boards passed. Append the WAV stimulus
  on the first input callback since RecordInitL can return while the
  previous output is still closing.
- [x] Arbitrate finite tone playback and capture through the same
  worker as PCM. On E71 the Recorder key sound initially caused an
  E8 rejection. After arbitration the app recorded 21 seconds at
  5150 bit/s. An explicitly infinite tone prevents capture admission.
- [x] Isolate [Stop between AMR frames](MICROPHONE.md#stop-between-amr-frames-in-simba-devsound).
  In a debugger run on E71, input Pause before Stop flushed an extra
  64 bytes and all 736 saved frames decoded successfully.
- [x] Fix [Voice Recorder's last block](MICROPHONE.md#voice-recorder-with-simba-devsound)
  with a source-built recording input. Verify the AMR and 3GP factory
  imports and unchanged AMR code. Direct Stop, Pause then Stop and
  timeout on E71 produced 1558, 144 and 3090 complete frames.
- [x] Start recording immediately after PrimeL. A late successful
  InitializeComplete used to overwrite the recording state and discard
  the first buffer. On both boards the input now processes the pending
  buffer and propagates KErrDiskFull (-26) from either codec processing
  or finalization. A third pass on the same input receives LastBuffer
  and succeeds. The test injects leaves in a codec probe, without
  filling a drive.
- [x] Deliver a terminal recording error on AMR backpressure. In
  QEMU LLE on EL71 and E71 the driver delivered exactly eight queued
  frames and one E8/1F after a 300 ms stall in the raw ISC test.
  The DevSound input keeps 16 additional encoded frames while the
  client holds its chunk. DevRecord finished all 5120 samples after
  a 300 ms delay. After a 700 ms delay it received RecordError(KErrAbort)
  after 4000 samples including the held frame. The same client
  reopened, paused with 160 samples and replayed the
  5120-sample 5.15 kbit/s clip. No empty playback blocks.
- [x] Investigate why Recorder's one-minute limit saved 61.8 seconds.
  In the E71 RM-170 repeat, the input crossed 60 s at poll tick 56355.
  The next two polls still did not stop recording. Output write 41
  reached 479840 samples (59.98 s), write 42 reached 491680 (61.46 s).
  The next poll at tick 56680 triggered Pause at 56682. The last short
  write produced exactly 3079 frames, 43112 bytes, 61.58 s. FFmpeg
  decoded all 492640 samples. The app compares a second time value
  against its limit every 500 ms. The stop follows the completed file
  blocks, consistent with 41 KiB of 14-byte frames being just short
  of 60 s and 42 KiB representing 61.44 s. This explains the earlier
  duration within one poll. A repeat with alternating 500/1000 Hz
  input saved 3092 intact frames (61.84 s) with all 61 frequency
  windows correct. Preserve accurate sample counts and leave
  the app's limit policy in the app. See [capture timing](MICROPHONE.md#voice-recorder-time-limit).
- [x] On both boards, exit a child process immediately after requesting
  the next PCM buffer. Reopen from the parent, Stop immediately, then
  reopen and Pause before receiving data. Verify one empty LastBuffer,
  zero samples and recovery through PCM, all AMR rates and replay.
- [x] Resolve the donor RecordInitL timeout on EL71. F3 route 11 to
  sink 5 was rejected. The donor opens slot 3 from ISC 37 but reads
  from ISC 40. The first PCM response advanced by 2560 bytes and the
  client submitted IPC 28. Bind the read endpoint to the same process
  and retain exclusive stop ownership. Test route 18 separately.
- [x] Restart PCM after an explicit Stop with a pending read.
  On EL71 and E71 v45 the first donor F3/36 after restart
  used offset 2560. Resetting the cursor to zero caused a timeout.
  Route 11 now accepts an aligned first offset within the ring.
  The next donor read at 5120 confirms that delivery resumed.
  Route 18 still starts at zero. On both boards `tools/test-audio.sh mic`
  rejected offsets 7680, 2816 and a repeated 2560 after advancing to
  5120. `tools/build-hybrid.sh --rm170-record-test simba` passed the
  paired Stop and exit scenario and replayed the 500 Hz recording.
  See [the capture protocol](MICROPHONE.md).
- [x] Compare explicit Stop with client death in one slot 3 session.
  AudioServerProxy.dll ordinal 20 calls the stream at vtable offset 32
  from 0xf81906b4. The stream enters state 6 before AudioServer handles
  release type 4. Stop completes in state 1. Client death reaches the
  same release type without the proxy call and leaves state 0.
- [ ] Donor only. After client exit with a pending read, AAMdaif
  dereferences a null observer at 0xf83b0e18 after slot 3 Stop.
  Suppressing a late error response to the reader did not fix it.
  AAMM at 0xf817f98e decodes the status, slot and flags. The callback
  at 0xf83b0db8 checks the stream state before inspecting status or
  flags. Only states 5 and 6 avoid the unconditional -19 callback.
  Changing the Stop result cannot correct the missing transition.
  On EL71 and E71 v45 GDB recorded slot 3 states 5 → 2 → 8 → 0.
  AAMdaif at 0xf83b0fe0 set 0 before F3/36. AudioServer at 0xf83b427e
  called Stop, which sent F3/32 at 0xf83b0cda and entered
  CActiveSchedulerWait::Start. The state 6 setter at 0xf83b10a4 never
  ran. Both replies had a null observer, flags 1 and status 0. Dropping
  the Stop response would strand the wait. The Simba recording test
  recovered after the same exit and verified all eight AMR modes.
- [x] Boot the S60 shell with `tools/build-hybrid.sh --rm170`.
  The first 16 MiB images used 56635392 bytes and left 512000 bytes
  free. The E71 build with AMR playback and tone reservation used
  56639488 bytes and left 507904 bytes free. Adding the source recording
  input brings this to 56647680 bytes with 499712 free. The eight controller
  bytes at 0xf8ef85bc still matched the original ROM. The shell uses IPC 1 with the PCM16 control
  device UID 0x10206593 for recording and playback. The startup
  decoder supplies mono 32 kHz PCM. Before the mixer priority change,
  cold starts logged 16–18 silence blocks.
- [x] Record with the original Camera on E71 in QEMU LLE. Reserve
  the input in the mixer while the shutter sound drains. Wait for
  both speaker channels to close before sending the microphone route.
  Release on stop, cancellation or disconnect. A subsequent E9 start
  selects speaker independently of the last F3 route. Do not grant the
  mixer access to F3 microphone controls. See [measurements](MICROPHONE.md#simba-devsound-camera).
- [x] Record a long E71 video and verify Mute with the source input.
  The long clip had 905 H.263 frames and 146.02 s of decodable AMR.
  Mute saved only H.263 (88 frames, 14.1686 s).
- [x] Run the mixer thread at EPriorityAbsoluteHigh. The E71 cold
  boot changed from 146 writes with 16 empty blocks to 207 writes
  with none. EL71 also had 207 writes and zero empty blocks. From
  first to last active sample window in the EL71 WAV, all 694
  consecutive 5 ms windows had a standard deviation above 2.
- [x] Measure [A/V markers](MICROPHONE.md#camera-marker-measurements)
  in two E71 clips. The 89 pairs in the long recording stayed
  within one frame of relative variation. EL71 has no sensor in
  the tested QEMU configuration.
- [x] Resolve the initial video lead. Match the RM-170 controller's
  [video recording preroll](MICROPHONE.md#video-capture-preroll).
  Before the change the median lead was 213 to 322 ms. In the new E71
  recording all 30 transitions were within one video frame, with a
  median video delay of 47 ms and a 34 ms track duration difference.
- [x] Cancel a video AMR recording after 100 ms before the first
  frame. Reopen with the same profile then switch to Voice Recorder
  using MMFDevSound ordinal 25 in the same client. The first video
  buffer arrived at 378430 us on EL71 and 373815 us on E71. The
  first recorder buffer arrived at 32305 us on both. Both record
  tests passed PCM, eight AMR rates, stalled reads, overflow and replay.
- [x] Apply and disable the [five-band EQ](#e50-equalizer-protocol)
  through the original CMMFDevSound client. Check the center of band 3
  at 1100 Hz for 1.5 s of boost between two flat intervals. Require
  doubled amplitude at +600 mB and exact playback positions at both rates.
- [x] Match the [two-client arbitration experiment](E50_EQ.md) and
  process mixed media once through the PCM0 EQ. Run
  `tools/build-hybrid.sh --rm170-eq-test simba` on EL71.

  On EL71 the 1100 Hz left-channel amplitudes before, during and
  after the +600 mB boost were 3335, 6657, 3335 at 44.1 kHz and
  1978, 3955, 1978 at 48 kHz. On E71 the same measurements
  gave 1007, 2010, 1009 at 44.1 kHz and 988, 1972, 988 at
  48 kHz. The following table preserves historical measurements
  at 910 Hz with the previous bank.

  | Board | Rate | Before | Enabled | Disabled |
  | --- | ---: | ---: | ---: | ---: |
  | EL71 | 44100 | 3351 | 6709 | 3356 |
  | EL71 | 48000 | 2001 | 3988 | 2001 |
  | E71 | 44100 | 1005 | 2009 | 1005 |
  | E71 | 48000 | 989 | 1965 | 989 |

- [x] Recheck the common filter with `tools/test-audio.sh equalizer`
  on EL71 and E71. Both reported ten profile fits and six peak
  fallbacks. PCM0 kept one frame of delay across both PCM1 rate
  changes. PCM1 delivered 480 cycles at 800 Hz before reopening.
- [x] Apply [all six stock MP3 presets](E50_EQ.md#stock-music-player-presets)
  through AudioEqualizerUtility on both boards. Check the captured response
  and reject index 6 on a fresh repository.
- [x] Verify stock MIDI, DTMF, mute, PCM and AMR, caller permissions,
  capture exclusion and recovery on EL71 and E71. Repeat Camera with
  sound, Camera muted and Voice recorder capture and replay in a
  [single EL71 boot](MICROPHONE.md#el71-camera-and-recorder-in-one-boot).
  The 23.040 s AMR track was 24 ms longer than H.263. The muted file
  had no audio track. Voice recorder saved all 922 frames.
- [x] Verify [wired PCM playback](ACCESSORIES.md#wired-pcm-regression),
  ISI state and notifications, disconnect and explicit recovery. Run
  `tools/build-hybrid.sh --rm170-wired-test` on both v45 boards. The
  MMFDevSound client checked the 1C/2E state and both 1C/2F indications.
  HHS-150 played distinct stereo channels with a live gain change.
  Removal during 48 kHz playback returned KErrDisconnected after
  about 1 s. The next open played on the speaker. HHS-100/110 received
  both source tones in mono. IHM-100 isolated the two channels.
  Two simultaneous 48 kHz streams played 500/1500 and 900/1900 Hz
  on the speaker. EL71 used PCM1 for the second stream and E71 mixed
  in software. Stereo insertion disconnected both clients. MP3
  removal delivered KErrDied to MediaClientAudio, followed by a full
  replay on explicit Play. The live call check remains separate.
- [x] Compare [all nine direct E50 custom interfaces](#e50-custom-interface-dispatch)
  at 48 kHz on EL71 with `--rm170-eq-test donor` and `--rm170-eq-test simba`.
  Verify the shared EQ notification and update rights with two clients.
- [x] Implement stereo widening for stereo headsets with the Siemens
  [3DSet1 preset](E50_EQ.md#simba-wired-playback). Check the shared
  control and its notification on a second MMFDevSound client, actual
  channel response, EQ coexistence and wired route changes.
- [x] Measure and implement environmental reverb and bass boost.
  Run `tools/build-hybrid.sh --rm170-effects-test simba` with QEMU LLE.
  Check enable, rights, four room levels and disable on a second proxy, compare
  the 100 and 1100 Hz components and measure decay during supplied silence.
  Allow five seconds of dry tone for E71 speaker gain to settle.
- [x] Measure the E71 production image with the video recording profile.
  The ROM builder reports 29160 code bytes for MMFDevSoundServer.dll,
  52076 for SimbaPlayback.exe, 9108 for DevSoundAudioInput.dll and
  7460 for the Simba MP3AudioPlayControllerPlugin.dll.
  Total 97804 bytes excluding headers, alignment and shared libraries.
  The hybrid uses 56668160 of 57147392 bytes. See the 104 MHz workload
  and heap and stack samples above.
- [x] Record board results for the current speaker and microphone routes.
  On both v45 boards the native test passed ten playback checks, all
  six preset responses, denial without rights and recovery. The
  EL71 native donor comparison also passed playback and rights checks.
  The Simba startup sound used 207 writes without silence on each board.
- [x] Switch the RM-170 default to Simba DevSound. Both v45 images
  built with `--rm170` passed the linked image checks and booted in
  QEMU LLE. Each startup clip produced 207 writes, 877 ticks, zero
  silence blocks and close 0. Keep `--rm170-donor` and `--rm170-48k`
  for comparisons. The default omits both donor audio adaptations.
  The E71 donor image passed `tools/test-rm170-native.py` in Unicorn.
  Its adapter seek check is independent of the direct MMF seek above.

### E50 equalizer protocol

MMFDevSound.dll export 14 checks UID 0x1020382a at 0xf8217f9a.
It constructs DevSoundEffectCI.dll through 0xf821fbd0. The direct
AudioEqualizerEffect.dll factory at ordinal 8 returns KErrNotSupported.
The generic interface builder used for AMR does not see this request.

| IPC | E50 proxy | Purpose |
| --- | --- | --- |
| 52 | 0xf8223c24 | Apply the effect and five bands together |
| 53 | 0xf8223c38 | Release the interface |
| 54 | 0xf8223c4a | Read settings |
| 55 | 0xf8223ca0 | Subscribe to external changes |
| 56 | 0xf8223cd6 | Cancel observation |

The UID occupies a four-byte descriptor in argument 1. Get supplies
capacity in argument 2 and a writable descriptor in argument 3. Apply
sends the same data in argument 2. At 0xf821fd0e the client writes a
one-byte count followed by six externalized 20-byte descriptors. Each
has a one-byte 0x52 stream header. The first carries the enabled flag,
enforcement, update rights and limits. Replies use one-based band IDs.
Apply accepts ordered IDs 1 through 5 from direct clients and 0 through
4 from the RM-170 preset repository. Each record contains the ID,
level in millibels, width, center and crossover. Total size is 127 bytes.
The published Symbian AudioEqualizerProxy protocol uses different
commands and serialization.

Simba advertises 100, 450, 1100, 2500 and 8000 Hz with the widths
and crossovers measured at 48 kHz on the [donor](E50_EQ.md). The same
metadata is used at 44.1 kHz. The new bank uses parallel Q=1 filters
and linearly interpolated Q12 gain between 1 dB steps within ±1200 mB.
Enforcement is unsupported.

The MP3 controller can open the interface and subscribe after opening
a file but before IPC 3 initializes the decoder. Keep that control session
and outstanding notification across MP3 initialization. Releasing it at
that point disconnects the stock player from subsequent changes.

Each DevSound interface opens an independent control session to
SimbaPlayback. The mixer retains the applied profile and the ordered
list of interfaces across playback start and stop. All may write
initially. After Apply only the first open interface may change the
profile. Disable keeps the reservation. Closing the first interface
transfers it to the next one. The final close restores unity gain.
Changes are coalesced until the peer subscribes. IPC 55 returns the
136-byte notification consumed at F821FE34. The mask at byte 24 has
bits 0 and 1 for enable and disable, 4 and 5 for lost and acquired
rights and bits 20 through 24 for the five band records at byte 32.

The mixer sends a profile with each rendered primary packet after gain,
conversion and summation. The [TEAKlite module](DSP_EQ.md) processes
PCM0 at 44.1 or 48 kHz. The ARM fallback processes the mixed media
before any MDAIF tone. While an EQ interface is open, additional
clients join the main mix. An already playing secondary overlay
retains its position and uses the same profile on ARM.

### E50 custom interface dispatch

RM-170 v07.36 MMFDevSound.dll export 14 uses the UID table at
0xf8218e70. The branches at 0xf8217ef0 through 0xf8218140 precede
the generic CustomInterfaceUtility fallback. The EQ scope guest
queries the other eight entries once after PCM configuration and
releases each returned object before testing shared EQ controls.

| UID | Client factory | Role |
|---|---|---|
| 101faf46 | DevSoundCI 2 | Forwards a notification to the DevSound observer |
| 101faf92 | DevSoundCI 23 | IPC 58, commands 0 and 1 |
| 1020382a | DevSoundEffectCI 6 | Equalizer |
| 10203837 | DevSoundEffectCI 17 | Environmental reverb |
| 10203836 | DevSoundEffectCI 28 | Stereo widening |
| 10207aa8 | DevSoundEffectCI 39 | Loudness |
| 10203827 | DevSoundEffectCI 50 | Bass boost |
| 101fafd9 | DevSoundCI 9 | Input routing |
| 10200018 | DevSoundCI 13 | Output routing |

Both builds return the first two interfaces, input and output routing,
the equalizer, stereo widening, environmental reverb and bass boost.
Neither returns loudness.

On EL71 the original Bass Boost selected Q12 gains 11544, 4096,
4096, 4096, 4096. The 100/1100 Hz amplitudes changed from 800/3975
to 1710/3304. Simba adds 900 mB to band one, capped at 1200 mB,
without changing the stored user EQ. The speaker uses the Siemens
100 Hz bank. EL71 gave amplitude ratios 2.25 and 0.77, E71 2.80 and 1.03.

The donor default room produced no measurable tail. With reflections,
reverb, room and room HF at -600, -300, -300 and -100 mB,
the donor RMS fell from about 829 to 184 over half a second on EL71.
Simba mixes early reflections and four damped feedback delays on ARM
into both channels, preserving the stereo dry path. Delay storage
uses about 32 KiB while enabled. Wet RMS was 1073 on EL71 and 95 on E71 during
100–280 ms after the tone versus at most 2 for dry and bass. This measures
decay with silent input before Stop, not a drain beyond the last
buffer. The filters do not aim for sample identity with Nokia.

For stereo widening, configure 44.1 or 48 kHz media playback and request
UID 10203836 from MMFDevSound. The E50 proxy reads one externalized
20-byte descriptor (core.rom offset 3BCEEA) and a 32-byte notification
with the event mask at byte 24. The discrete level is at byte 12 and
the continuous-level flag at byte 16. Simba exposes 0 and 100 only,
defaults to disabled at level 100 and returns KErrNotSupported for
intermediate levels. Enabling at 100 selects preset 1. This is a Siemens
response, with no claim of matching the Nokia transfer function.

All four effects have independent owners and observers. A client keeps
the requested state across stream stops and accessory changes while its
proxy stays open. Releasing the last proxy resets that effect. Playback
after a disconnect still needs an explicit restart. On the speaker or
mono headset the widening request stays dormant. No preference is
written to disk.

The first two interfaces have deleting destructors at virtual slots 2
and 3 (tables 0xf8226604 and 0xf82265ec). The others use slot 1.
The output proxy can be constructed locally. The method at 0xf8225990
leaves with KErrNotSupported, while 0xf822599e sends the UID and two
words through MMFDevSoundProxy ordinal 10 (IPC 57). Proxy creation
alone does not demonstrate a routing change. The wired test checks the
separate physical event path through PhyWAS, ISI and Audio Script.

### Handset speech handoff

The internal ISI service entry `MdaifSetHandsetSpeech` runs on the router
DFC queue. The local speech route follows mono and stereo headsets.
Music Cable has no speech input and uses the handset route.
Opening the speech route ends the current tone and retires PCM1
before PCM0. It interrupts an active MIDI player with KErrInUse before
opening the Call script. A bank upload in progress still blocks the
open. For DevSound the service returns private
E9 interruption 37 to the playback worker. DevSound reports KErrInUse.
New media starts are refused while the speech path owns the DSP.
E9 interruption 36 still reports KErrDisconnected for accessory changes.

`OpenHandsetSpeech` runs the v45 Audio Script with PlaySpk, Call,
StddHand, Freq08 and Mono. It checks installation of the group 1 and 2
jobs 1C and 04 for the handset. With HHS-100/110 or HHS-150 it
selects PlayWired and WiredAcc 7 or 8, checks jobs 1C and 07, and uses
the script's MUX3 0x18 and DConf2S TXINSEL MIC2. E71 acquires its I2S pins. Close releases the pins and
DSP clock hold. Receiver PCM, a Phone preference and a call audio
route are three different operations.

Refresh the exported header and DSP import library after adding OpenSpeechCapture.

    python3 tools/mmpbuild.py export baseport/siemens/bld.inf
    python3 tools/mmpbuild.py build -I baseport/siemens baseport/siemens/dsp.mmp
    tools/build-hybrid.sh --rm170-speech-test

Only this test builds
`isi_speech.mmp`, with ISC resource E7 to request a handoff, check
capture exclusion and release the route. The test uses the real DSP
scripts and MMFDevSound client. It makes no RF call. It checks an
interrupted 700 Hz stream, refusal of a second Play and ordinary recording during
speech, then a complete 1300 Hz stream on the same client. The WAV
checker measures each tone relative to its own 100 ms window because
the E71 amplifier ramps up. The DAC may omit inactive wall time.

Before starting PCM the fixture requests speech over a standalone DTMF
tone and then over a held MIDI note. It requires the tone-ended response,
a successful speech start and KErrInUse from the running MIDI player.
After each handoff it releases speech before starting the next source.

The fixture inserts and removes mono, then stereo, while speech owns
the DSP. Each change closes the previous script before opening the next.
It checks ordinary capture exclusion after all four transitions.
OpenSpeechCapture keeps the Call script active. This profile disables PCM0
at 0xD6DB. Command 25 on pipe 2 with words {0x10, 0x7fff, 0, 0, 0, 0, 0}
starts the 1280-word COM6 recorder without opening RecordWrd. The headset
tone runs on group 2 job 0x4007. CloseHandsetSpeech stops capture before
closing the script and releasing the clock, including on removal.

After each Mic started speech marker the host supplies 500 Hz to MIC2.
The guest reads five 160 ms blocks per headset. After two settling blocks
each must have a peak above 20 and 80 ± 3 rising crossings of the mean.
The final blocks had 80 crossings on both boards. The output checker
requires 6–10 consecutive 100 ms windows per tone between the media
streams, with tone amplitude above ten times the 500 Hz component.

| Board | 700 Hz media | 1000 Hz mono | 1500 Hz stereo | 1300 Hz media |
|---|---:|---:|---:|---:|
| EL71 | 14 | 9 | 9 | 19 |
| E71 | 12 | 10 | 10 | 19 |

Both runs observed two MIC2 start/stop pairs, two MUX3 0x18 writes and
a final zero. The tone generator leaves the recorder buffer available.

There is no production call-state producer yet. The call service handles
only emergency number checks. The network service returns no service
or RF off. A connected call must acquire speech on activation and
release it on hangup, failed setup and loss of service. Network speech
frames, end-to-end duplex and wired call routing are unverified.

### E50 focus probes

RM-170 v07.36 AudioPolicyServer.dll references MixingRulebase.rsc
at 0xf818d574. ROFx private/101F457f/MixingRulebase.rsc contains
33 preference groups and 1089 16-bit cells. Playback settings observed
in musicplayerengine.dll at 0xf94bacaa are 80/0x01420001, in
aknalarmservice.dll at 0xf8e8c516 93/0x01210001, in Phone.exe at
0xf95391fe 100/0x01340001 and in PhoneEngine.dll at 0xf95bbe8e
100/0x01350001. These identify preferences, not live calls.

The donor EL71 streams probe used priority 10 followed by 90 in one
process. Music paired with each of the three other preferences in both
orders, music twice, 1 then 2, and 0 with Phone in both orders all
delivered 28 and 17 buffers with both 710 and 810 Hz present together.

In six two-process runs of the same test executable with the exact
priorities above, the donor mixed Music with Phone, PhoneEngine and
Alarm in either order. The first client received 29 buffers and the
second 16 or 17. Both tones overlapped for at least 1.8 s of captured
audio in each trial. The first continued after the second exited.
The temporary probe replaced the ten admission trials, so the regular
streams checker rejected its layout. These observations use the guest
log and a separate 100 ms FFT of the capture. They do not establish
preemption with distinct secure IDs or an active telephony route.

- [x] Repeat the six two-process pairs on Simba EL71. All six mixed
  710 and 810 Hz for at least 1.6 s, retained the first tone after
  child exit and delivered 27 and 14 buffers respectively. The
  decision to mix agreed with the donor. Buffer counts differed.

- [x] On EL71 use two executables with the same stream source but
  distinct secure IDs and capabilities. The first uses SID 0 and
  the streams MMP capabilities, the second SID 0xe8876071 with
  no capabilities. Start 710 Hz for 1 s before launching 810 Hz
  for 2 s. Continue the first stream until 3.4 s after launching
  the second. Use Music versus Phone, PhoneEngine and Alarm, then
  reverse which process gets the music profile in each pair.
  Both endpoints admitted all six pairs and kept playing after
  the second process exited. The donor delivered 38 and 19–20
  buffers respectively. Simba delivered 37 and 17. In consecutive
  100 ms FFT windows above one quarter of each tone's peak,
  the overlap lasted 2.3–2.4 s on the donor and 2.0–2.1 s on
  Simba. All callbacks reported zero errors. This diagnostic
  replaced the regular streams matrix during measurement only.
