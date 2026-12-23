# Mixing and resampling on Siemens DSP and ARM926EJ-S

This is a design and measurement plan for the [Simba DevSound backend](DEVSOUND.md).
The [native playback study](AUDIO_NATIVE.md) describes the Nokia E50 path,
its binary adaptations and the comparison ROMs. No new mixer or resampler
has been benchmarked yet.

## Recommendation

Use the Siemens DSP for mixing and sample-rate conversion wherever
measured results support the route. Keep a single music stream at its
native rate. Establish the DSP limits before investing in ARM filters.
The software path covers unsupported combinations and additional streams.

Follow the [DevSound implementation plan](DEVSOUND.md#implementation-plan)
for delivery order. The sequence below covers the DSP work. Develop
the one-feed reference independently so it can also verify DSP results.

## DSP investigation and implementation order

1. **Map the Siemens scripts.** Trace EL71 v45 from admission at
   0xa05125d2 and allocation at 0xa04b4c2a to format selection at
   0xa0512e44. Follow PCM formats 10/11, add/remove scripts, DSP job
   groups 3/5 and jobs 0x06/0x57. Identify direct accumulation, rate
   conversion, coefficients, gain and state reset. Inspect job 0x61
   history on reopen. Repeat on E71 using its own scripts. Use firmware
   addresses only as research references.
2. **Measure the DSP alone.** Extend the focused [rate fixture](baseport/siemens/dsp/test/rates.cpp)
   with independent tones and impulses. Exercise the matrix below on
   EL71 and E71 in QEMU LLE. Record the board,
   script, input formats, actual output rate, refill cadence, gain,
   measured pitch, alias rejection, latency, peak headroom and stop tail.
   Mark each entry supported, rejected or unverified per board.
3. **Prove two independent transports.** The current [ISI router](baseport/drivers/isi/mdaif.cpp)
   selects a playback instance by logical slot. A second request for
   media slot 0 does not create an independent producer. Keep the donor
   F3 protocol and slot assignments intact. Prototype a Simba-only
   asynchronous second stream in the existing audio service with its
   own buffer, owner, progress and cancellation. Preserve MDAIF access
   checks. Keep policy in the service and DSP jobs in the driver. Use
   Audio Scripts for all routes. Do not send raw DSP commands from DevSound.
4. **Integrate with DevSound.** Serialize admission and reserve the output
   rate and input together. Use PCM0 for the first compatible media stream
   on an idle speaker. Add PCM1 only when available and validated for the
   requested rate, gain, effects and channel layout. Preserve existing
   MIDI, tone, receiver and capture ownership. Test simultaneous opens,
   either stop order, primary exit while B plays, repeated B reopen,
   underflow, cancellation and client death. A failed add must leave A
   uninterrupted and release all partial B state.
5. **Fill measured gaps on ARM.** For unsupported pairs, extra clients or
   shared EQ, mix compatible clients into one existing PCM feed. Convert
   only sources that need it. Keep the original route when policy denies
   a client. Never use software mixing to bypass a call or capture exclusion.
   Start with scalar mixing and fixed-point SpeexDSP for required ratios.
   Implement a custom FIR or assembly only after profiling that fallback.
6. **Compare complete paths.** Benchmark native single-stream playback,
   two DSP inputs and a software overlay with equal speaker output,
   effects and source levels. Include transport and wakeup overhead.
   Require correct pitch, levels, continuity and independent completion
   before accepting an ARM workload reduction.

### QEMU LLE validation

Run each command with the matching `BOARD` and v45 fullflash in
`SIMBA_BASE_FULLFLASH`. The two SG2 boards share the 16 MiB build.
The launcher uses `tcg,vcpu-timers=on`. These tests exercise existing
Simba services independently of the DevSound test ROM.

| Test under `tools/test-audio.sh` | siemens-el71 | siemens-e71 |
|---|---|---|
| `rates` | Passed, 1600 cycles at 800 Hz | Passed, 1600 cycles at 800 Hz |
| `equalizer` | Passed, 480 cycles at 800 Hz | Passed, 480 cycles at 800 Hz |
| `shared` | Passed, 401505 us | Passed, 396890 us |
| `mixer` | Passed | Passed with control capture |

After MIDI replacement, EL71 completed writes five and six in 6700
and 13300 us respectively. Together they account for one 20 ms period.
The shared fixture primes six writes before timing the next 20 against
380000..420000 us. Both captures include 40 ms more PCM at the end,
so the earlier EQ and overlap windows use the same time origin as before.

The first E71 rate run stalled at PCM0 block 305 and PCM1 block 104.
On DSP 0801 the 8 kHz converter can store 0x5bbf in D:5218 at P:0B84.
D:7DCC holds the inclusive ring end 0x5bbe. The unity mixer at
P:4D92..4DA2 calculates a zero word count but enters its loop. A
watchpoint caught the output ring length at D:7DCB changing from
2400 to 2342 during this write. Waiting for the DAC alone did not
fix the cursor.

For a live PCM1 transition on a 48 kHz speaker, finish submitting
the limiter tail and call `Pmb8876Dsp::ChangeSecondaryRate` (ordinal
34). Refresh the platform headers and DSP import library before
standalone tests if the main build predates this export.

```sh
python3 tools/mmpbuild.py export baseport/siemens/bld.inf
python3 tools/mmpbuild.py build -I baseport/siemens baseport/siemens/dsp.mmp
```

On KErrInUse retry after processing as in [the rate fixture](baseport/siemens/dsp/test/rate_change.h).
On KRequestPending subscribe to PCM1 refill and retry the same transition.
The original converter wraps via P:03C2 during one extra silent 160-frame
block only for the one-past-end cursor. This can add 20 ms of PCM1
silence. Both equalizer captures retained continuous PCM0 with a one-frame
delay. Separate stop and open calls do not provide this transition.

### DSP rate matrix

The Simba rates fixture in QEMU LLE checked both EL71 and E71 with
PCM0 already running. A rejected PCM1 open returned KErrInUse before
the supported pair opened. The WAV checks cover continued PCM0 output,
independent gain, oscillator pitch, closing either feed and reopening.
The driver selects a subset of the DSP routes. A driver rejection does
not establish a hardware limit or the stock firmware's admission rule.

| Output Hz | Accepted PCM1 Hz on both boards | Rejected PCM1 Hz on both boards |
| ---: | --- | --- |
| 44100 | 22050 | 8000, 16000, 24000, 32000, 44100, 48000 |
| 48000 | 8000, 48000 | 16000, 22050, 24000, 32000, 44100 |

At 44.1 kHz, 150 paired blocks took 1088334 us on EL71 and 1088335 us
on E71. At 48/8 kHz the two 1800 ms intervals measured 1800000 us on
EL71 and 1800001 us on E71. Both captures had 1600 cycles of the
800 Hz voice marker through the switch back to 48 kHz.

DSP characterization beyond the current route selection remains open.

| A / output (Hz) | B input (Hz) | Evidence or question |
| ---: | ---: | --- |
| 48000 | 48000 | Unity path, job 0x57 parameter 0. Verify full-scale summation. |
| 48000 | 8000 | Parameter 5, threshold 384 words. Both boards measured 1800001 us for 90 B blocks. |
| 44100 | 22050 | Parameter 1. Both boards passed 150 paired blocks in about 1088336 us, 640 A words to 320 B words. |
| 44100 | 44100 | Unverified. Check unity at the native clock. |
| 44100 | 48000 | Unverified. Test true downsampling and alias rejection. |
| 48000 | 44100 | Unverified. Test true interpolation and long-term drift. |
| 44100 / 48000 | 8000 / 16000 / 22050 / 24000 / 32000 | Complete missing alert combinations, including mono. |

Stock EL71 v45 admission blocks a second PCM when the existing PCM
exceeds 32 kHz. This check is directional. Keep stock admission, DSP
capability and Simba policy separate. In particular, two successful
48 kHz inputs in Simba do not prove stock EL71 admitted that pair.

Use distinct stereo markers at the output to prove both streams are
audible. Verify gain changes on one input leave the other unchanged.
[Shared media EQ](E50_EQ.md) follows the rendered mix. While a
DevSound EQ interface is open, keep new clients on the main feed.
PCM and the MIDI synthesizer compete for A/B resources. Test MIDI first as well as music first. Use the
existing SRTDSP tone path when supported and PASIC for key clicks.
Refill A and B on their own notifications. PlaybackReady allows buffer
reuse. Before changing converter state, wait asynchronously for the
job list to finish via CheckPlaybackProcessed. Account separately for
audio still queued at the speaker.

### Signal quality of the admitted DSP pairs

In QEMU LLE with the v45 audio scripts, measure a 100 ms Hann-windowed
speaker capture at 1600 and 4800 ms of the rates fixture. The PCM1
converters upsample, so the unwanted components here are interpolation
images. The native 48 kHz pair has no rate conversion. These spot checks
do not establish a stopband guarantee for arbitrary music.

| PCM1 Hz | Tone Hz | Image Hz | EL71 dBc | E71 dBc |
| ---: | ---: | ---: | ---: | ---: |
| 22050 | 1102.5 | 20947.5 | -66.8 | -66.8 |
| 8000 | 800 | 7200 | -62.1 | -58.4 |
| 8000 | 800 | 8800 | -60.4 | -61.6 |

For a separate diagnostic, append 275 zeroed 320-frame stereo blocks
to each feed after the final 48 kHz reopen. Add a single 128-valued
frame on both channels of PCM0 at block 10 and PCM1 at block 30.
Use zero-based indices per feed. From block 45 on PCM0 and 145 on
PCM1, send five successive 20-block steps of a 12 kHz sine, repeating
0, A, 0, -A in both channels. The table shows the measured fundamental
in a 40 ms Hann window in each step, rounded to the nearest PCM unit.
These are raw rates-test routes at volume 10 on EL71 and 15 on E71.
The DevSound overlay additionally trims PCM1 on EL71.

| Speaker | 256 | 1024 | 4096 | 16384 | 32767 |
| --- | ---: | ---: | ---: | ---: | ---: |
| EL71 PCM0 | 2954 | 11823 | 18035 | 19119 | 19531 |
| EL71 PCM1 | 1368 | 5472 | 6343 | 7420 | 8080 |
| E71 PCM0 | 11 | 43 | 170 | 680 | 1241 |
| E71 PCM1 | 52 | 204 | 819 | 3272 | 6545 |

EL71 PCM0 reached a sample peak of 13818 at A=4096. The fundamental
of a clipped wave can exceed its peak. Both EL71 inputs depart from
linear scaling between 1024 and 4096. E71 PCM0 compresses near full
scale and PCM1 remains close to proportional for this stimulus.
The EL71 PCM0 impulse began 1178, -1836, 1726, -226, -238, 427
against a baseline of 130. PCM1 gave 810 against 126 for one sample.
E71 PCM0 gave 14, 8 against 10 and PCM1 gave 31 against 5. The E71
PCM0 response is close to the quantization floor. This measures the
complete speaker path including script filtering, gain and limiting.

The extra loud steps change the full-file threshold of the 800 Hz
cycle counter. The original seven-second region passed separately
on both boards. Keep the loud diagnostic out of the normal stimulus.
The regular rates check rejects an image above -50 dBc on either board.

### Evidence and target

Earlier EL71 emulation at 104 MHz used the same 44.1 kHz stereo MP3 and
both EAP engines in one hybrid. Five plays per mode gave these results.

| Output path | Median guest ARM busy time | Range |
| --- | ---: | ---: |
| 48 kHz forced, Nokia EAP converts | 57.19% | 57.01–57.58% |
| 44.1 kHz native, Nokia EAP retained | 31.49% | 31.47–31.86% |
| Simba mixer | Unmeasured | Unmeasured |

The 25.70 percentage point reduction includes the whole playback workload.
It is not a measurement of the mixer alone. To claim an improvement over
the existing native path, compare against the **second** row under matched
conditions. Measure on a physical phone before claiming a hardware gain.

### Nokia E50 native playback concurrency

Measured with the RM-170 v07.36 user side on Simba SG2 (16 MiB EL71,
QEMU with vcpu-timers). The hybrid used the donor playback stack without
the native-rate or AMR audio modifications. This measures native clients
in one process. Java MMAPI and a physical E50 remain untested.

Open one MMFDevSound.dll instance per source (ordinal 27), initialize
each in playback mode 1 (ordinal 6), set maximum volume and call
PlayInitL (35). Feed continuous signed PCM16 mono at 8 kHz in 2048-byte
buffers via PlayData (33). Use a sine of amplitude 600 and frequency
710 + 100 × i Hz for zero-based source i. Run the active scheduler for
five seconds after starting the clients. Count actual buffer callbacks
and verify the simultaneous tones in both channels of the 48 kHz WAV.

| Clients | PCM sources heard together | PlayError(KErrOverflow) before first buffer |
|---:|---:|---:|
| 3 | 3 | 0 |
| 4 | 4 | 0 |
| 5 | 5 | 0 |
| 6 | 5 | 1 |
| 8 | 5 | 3 |
| 16 | 5 | 11 |

All initializations and synchronous PlayInitL calls succeeded. In the
3/4/8/16 run, each trial had 40 consecutive 100 ms FFT windows with
every admitted tone above 330 amplitude units on both channels and
every unused test frequency below 82. MDAIF reported silence blocks
during the trials. These results establish concurrency only. They do
not establish uninterrupted playback or a specific EAP input limit.

Repeating the six-client trial with reverse start order and 400 ms
of scheduler time between starts changed the rejected tone from 1210
to 710 Hz. The sixth call led to asynchronous error -9 in both orders.
The five earlier streams continued. Use five simultaneous mono sources
as a compatibility case for Simba, leaving the stereo and mixed-rate
limits open until measured.

### EL71 v45 Java MMAPI

The stock Java playback bridge submits individual objects to the Siemens
Object Server (OBS). No general ARM PCM summation was found in the traced
native Java paths. The number of Java players is not the DSP input count.
This finding covers the firmware bridge, not code inside individual games.

Evidence from the EL71v45.bin image (SHA-256
`467c166b298472b6943fef4c39a9773ea64b0f883ca263d98de80cd79d8e2c27`),
Ghidra decompilation and ARM disassembly. Names below follow debug strings
in jnf_mediaplayer.c, jnf_native_player_table.c and jnf_mmapic.c.

| Stage | ARM address | Observed behavior |
| --- | --- | --- |
| Create | 0xa0cf9f9c, 0xa0cfa190 | NMediaPlayer creates an OBS object per successful request, sets loop count and volume, then registers it. The memory variant copies the input and calls Obs_SetInput_Memory. |
| Lookup | 0xa0d000b8, 0xa0d00730, 0xa0d007dc | Insert, look up by player ID and reverse lookup by handle. The 44-byte record links the ID and OBS handle. |
| Realize | 0xa0cfc4d0, 0xa0cfc36c, 0xa0cfc19c | The memory path prepares one object through Obs_SetInput_Memory and Obs_Prepare. |
| Start | 0xa0cfc60c | nStart looks up one ID, sets purpose 0x17, calls Obs_Start at 0xa0cfc7bc or Obs_Resume at 0xa0cfc7dc. Initial data goes to Obs_PushData at 0xa0cfc83c. |
| Refill | 0xa0cfca30 | nPushData selects the same player's buffer, copies the supplied bytes and calls Obs_PushData at 0xa0cfcb5c. OBS 0xa0cc7e80 resolves input 0 and delegates through 0xa0cdfc34 to an indirect write. |
| Control | 0xa0d681e4, 0xa0cfccc0, 0xa0cfceac | Volume, pause and destruction target an OBS handle. |
| Priority | 0xa0cce748, 0xa0cce914 | The callbacks map the handle back to Java and handle mam_prio_pause (0x800a) and mam_prio_stop (0x800c). |

The separate nPlayNote path also calls Obs_CreateObject (0xa0cfb300),
Obs_SetInput_Memory (0xa0cfb330) and Obs_Start (0xa0cfb3a8).
Obs_GetMixing at 0xa0cd2230 looks up a pair of format codes in a
12-column compatibility table at 0xa01ddea8 through 0xa01b12c6.
No direct call from the inspected Java bridge was established.

The property handler at 0xa0ccd490 returned true for supports.mixing
in a read-only Unicorn probe. JSR-135 guarantees at least two simultaneous
audio players for this property. It gives no exact maximum or implementation
mechanism. See <https://nikita36078.github.io/J2ME_Docs/docs/jsr135/overview-summary.html>.

### Live MMAPI results on EL71 v45

Ran the original fullflash above in QEMU with vcpu-timers enabled and a
test MIDlet installed from the emulated SD card. The running Java VM
reported supports.mixing=true. Each WAV was 6 s of mono 16-bit PCM at
8 kHz, peak 5700. The test requested audio/x-wav. A separate MIDI track
played note 69 for 6 s. The players were started successively without
stopping earlier players. The following cases ran without breakpoints.
The speaker capture was stereo PCM16 at 48 kHz. Hann-window FFTs over
300 ms well inside each interval gave these dominant tones in Hz.

| Start order, approximately 950 ms apart | First | After second | After third |
| --- | --- | --- | --- |
| 700, 1300, 1900 | 700 | 700 + 1300 | 1900 |
| 1900, 1300, 700 | 1900 | 1900 + 1300 | 700 |
| MIDI, 700, 1300 | 440 | 440 + 700 | 1300 |
| 700, 1300, MIDI | 700 | 700 + 1300 | 440 |

All four cases reported player states 200, 200, 400 after the third
start (REALIZED, REALIZED, STARTED). Both earlier players received
priority events. Reversing the WAV order changed the survivor.

On a separate debugger run, before the third Obs_Start at 0xa0cfc7bc,
both allocation flags at 0xa8d86490 and 0xa8d86494 were set. The first
160 signed samples at 0xf6001db6 and 0xf60022b6 matched the 700 and
1300 Hz WAV payloads byte for byte. At 0xa0986082 the active pipe 2
commands were decimal 45 and 49, with length 0xa0 and DSP addresses
0xd6db and 0xd95b. On the third start both active lengths went to zero.
The slot release routine at 0xa04b4e1c released A then B. The allocator
at 0xa04b4c2a saw both free and assigned A to the new stream. The two
earlier handles reached 0xa0cce914 with 0x800c (mam_prio_stop).

A second MIDlet build started eight WAVs 490 ms apart in the order
700, 1300, 1900, 900, 1500, 2100, 1100, 1700 Hz. Starts 3, 5 and 7 each
displaced both predecessors. Six priority stops and two final 0x800f
callbacks were observed. Eight 200 ms FFT windows confirmed the successive
sets {1}, {1,2}, {3}, {3,4}, {5}, {5,6}, {7}, {7,8} by launch number.

For these stock Java paths, two sources reached independent DSP inputs
and the third displaced both. No software fallback was observed. This
does not establish a universal limit for other formats, game-side
premixing, other firmwares or physical phones. Supporting a third
simultaneous PCM source extends this Siemens behavior and is required
for the measured Nokia native playback case.

The local experiment is in `~/dev/sie/pmb887x-emu/build/j2mix/` (ignored
build output). The final `sd/mix.jar` runs the eight-WAV case first,
then the four three-player cases above on successive Run presses.
`Mix.java`, `tones.py` and `compile.sh` reproduce the fixture with the
local MIDP API, ECJ and ProGuard. `trio.wav` and `out.wav` are the two
captures. Their zero RIFF and data length fields were filled from the
recorded byte counts. `verify.py` and `measure.py` use capture-specific
offsets. `cmd.log` and `trace.log` contain the debugger observations.

## Candidate implementations

| Candidate | What to evaluate | Limits |
| --- | --- | --- |
| Early Android AudioFlinger | Packed PCM16 mixing, per-channel gain, ARM multiply-accumulate loops, sinc filtering | Extract the arithmetic ideas. Android buffer providers and scheduling assume a different system. |
| SpeexDSP | Fixed-point polyphase filtering, rational phase tracking, quality levels | Check startup cost, coefficient generation, table size and the selected direct or interpolated path. |
| Simba ARMv5TE | Specialized stereo, mono and unity-gain paths, exact phase schedules | Keep a scalar reference. Add assembly only for measured bottlenecks. |
| Siemens DSP | Existing synthesis, tones, gain and supported secondary PCM combinations | Hardware jobs share clocks, routes and memory. Verify each combination. |
| Rockbox | Additional embedded fixed-point DSP and mixer designs | Candidate for review. No ARM926 performance comparison yet. |
| FFmpeg libswresample | Independent host reference for offline conversion and quality checks | Match rate, gain, filter delay and channel order before comparing. |

### Source locations

* Android mixer with ARM halfword arithmetic
  <https://android.googlesource.com/platform/frameworks/base/+/54b6cfa9a9e5b861a9930af873580d6dc20f773c/libs/audioflinger/AudioMixer.cpp>
* Android sinc resampler
  <https://android.googlesource.com/platform/frameworks/av/+/965d08b/services/audioflinger/AudioResamplerSinc.cpp>
* SpeexDSP resampler and quality table
  <https://github.com/xiph/speexdsp/blob/master/libspeexdsp/resample.c>
* Rockbox DSP source tree
  <https://github.com/Rockbox/rockbox/tree/master/lib/rbcodec/dsp>
* FFmpeg reference implementation
  <https://github.com/FFmpeg/FFmpeg/tree/master/libswresample>

Record exact revisions, build flags, licenses and attribution for any code
selected for inclusion. The comparison plan does not import third-party code.

## Processing paths

Choose the speaker rate before opening the shared ring. Serialize the first
open and never change the rate under a live client. The initial target is
native stereo MP3 when the speaker is idle and the route permits it. Retain
the working 48 kHz fallback if open fails before any samples are consumed.

| Situation | Work to perform |
| --- | --- |
| One 44.1 or 48 kHz stereo MP3 on a compatible idle route | Match the output rate, skip SRC and summation. |
| Two tracks at the active rate | Prefer validated A/B summation. Otherwise sum on ARM with headroom and clip once. |
| Music plus an incompatible alert or second track | Prefer verified DSP conversion on B. Otherwise convert the incoming stream in software. |
| Mono alert on ARM | Resample once before applying separate left and right gains. |
| Music plus MIDI | Use the DSP synthesizer when the current allocation permits it. Test MIDI first as well. |
| Music plus DTMF | Use the existing tone job where available. Preserve policy and completion events. |
| One stream at unity gain | Skip gain arithmetic when balance, ramp and effects permit it. |
| Muted stream | Skip its contribution. Preserve decoder state, phase, timing, position and completion. |

The [MDAIF mapping](baseport/drivers/s60mdaif/mdaif_api.h) expects 240 stereo
frames per block, two planar PCM32 channels, 1920 bytes total. The
[transport](baseport/drivers/isi/mdaif.cpp) shifts each sample right by
eight and clamps to PCM16. A direct path still needs the required packing
and scaling. Avoid extra intermediate copies. Do not apply gain or EQ
twice. PCM0 submits 320 stereo frames at a time, about 137.81 submissions/s
at 44.1 kHz and 150 at 48 kHz.

PCM1 is not an unrestricted second mixer. The [DSP rate fixture](baseport/siemens/dsp/test/rates.cpp)
exercises 22.05 kHz over 44.1 kHz and 48 kHz over 48 kHz. Check channel
availability, level, effects and ownership in [shared playback](baseport/siemens/dsp/test/shared.cpp).
MDAIF slots 1 and 3 are capture slots. A DSP script selector alone cannot
establish hardware support for arbitrary rate conversion or MP3 decoding.

### DevSound stereo overlay

The mixer opens separate MDAIF handles on ISC endpoints 62 and 63.
[Controls 4 and 3](baseport/drivers/s60mdaif/mdaif_api.h) reserve private
PCM0 and PCM1 rings respectively. The four F3 slots remain unchanged.
Resource 0xE9 is a Simba extension. It carries the same stream and
write layouts with logical slots 5 and 4. The mixer's vendor,
secure ID and capabilities apply to the map and requests. The ISC
session that starts the feed owns writes and stop. Detach or unmap
queues cleanup. Only the private directory advances for PCM1.

[DevSound](baseport/drivers/s60devsound/mixer.cpp) tries the second
feed once, before consuming the new stereo client's first packet.
Decide eligibility at admission, when a previous client must already
have presented frames at the 48 kHz sink. Recheck availability before
opening the feed. A late first packet cannot turn a simultaneous
start into a secondary stream.
A failed open leaves the packet on the software path. Once PCM1 has
consumed samples, a failure completes the affected client with an
error. PCM0 stays clocked with zero samples when only PCM1 remains.
Simultaneous starts without a presented frame share PCM0.

[OpenStereoOverlay](baseport/siemens/dsp/audio.cpp) uses the EL71
48 kHz Audio Script add path. It requires a running speaker.
Apply the EL71 speaker trim on this feed (10362 in Q15). Prime a
new overlay with two writes of input, allowing up to six refill
periods before starting with a short queue. Check both channels
against the shared path in the DevSession recording.
MDAIF checks the five active PCM0 gains. An active effect or tone
prevents admission. If PCM1 already owns the second input when EQ is
requested, the mixer filters that existing overlay on ARM using
the shared gains. MDAIF can also process the primary mix on ARM
if the running overlay prevents DSP installation.

On E71 v45, the two equal-level inputs measured about 110/102
at 750/1750 Hz on PCM0 and 11/11 at 1250/2250 Hz on PCM1.
PCM1 lacks the same speaker processing. Keep E71 on PCM0 until
the gain difference is understood. The WAV checker accounts for
the E71 PCM0 biquad response when comparing stereo balance and
uses board-specific signal thresholds. Both boards require zero
MDAIF silence blocks. The stereo test mux is only for capture.

### Five-client routing

The compatibility target is the [measured E50 case](#nokia-e50-native-playback-concurrency).
Count logical sources separately from DSP inputs. Keep admission in the
shared service. The equal-priority mono test admits five sources. It
does not prescribe the limit for voice, MIDI, stereo or another policy.

| Active sources | Initial implementation | With verified PCM1 transport |
|---|---|---|
| 0 | Drain the final submitted frames, then close | Release each feed and the shared clock last |
| 1 | Direct A when compatible, otherwise convert to A | Same |
| 2 | Mix into A | First on A, second on B if the pair qualifies |
| 3–5 | Mix into A | Keep B stable, mix remaining sources into A |
| Sixth equal-priority test source | Report asynchronous overflow | Same |

Choose the feed on admission. Keep an existing source on its feed until
it stops. If B is busy or unsupported, put the new source on A. Reuse an
empty B only after its old completions retire. If A loses its last source
while B plays, maintain the output clock and any required silent A feed.
Enable this split only after proving that case and combined gain, clipping
and EQ behavior. Where a shared effect requires the full sum, start on A
alone. A failed B reservation may fall back to A before consuming input
if policy allows it. Roll back the reservation first.

At each refill snapshot the active sources for that feed. Convert each
source to the feed rate, apply its gain and balance once, then add and
pack the block. Change membership at a block boundary. Track submitted
source-frame ranges per sink block and retire them against consumption.
Pause freezes the source cursor. Mute advances it. Starvation contributes
silence for that source only, without counting missing frames as played.
Complete EOS once the final contribution drains. Discard stale callbacks
after stop or seek. Never discard another client's queued frames.

## ARMv5TE fallback mixer

Target ARM926EJ-S in ARM state for DSP instructions. No NEON or hardware
floating point is required. Keep allocation, division for rate setup and
coefficient generation out of the rendering loop. Prepare buffers and
filter history at stream creation or configuration.

| Instruction | Use |
| --- | --- |
| `SMLABB`, `SMLATT` | Multiply signed low or high halfwords and add to a 32-bit accumulator. |
| `SMLAWB`, `SMLAWT` | Multiply signed 32-bit by signed 16-bit, take the shifted product and accumulate. |
| `SMULBB` | Multiply two signed low halfwords. |
| `QADD`, `QSUB` | Saturate 32-bit sums and differences. A separate PCM16 clamp is still needed. |
| `LDMIA`, `STMIA` | Load or store groups of aligned words when the layout allows it. |

For a little-endian packed stereo frame in r0 and packed signed gains in
r1, low halves carry left and high halves carry right. The arithmetic
part of one contribution to accumulators r4 and r5 is

```asm
smlabb r4, r0, r1, r4
smlatt r5, r0, r1, r5
```

These instructions do not saturate the accumulator. Start with signed
64-bit accumulation per channel in the scalar reference. For PCM16 and
linear Q14 gains from zero to unity (16384), five full-scale negative
samples sum to −2,684,354,560 before scaling. Even four positive unity
inputs leave little headroom. Round the sum to nearest with ties away
from zero, clamp once to PCM16 and pack for MDAIF. Keep boost and
filter overshoot in the range analysis when adding effects. Require
the same output from any optimized path for the same scalar inputs.

| PCM16 inputs at unity unless specified | Expected PCM16 per channel |
|---|---:|
| Five × 32767 | 32767 |
| Five × −32768 | −32768 |
| 32767, 32767, −32768, −32768, 7 | 5 |
| 1 or −1 at half gain | 1 or −1 |
| Two × 1 at half gain | 1 |

## Software resampler

Use a rational phase accumulator and preserve history across calls.
For output/input = L/M in lowest terms, each output advances the source
by M/L frames. A table can hold the next phase and whole input advance.
Account for advances greater than one on downsampling. Filter before
decimation to reject aliases. A nearest-sample converter can preserve
duration while folding high frequencies into the audible band.

| Input → output (Hz) | L/M | Candidate specialization |
| --- | ---: | --- |
| 44100 → 48000 | 160/147 | 160-phase FIR |
| 48000 → 44100 | 147/160 | 147-phase FIR with downsampling cutoff |
| 22050 → 44100 | 2/1 | Half-band interpolation |
| 24000 → 48000 | 2/1 | Same ratio, verify normalized cutoff |
| 16000 → 48000 | 3/1 | Three phases |
| 8000 → 48000 | 6/1 | Six phases |

The test mixer generates 16-tap Q14 Hann-windowed sinc tables at build
time for both stereo directions and 8 → 44.1 kHz mono (441/80).
The tables occupy 23936 bytes together. Each phase sums to 16384.
The generator bounds the sum of absolute coefficients below 65536 so
a signed 32-bit accumulator covers PCM16. Gain and summation use 64 bits.
The 48 → 44.1 kHz path needs up to 1045 input frames per 960-frame
output write. The mixer allocates each queue at configuration time.
Stereo PCM reserves two writes (2090 frames) plus a 1024-frame packet.
MP3 reserves six writes (6270 frames) plus the same packet. It starts
when the six writes are buffered or the final packet arrives. This
covers the initial burst of driver requests while the decoder refills.
The respective allocations are 12456 and 29176 bytes. The 8 kHz mono
queue uses 4096 bytes. Rendering advances a read offset. A new packet
compacts any remaining samples before the IPC read.
Conversion stays on PCM0 and retains per-source phase and history
after the first client stops. Measure stopband attenuation separately.

A direct 160-phase table with 32 signed 16-bit taps per phase occupies
10,240 bytes (10 KiB). The reverse table at equal length takes 9,408
bytes. Stereo shares coefficients but needs separate channel history.
These are candidate ROM costs, not the memory footprint of SpeexDSP.
At 48 kHz stereo, 32 taps per output sample require 3.072 million
multiply-accumulates/s before addressing, phase and mixing costs.

| SpeexDSP quality | Base filter length |
| --- | ---: |
| Q0 | 8 |
| Q1 | 16 |
| Q2 | 32 |
| Q3 | 48 |
| Q4 | 64 |

Start with Q1, Q2 and Q3. The base length can change with conversion
ratio and implementation. Fixed-point processing can still involve
floating-point table generation at initialization. Compare precomputed
coefficients against the library path. Count filter delay in position,
drain and seek handling. Reset history on discontinuities, never at
ordinary buffer boundaries.

## Benchmark after DSP characterization

1. Build a focused ARM926 fixture using the existing Simba build tree.
   Start with EL71 in QEMU LLE at a verified 104 MHz, then repeat the chosen
   implementation on E71. Run scalar, AudioFlinger-derived, SpeexDSP and
   specialized variants with identical input, compiler settings and output
   formats. Report guest timing and CPU load for the emulated boards.
2. Time steady-state blocks independently from setup. Warm caches, alternate
   implementations for at least five runs, and record median, range, worst
   block, underruns, code size, coefficient ROM, stack and heap per stream.
   Keep file I/O, logging and fixture generation outside the timed interval.
   A 240-frame block spans 5.442 ms at 44.1 kHz or 5 ms at 48 kHz. This
   budget also serves decoding, transport and the rest of the phone.
3. Exercise one source, two equal-rate tracks, an 8/48 kHz mono alert,
   mixed 44.1/48 kHz stereo in both orders, and MIDI before and after music.
   Include unity gain, mute, ramps, clipping, cancellation and end-of-stream.
4. Check exact mixer results with hand-computed fixtures. For SRC use an
   impulse, DC, stereo tones, sweeps, near-Nyquist tones and a 48 → 44.1 kHz
   input above 22.05 kHz. Measure ripple, alias energy, noise, latency and
   frame count against independent offline references. Verify identical
   results for contiguous and irregularly split buffers after the same
   startup and drain treatment.
5. Run the stock player with the same MP3, volume, speaker script, EQ,
   display and clock as the Nokia comparisons. Record guest or device CPU
   busy time, audible markers, stereo separation, pitch, drain and dropouts.
   Keep a faster variant only if it preserves agreed quality and playback
   behavior. Report the single-stream and overlay cases separately.
