# Five-band EQ on DSP 0801

## Playback implementation

[The TEAKlite module](baseport/siemens/dsp/modules/equalizer.teak.asm)
implements the same five parallel state-variable filters as
[the ARM reference](baseport/drivers/isi/equalizer.cpp). Each band has
a signed Q12 gain relative to unity. Each bank has Q14 coefficient sets for
44.1 and 48 kHz. The single stereo job consumes both channels of a
frame and sums corrections before final saturation. It has no extra
sample of delay. Zero gain differences clear the corresponding histories.
The rounded band-pass result can be 17 bits. Its signed high 16 bits
times the gain are doubled by PS and the low bit contributes one gain.
TSTB copies that bit into Z, so NEQ skips the addition.

The private driver loads the module at P:1B00 for mask 0801, subsystem
E101 on the EL71 and E71 speaker route. Job 4B uses D:ED80..ED89 for
band-pass history, D:5C25..5C2E for low-pass history and D:5BFC..5C01
for gains and enable. The driver checks jobs 0F, 10 and 51 before
installation and rejects conflicting jobs while the module owns PCM0.
The binary and dynamic registration are separate. Closing PCM0 releases
the vector. A new stream revalidates the image and the vector.

Pmb8876Dsp::SetPlaybackEqualizer takes five absolute Q12 levels.
Ordinal 36 retains the original 60 Hz bank. Ordinal 37 adds the
bank selector for the 100 Hz media bank. A bank is fixed for the
lifetime of the installed PCM0 job. The install word selects the
sample rate in bit 0 (0 for 48 kHz, 1 for 44.1 kHz) and the bank
in bit 1. Audio Script installs 60CB and 6182 before replaying
the factory group 3 jobs at slot 2 onward. The second slot keeps
channel pairs aligned. Absolute updates enter the handler at +3
after the DSP finishes the previous block. Flat gains clear state
and return immediately from the per-block routine. An incompatible
route, occupied vector or program range selects software. Transfer
errors propagate to the stream.

For the 100, 450, 1100, 2500 and 8000 Hz bank, use g = tan(π f / Fs)
and round 16384 × (1, g, g²) / (1 + g + g²) for each section.
The width and crossover metadata are from the E50 API. The Q=1
response is a design choice. The original F3/51 path keeps its
existing coefficients.

