# Native playback without donor instruction patches

Research baseline: Simba 0677ff8, E50 RM-170 v07.36, Siemens EL71/E71.
This is a design study. The [adapter](tools/rm170_native.py) is now selected with `--rm170-donor`.
The RM-170 default uses [Simba DevSound](DEVSOUND.md).
Only the donor probes and static analysis below were run for this study.
The CPU, audio and QEMU results are earlier project measurements.

## Alternatives to the DevSound implementation

For a Simba backend that bypasses the Nokia mixer, the subsequent
[DevSound study](DEVSOUND.md) identifies a narrower launch boundary
inside the stock MMF host. The AudioServer option below remains relevant
when retaining Nokia EAP is a requirement.

Follow the [implementation plan](DEVSOUND.md#implementation-plan) for the
selected backend. If keeping EAP becomes necessary, test a source-built
**media output inside an AudioServer replacement**, retaining Nokia's
proxy, DevSound, decoder and policy. Before writing a server, measure the IPC and shared-buffer contract
of one complete session. The first experiment can fail cheaply. One DLL
export says very little about the size of that contract.

A second candidate is a replacement **GenericHwDevice** for the selected
media flows. It is worth testing if the server protocol turns out too large.
Prove policy, routing and arbitration before accepting a separate media path.
A dedicated player alone cannot cover all existing clients.

No stock switch was found that negotiates 44.1 kHz end to end on this ROM.
No replacement is proven yet. In particular, replacing AudioServer alone
does not solve all 30 playback edits. Seeking and the final recording buffer
are separate problems.

### What counts as patch-free

* Keep the supplier package untouched. Eliminate per-address instruction,
  literal, import-slot and vtable edits, injected Thumb code, runtime hooks,
  hardcoded stack layouts and calls to private ROM addresses.
* Whole DLL replacement by name and compatible export ordinal is supported
  by [romlink](tools/romlink.py). Its normal XIP linking **does change
  resolved references in the generated image**. A byte-identical XIP
  requirement would exclude that route. It would also exclude the current
  hybrid's ordinary kernel/user DLL rebinding. For that stricter target,
  look for an existing dynamic plugin slot that needs no ROM edits, or
  rebuild from source. No complete byte-identical route was established.
* ECom registration is data. Repacking an SPI file is still a binary data
  change. Prefer existing registration plus whole-module substitution when
  that distinction matters. No new donor changes were made in this study.

## Why preserve the optimization?

The [mixer and resampler plan](AUDIO_MIXER.md) describes how to compare new implementations with both EAP modes.

An earlier EL71 104 MHz comparison alternated the same stereo 128 kbit/s
44.1 kHz MP3 five times per rate in one hybrid with both EAP engines.
ARM busy time including interrupts was 57.19% median (57.01–57.58%) with
48 kHz forced, and 31.49% (31.47–31.86%) at 44.1 kHz. The difference
was 25.70 percentage points. These are guest workload measurements from
emulation. They do not measure battery life or two separately built ROMs.

The decoder emits 1152 frames per MPEG-1 Layer III frame. Nokia EAP renders
240-frame planar PCM32 blocks. Simba submits 320-frame stereo PCM16 blocks
to PCM0. A native 44.1 kHz output needs about 137.81 submissions/s versus
150 at 48 kHz. At the [MDAIF open](baseport/drivers/isi/mdaif.cpp) boundary
both rates are already supported. Switching just the hardware clock would
play converted audio at the wrong rate and retain the ARM cost.

## Evidence from the donor

The read-only probes used the extracted core before the audio adapter,
SHA-256 `4a4cfdac24be0b37690abda770b938242ff1ac56b858046eac9c89dd2837113b`.
It includes the unrelated SIP and ADN changes. Addresses below identify
observations for this version only.

### The rate decision

1. AudioServer loads 48000.0 from 0xf83b77a8 at 0xf83b75d4 and
   0xf83b76e8 for configuration and port construction. It also contains
   44100.0. The control at 0xf83b7846 calls LibEapControlUp ordinal 13.
   Earlier QEMU traces saw 44100 and mode 3 accepted at 0xf83b7b02 for a
   sole 44.1 kHz MP3. The converter loop at 0xf83dabe0 still ran. The
   common link from 0xf83b4156 still used rate code 64 (48 kHz).
2. The common output opens separately from the input. Earlier traces saw
   MP3 client 32/2/0/1 and sink 64/2/3/1. A forced raw route passed
   32/2/0/1 to the factory and failed before PCM. A forced global 44100.0
   broke startup and 48 kHz playback. Neither is a viable fallback.
3. In Unicorn with read/execute-only donor code, ran AAMdaif 0xf83b0aba
   for each rate in {32,64}, channels {1,2}, field +24 in {0,1,2,3}
   and direction +28 in {1,2,4}. All 24 rate-32 combinations returned
   invalid slot 6. At rate 64 both channel counts returned slot 0 for
   3/1 and slot 1 for 0/2. Independently, AACommon ordinal 3 at 0xf8406cbc
   reached the error veneer 0xf8406ed8 with reason 1 for 32/2/3/1 and
   the copy veneer 0xf8406ee0 for 64/2/3/1. No service request was needed.
4. No aligned direct CentralRepository export references were found in
   AudioServer, AAMdaif, AACommon, MixerAudioLink, EapDsp or
   LibEapControlUp. This scan cannot rule out indirect settings or other
   firmwares. The immediate comparisons above are independent of settings.

To repeat the selector probe, map the extracted XIP core at 0xf8000000
and use a separate writable stack. Enter Thumb at 0xf83b0aba with r0 zero
and the 40-byte descriptor by value starting in r1–r3, remaining bytes
at SP. Clear other fields. Read r0 on return. For 0xf8406cbc pass writable
object storage in r0 and the descriptor address in r1, stopping at either
veneer above. For the UID probe start at 0xf8224c78 with r4 pointing to
a test object, a pointer at object +4 and the UID at that pointer +4.
Stop before the factory call. These are isolated branches, not an
end-to-end test of the associated services.

### What can actually be replaced?

Scanned aligned export values in XIP code through `Rom.files()` and
`exports()` from romlink. These are candidate static edges, not a complete
runtime call graph. Export aliases, dynamic loads and callbacks require
manual checks. AAMdaif ordinal 10 and the DevSound selection branches were
also checked against the call sites.

| Component | Export slots | Findings |
| --- | ---: | --- |
| AudioServer | 1 | Only AudioServerProxy directly references the entry. The server owns the shared rate, EAP configuration, effects and sessions. |
| AudioServerProxy | 104 | Ten visible consumers, including AudioPolicyServer, NokiaDSY, MmfDevSoundServer, HwDeviceBase and encoders. Keep the proxy if possible. |
| AAMdaif | 33 | Only AudioServer directly references it, through ordinal 10. A factory replacement still has to implement the returned objects, callbacks and capture. |
| AACommon | 35 | Aamm, AAMdaif, AudioServer and MixerAudioLink use it. Ordinals 9/10 and 19/20 share addresses. Preserve aliases. |
| MixerAudioLink | 11 | AudioServer uses 1, 2 and 4. KJS also references 7. The common rate is already chosen by the server. |
| EapDsp | 3 | AudioServer and REapDsp use it. The worker must render the selected engine. It receives buffers through AAMdaifApi. |
| LibEapControlUp | 164 | AudioServer and EapDsp reference many control and render exports. The private filter loop is inside this DLL. |
| DevSoundAdaptationLayer | 15 | MmfDevSoundServer imports it. It also calls AudioServerProxy directly. |
| GenericHwDevice | 17 | DevSoundAdaptationLayer uses 2–9 and 15. ErrorConcealmentIntfCCI uses 10. |

The proxy's other users are DevSoundAdaptationLayer, GenericHwDevice,
AudVisHwd, RawHwDevice, AMRNBEncoderHwDevice and AACEncHwDevice. The
server contract extends beyond music. For the first experiment trace
`!AudioServer` startup, session creation, requests, handle transfers,
asynchronous replies and cancellation. Never infer the request count
from the number of DLL exports.

### MMF and ECom

The E50 ROFx registry contains MP3AudioPlayControllerPlugin implementation
0x101fafb7, Mp3ToPcm16Codec 0x1020658f and MmfMP3Codec 0x101faf85.
The resource `/resource/hwdev0x1020658f.rsc` exists. Matching strings
alone do not establish which player uses which codec.

In the donor, DevSoundAdaptationLayer at 0xf8224c78 dispatches four UIDs
to the ECom branch at 0xf8224c92 (ECom ordinal 13 at 0xf8224ca2).
Unicorn confirmed 0x10205dd9, 0x10206593, 0x1020659d and 0x1020659e.
Supplying either MP3 codec UID or a new UID 0x20000000 instead reached
0xf8224cc6, then GenericHwDevice ordinal 6 at 0xf8224cd4.
This tests that particular dispatcher, not a live MP3 session or all ECom
resolution. A new codec registration alone does not select a new sink.

The public [HwDevice interface](https://github.com/SymbianSource/oss.FCL.sf.os.mmaudio/blob/a39c075cce88671b23d13598fda2f7cbf008f3bb/devsound/hwdevapi/inc/mmfhwdevice.h)
describes buffer callbacks, initialization, pause, stop and custom interfaces.
The [reference MMF output](https://github.com/SymbianSource/oss.FCL.sf.os.mmaudio/blob/a39c075cce88671b23d13598fda2f7cbf008f3bb/mmlibs/mmfw/src/Plugin/AudioOutput/MmfAudioOutput.cpp)
uses DevSound capabilities to choose a rate and can convert in software.
The [reference controller](https://github.com/SymbianSource/oss.FCL.sf.os.mmaudio/blob/a39c075cce88671b23d13598fda2f7cbf008f3bb/mmlibs/mmfw/src/Plugin/Controller/Audio/MmfAudioController.cpp)
shows data sink and position ownership. Treat these as design references.
The same repository's EABI lists have 46/67/7 entries for MMFDevSound,
MmfDevSoundProxy and MmfDevSoundServer. E50 has 48/69/4 respectively.
The later A3F implementation cannot be assumed ABI compatible. The tree
does not supply the E50 private AAMdaif, MixerAudioLink and EapDsp sources.

[Qembian's 808 experiment](https://github.com/emgfc/qembian/blob/d9995d3577025f9ab23fe0af997dfc853050cdd0/src/adaptation/audiobridge/aamdaif/src/aamdaif.cpp)
delegates mixer links to the original factory and replaces device links
through ordinal 2. That changes transport downstream of EAP. E50 uses
ordinal 10 and a distinct mixer factory. No second E50 firmware was
available locally to establish cross-version compatibility.

## Options and limits

| Change | Can remove the single-stream conversion? | What would decide it |
| --- | --- | --- |
| CenRep, RSC, capabilities or EAP mode alone | No on the traced common path | The sink still opens at 64. Changing input capabilities can move conversion to MMF. |
| MDAIF, clock, DSP script or AAMdaif alone | No | The first three see converted samples. AAMdaif cannot select the server's EAP output. |
| Stock raw client | No with the donor factory | Even an accepted raw branch would need mixing, volume, EQ, focus and a second-client strategy. |
| Replace MixerAudioLink or EapDsp alone | Insufficient | One handles inputs, the other renders an already configured engine. Neither owns the common open. |
| Replace the EAP engine or its factory plus the sink | Possible, high coupling | Prove all port formats, buffer cadence and server timing. Reject any design that labels 44.1 kHz PCM as 48 kHz. A wrapper cannot reach private FIR calls through an ordinal alone. |
| Replace AudioServer and own its common media output | Candidate for keeping EAP | Keep the proxy ABI. Select the rate before the first open. Use original EAP when feasible. Route media through a source-built link to ISI. Preserve stock voice and capture links. |
| Replace AudioServerProxy instead | Possible, broader ABI | Ten consumers, aliases and shared sessions. Splitting getters and effects across two owners risks inconsistent state. |
| Replace GenericHwDevice or DevSoundAdaptationLayer | Second experiment | Preserve DevSound policy and decoder callbacks. Prove the server can authorize playback without opening a competing common link. |
| New MMF controller or sink | Useful scoped prototype | Select through ECom, preserve pause, metadata, DRM, routing and position. Ordinary DevSound output still hits the old mixer. Direct output needs shared arbitration with other apps. |
| Port a complete DevSound implementation | Long-term fallback | Rebuild client/server IPC, policy, custom interfaces, effects, capture and codecs with an E50 compatibility layer. |
| Faster fixed-point resampler before the mixer | CPU-only fallback | Agree 48 kHz at both ends and compare alias rejection, delay and CPU cost. This retains conversion and requires a producer that can negotiate the output format. |
| DSP decoding or sample-rate conversion | Separate research | A Siemens script selector named MP3-AAC does not establish a compressed input API. Verify input transport, buffer progress, mixed alerts, seeking and effects before committing to it. Moving work after Nokia SRC saves nothing upstream. |
| Different donor or vendor sources | Conditional | Requires a compatible binary set or buildable sources and a new ABI audit. A different hardcoded frequency does not handle mixed rates. |
| Runtime redirection, shadow pages, instruction signatures | Excluded | Still modifies executing donor code or depends on private addresses. |

## Alternative investigation with Nokia EAP retained

The primary [DevSound plan](DEVSOUND.md) now starts with [DSP capability
checks](AUDIO_MIXER.md#dsp-rate-matrix). The stages below apply only if
the Nokia mixer is retained. Once EAP has summed the inputs, the DSP
cannot recover separate sources or undo ARM conversion work.

1. **Separate the controls.** Use `--rm170-48k` for the donor playback path
   and `--rm170-donor` for native playback. Both apply the AMR hook.
   Keep the same board, input, gain, script and display. Record the
   resolved controller and device UIDs and both sides of each request
   for startup, one MP3, an alert and stop. Establish whether policy
   opens a second link before choosing the replacement boundary.
2. **Prove the smallest useful contract.** First build an isolated client
   of the original proxy and a test server with its own session state.
   Check completion, cancellation, ownership and close at 48 kHz before
   handling real PCM. If the startup contract requires recreating policy
   or all call routing up front, test GenericHwDevice instead. Do not
   silently acknowledge unknown operations. Verify recording and receiver
   traffic can keep the original AAMdaif factory and AACommon.
3. **Prove the native path.** For an idle speaker, try a single stereo
   44.1 kHz MP3. Choose 44.1 before configuring EAP and opening slot 0.
   Use actual 44.1 descriptors through a source-built media link. Avoid
   AACommon ordinal 3 for this link if using a new format owner. Preserve
   stock AAMdaif for other routes. Test EAP with a single engine and a
   fresh worker per idle transition first. Reuse an engine only after
   proving rebind and cleanup. Attempt 48 kHz once on failed native open,
   after releasing the failed slot and before consuming input.
4. **Mix at the active rate.** Keep one owner of speaker rate and position.
   Convert only incompatible secondary clients before summing. The earlier
   48 kHz MP3 overlay failed with EAP 0x1000c. Simply advertising 44.1
   turned 1600 Hz into 1470 Hz. Check both play orders, two native tracks,
   8/48 kHz WAV, simultaneous opens, MIDI first, DTMF, key clicks, mute,
   volume, EQ, call interruption and recording. Never retune a live ring.
5. **Replace behavior by group.** Of 30 playback edits, AudioServer (11),
   AAMdaif (4), AACommon (1) and EapDsp (1) cover mixer setup, errors and
   timing among other tasks. MMFAudioOutput (5), Mp3ToPcm16Codec (3),
   GenericHwDevice (1) and DevSoundAudioOutput (1) cover conversion and
   negotiation. AdvancedAudioController (2) and MmfDevSoundServer (1)
   include seek/cancellation changes. A working native tone does not
   establish that these edits can all be removed. Earlier original-mixer
   tests seeking to 17 s resumed near 10.18 s. Recheck position against
   decoded markers, pause/resume, preroll, last samples and drain.
6. **Gate the switch.** Verify the donor build without invoking the audio
   patch installer, accounting separately for AMR. Compare output duration,
   stereo frequencies, gain, start/stop and underruns on both boards.
   Use [the existing fixtures](README.md#native-playback) and repeat the matched ARM busy
   measurement at 104 MHz. Count conversion work in MMF as well as EAP.
   Require preserved native savings and a working 48 kHz control before
   changing the default. Measure ROM/RAM growth on the 16 MiB target.

The [AMR tail](MICROPHONE.md), SIP startup and SIM contact safety require
their own acceptance tests. Removing their safeguards to report zero
patches would not establish feature parity.