The private E9 primary write carries one profile per 960 stereo
frames. Payload byte 13 marks the first packet of the output stream.
Bytes 14..23 are the five big-endian gains. The ring stores settings
alongside each packet so all three 320-frame jobs see the correct
profile. The mixer samples settings at render time after resampling
and summation. Packets already submitted keep their old profile.
MIDI on PCM0 or an MDAIF tone mixed on ARM selects the ARM fallback.
See [DevSound](DEVSOUND.md#e50-equalizer-protocol) for the control
lifetime and secondary route. When a tone moves active PCM0 filtering to ARM,
MDAIF reads the completed DSP block's pass and low states. It restores
both banks before submitting the first block back to DSP. Flat profiles
and new streams discard history. No physical headset route was validated.

Refresh the platform header and rebuild dsp.mmp in the main build to
publish the new import library before linking standalone ISI targets.
Use tools/test-audio.sh equalizer for the isolated stereo sweep,
tools/test-audio.sh tails for live profiles and ARM controls and
tools/build-hybrid.sh --rm170-session-test for the E50 DevSound client.
The legacy split and stock cascade experiments below document earlier
decisions. They are separate from the playback path.

### End-to-end results

The dual-bank module contains 876 program words and uses 26 data words.
In the original 60 Hz bank sweep at 48 kHz on both boards the maximum reported
absolute gain error was 0.001 dB across eight tones on each side.
The left impulse decayed with no detectable right leakage. On EL71
and E71 v45 in QEMU LLE, the first 12720 captured right-channel samples
of the 48 kHz full-scale test matched ARM exactly, including the peak.
At 44.1 kHz the converter phase varies between opens. The profile
4, 0.125, 1, 4, 0.125 matched ARM within 0.1 dB in four 40 ms windows
at 1837.5 Hz. Keep the E71 comparison before the sequence of rate
changes because its factory gain depends on earlier playback.

EL71 RM-170 DevSound logged PCM0 EQ installation at both rates.
The original 910 Hz tone verified a live +6 dB change and release. Tests also
covered balance, simultaneous clients and the separate PCM1 overlay.

## What the stock firmware provides

All DSP addresses and JTab ids below are hex word addresses and ids.
Command numbers are decimal. The reference pair is PMB8876 Mask ROM
0801 program page 1 and the Simba pmb8876-0801.bin User ROM, SHA-256
e8c1e3dd24bc5814349e15d35405751c5e9f6bfe6b5ae7b935859e7fcb50dc7b.
See bsp/rom/dsp/0801.txt and el71/0801/firmware.txt in pmb887x-emu.

* 59/5A implement three scaled sections with common coefficients and
  independent stereo state. Their 16-bit feedback permits persistent
  DC offsets on the lowest band. Adding two ordinary sections gives
  +5.403 dB error at 30 Hz on the first profile.
* 51 at P:CB51 installs P:CB6C. Its two sections use P:CB82 with
  two 32-bit state values each. Input, interstage and output are
  16-bit. The stereo runner at P:D9F8 halves the count and requests
  stride two. P:CB7D advances by one. On a left-only stimulus the
  right channel leaks for the first 160 of each 320 frames. A second
  51 would also share coefficients and history.
* 53 at P:0E14 selects a preset, player and flags. P:0E60..0E6E
  copies 36 words from D:C3E7 + 36 times the preset for indices 0..2
  on data page 2. P:0E83 calls page 0 P:D7A9 and P:0E94 can call
  P:D7BC. The script interface exposes no five independent gains.
* 05 decimates in place. 29 and 06 share the PCM0 rate code at
  D:7DDB. A separate dry path with a matched delay would be required
  to retain the treble. No such split was established here.

## Historical stereo cascade prototype

The space between the last contiguous User ROM record and the command
vectors is P:1A59..1FBF. P:002D..0039 fills that range at startup.
P:007C and P:009B initialize and customize the job table. Boot-time
PLOAD alone would lose the module.

The original isolated test checked mask 0801 and read the
40 words at P:1A60..1A87. It requires zeros, loads the routine through
WRITE_PROG (34), and compares READ_PROG (35) with every word. It uses
shared offset 0200 exclusively during this phase. WRITE_DSP (32)
temporarily registers job 4B at D:51E8 only when it points at the
empty routine P:DAFB. The driver stages the vector in shared offset 0200
under the DSP command lock. Readback checks both registration and restoration after
closing playback. The module remains in volatile P RAM until reset.
This is a runtime change to the DSP dispatch table. The on-disk ROM
images and emulator are unchanged. The loader is specific to this
test image and is not a public upload interface.

The EQ itself is selected and configured by Audio Script. In group 3
the stereo script expands to 60CB, 6182, 62D9, 63DA, 6486. Job 02
keeps the following left/right pair aligned. The 4B initializer clears
right history at D:5BFC..5C03 and enters P:CB54 for the stock ten-word
coefficient layout and left reset. Its per-frame loop calls P:CB82
twice per side, switching state and reloading the same coefficients.
Reserve D:5C25..5C2C, D:5C2D..5C2F and D:ED80..ED89 for job 51.
The right history uses the states of jobs 0F and 10. Neither those
jobs nor another 51 may run concurrently. The final three sections
use 59/5A. The first Q13 scale is 20704, combining the three scales
of the original fit. The no-scale bass stages run first.

## Building DSP modules

The Simba MMP builder assembles sources ending in `.teak.asm` before
compiling C++. Only targets that list those sources need Teakra.
The [wide EQ](baseport/siemens/dsp/modules/wide_eq.teak.asm) is a
complete example. Its first 40 words match the original diagnostic
byte for byte. The little-endian payload SHA-256 is
`b80545037c9e21d437e2988a72314f4c9e5c253b5036be7992a6c5928f6e6bd9`.

In a driver MMP next to [equalizer.mmp](baseport/siemens/dsp/test/equalizer.mmp),
include the DSP driver source once and add the following declarations.

```text
macro DSP_JTAB_MODULES
userinclude ../../../pmb8876/specific
sourcepath ../modules
source equalizer.teak.asm
```

[teak_module.py](tools/teak_module.py) preprocesses assembly through
`arm-none-eabi-gcc -E -x assembler-with-cpp` and passes it to
`teak-assembler --entry 0`. The branch record is a container terminator.
The first word of the first program segment is the JTab initializer.
The builder merges adjacent PLOAD records, rejects data segments, gaps,
overlaps and duplicate image names, and puts the binary and generated
`.teak.inc` under the target object directory. Keep only the assembly
in source control. Include each generated file in its own namespace
as in [audio.cpp](baseport/siemens/dsp/audio.cpp).

The driver-private [TDspJTabModule](baseport/pmb8876/specific/dsp_module.h)
pairs the image with a job id. The linked DSP driver serializes the
program and vector transfers with other DSP commands. On 0801 the
allowed P window is 1A59..1FBF with at most 1024 words per module.
Install with `SetInstalled(ETrue)` before opening audio. Stop and close
all chains using the handler before `SetInstalled(EFalse)`. Removing a
vector does not erase the program. An exact resident image can be
registered again. Conflicting program contents or an occupied job
return KErrInUse. After DSP restart install again before use.
The command lock does not stop running DSP jobs. The caller must own
the route and reserve the data RAM, scratch words and jobs for its
lifetime. No module loader is exported to applications.

Run `python3 tools/test-teak-module.py` for container and overlap checks.
The `equalizer` test also checks duplicate registration, removal,
rejection of a shifted image, reinstallation and actual stereo output.
The `jtab` target excludes both assembly and loader.

## Reproduction and limits

Run `python3 tools/fit-eq.py` and `tools/test-audio.sh equalizer`
on each matching v45 fullflash. The [capture checker](tools/check-audio.py)
uses the bypass start, the software reference and opposite tone orders.
The 48 kHz isolated test includes the original 16-bit cascade at 7800 ms,
the 51 stereo negative control at 9600 ms, mono bass at 9900 ms, mono
profile at 10500 ms and stereo module at 12300 ms. A 100 ms silent tail
keeps the final measurement away from close.

| QEMU LLE board | Max mono error | Max stereo left | Max stereo right |
|---|---:|---:|---:|
| EL71 v45 | 0.069 dB | 0.069 dB | 0.070 dB |
| E71 v45 | 0.068 dB | 0.068 dB | 0.070 dB |

These are fundamental amplitude errors against software for gains
1.5, 0.75, 1.5, 0.75, 1.5 at amplitude 4096 and 30, 60, 180, 240,
880, 3500, 10000 and 16000 Hz. A left impulse of 12000 also checks
decay and right silence. The capture is at the stereo diagnostic tap.
The table above records the original cascade. The current stereo sweep uses the parallel module. The later PCM1 and rate-change checks run after unregistering the module.

## Integration checklist

- [x] Apply arbitrary Q12 gains using parallel filters on DSP.
- [x] Keep each channel's history separate at both playback rates.
- [x] Reserve the job and RAM, check the firmware and release on close.
- [x] Insert the handler before factory processing, synchronize updates
  with finished PCM blocks and bypass on flat settings.
- [x] Bind gains to queued packets and keep individual software effects
  for incompatible sources.
- [x] Transfer histories across changes between software and DSP.
  On EL71 and E71 v45, `tools/test-audio.sh history` seeded both banks
  with the ARM response to an asymmetric stereo impulse at 44.1 and
  48 kHz. Each trial matched all 20 state words immediately after the
  transfer and again after processing 320 stereo frames on the DSP.
- [ ] Validate physical headset routing and hardware execution margins.

## Precision study

Run `python3 tools/check-eq-precision.py` with NumPy. This host experiment
isolates history rounding in the original 48 kHz, gain-2 bass fixture.
It keeps the 8224 Q13 input scale, the Q15 coefficient words and the
rounded input fixed. The reference evaluates the recurrence in float64
and rounds only the visible output. The integer models accumulate without
overflow. The stock mode reproduces the three known DSP peaks from
`tools/check-audio.py`. The other modes are simulations, not DSP captures.

| Feedback bits | Residual order | 30 Hz peak error at 4096 | At 32 | Noise RMS error in PCM units | Impulse tail peak |
|---:|---:|---:|---:|---:|---:|
| 16 | 0 | +6.144 dB | -2.961 dB | 319.550 | 8065 |
| 20 | 0 | +0.199 dB | -2.961 dB | 18.540 | 504 |
| 24 | 0 | +0.000 dB | +2.923 dB | 1.259 | 32 |
| 28 | 0 | +0.000 dB | +0.000 dB | 0.257 | 2 |
| 32 | 0 | +0.000 dB | +0.000 dB | 0.061 | 0 |
| 16 | 1 | +0.003 dB | -2.961 dB | 2.511 | 0 |
| 16 | 2 | +0.000 dB | +0.000 dB | 0.146 | 0 |

Peak error uses half the peak-to-peak excursion in the same 40..90 ms
window of each 100 ms tone as the original test. A displayed zero is
rounded to three decimals. The noise test uses one second of uniform
integer input from -2048 to 2048. The impulse is 12000 followed by
silence. Tail peak covers the last 50 ms of 250 ms. The earlier +6.154 dB
measurement compared against the ARM EQ, which has different arithmetic.

Order 1 adds the previous quantization remainder before rounding.
Order 2 adds twice the previous remainder minus its predecessor.
Each remainder is the corrected accumulator minus the rounded output
times 32768. This shapes error away from DC. Two additional signed
words per section and channel are needed in this direct form. The
ordinary 59/5A path stores only input and rounded output history.
A later JTab slot cannot retrieve the discarded low bits from that
interface. The test does not establish a stock stereo solution.
Overload, other bands and audible distortion require separate tests.

### Implementations compared

- Android 5.1.1 LVM uses 32-bit processing with coefficient precision
  selected by center frequency and Q. The higher precision path applies
  below approximately Fs/110 and extends to Fs/85 for Q above 3.
  Both lowest Simba bands qualify at 44.1 and 48 kHz.
  [Control](https://android.googlesource.com/platform/frameworks/av/+/android-5.1.1_r1/media/libeffects/lvm/lib/Eq/src/LVEQNB_Control.c)
  and [processing](https://android.googlesource.com/platform/frameworks/av/+/android-5.1.1_r1/media/libeffects/lvm/lib/Eq/src/LVEQNB_Process.c).
- [Rockbox generic C filter](https://github.com/Rockbox/rockbox/blob/master/lib/rbcodec/dsp/dsp_filter.c)
  carries discarded low bits per channel into the next accumulation.
  Its actual word sizes differ from the 16-bit simulations above.
- [FFmpeg 7.1](https://www.ffmpeg.org/doxygen/7.1/af__biquads_8c_source.html)
  instantiates the S16 biquad with floating-point internal arithmetic.
- [Arm CMSIS-DSP](https://arm-software.github.io/CMSIS-DSP/latest/group__BiquadCascadeDF1__32x64.html)
  offers Q31 coefficients and Q63 state for poles close to the unit circle.
- [Rane Note 157](https://www.ranecommercial.com/legacy/note157.html)
  discusses error feedback and selectively increasing feedback precision.

Retain the tested ROM routine for bass. On this 16-bit DSP, storing
28 bits still takes two words. An alternative must show a benefit
against the existing two-word state and preserve the stereo contract.

## Stock stereo JTab study

Run `python3 tools/jtab_eq.py` for the host screen and
`tools/test-audio.sh jtab` for the stock-only LLE regression.
The latter uses the Audio Script interpreter for every phase and
skips both module loading and vector registration. It tests the
first profile at 48 kHz on a stereo diagnostic tap. Each sweep has
one left impulse followed by eight tones and a zero right input.

P:0EEF and P:0EF5 set the masks at D:7F60 and D:7F61. Jobs 64 and
65 share D:7F5E..7F5F initialized to 1F12 3BB5. P:0F02..0F17 takes
the high word plus the signed low word times twice 78B7. Bit 7 of the
new low word controls the sign. Both jobs run before 59/5A, advancing
the generator first for 320 left samples and then for 320 right
samples. They cannot feed back the rounding residue of a later filter.
The checker compares all 43200 frames per trial with the integer
model within three capture units, including the nominally silent side.

### Host search

The reference here uses the same quantized coefficients with continuous
arithmetic. Each candidate is ranked by its largest absolute gain error
over the eight tones. Reject out-of-range scaled inputs or stage outputs.
The first 12000-unit impulse also tests internal headroom.

| Search at input 4096 | Cases | Overflow | Best maximum error |
|---|---:|---:|---:|
| Permute the three scaled denominators and numerator pairs | 36 | 21 | 1.117 dB |
| Add first-order bass boost before and reciprocal cut after the chain | 43 | 13 | 1.561 dB |
| Vary first-section damping, zero pair and scale around the fit | 147 | 0 | 2.860 dB |

Of 128 low-seven-bit masks, nine met 0.1 dB for one generator start.
None held that tolerance for eight consecutive trials. Decimal mask
101 scored 0.047..0.452 dB at 4096 and 2.330..9.209 dB at 256.
Its right RMS was 277..326 before route gain at the higher level.
The extra sections are a numerical experiment only. No simultaneous
factory slot allocation is assumed.

### QEMU LLE measurements

Here the reference is the actual ARM comparison waveform. The script
retains generator state across masks. The quiet test scales input
and impulse by 1/16 and compares against the nominally scaled reference.
Both analysis windows start relative to the bypass impulse.
RMS is in captured PCM16 units over the entire right channel of a trial.

| Mask (decimal) | Input | EL71 30 Hz error | E71 30 Hz error | EL71 RMS | E71 RMS |
|---:|---:|---:|---:|---:|---:|
| 0 | 4096 | +5.388 dB | +5.387 dB | 0 | 0 |
| 7 | 4096 | +0.967 dB | +0.967 dB | 120.19 | 50.69 |
| 31 | 4096 | +0.217 dB | +0.217 dB | 113.42 | 47.83 |
| 63 | 4096 | +0.492 dB | +0.492 dB | 136.06 | 57.38 |
| 63 | 256 | +1.951 dB | +1.951 dB | 130.44 | 55.01 |

The parallel implementation avoids the stock cascade. Input dither adds
substantial output noise.
This finite search does not rule out every possible stock pipeline.
