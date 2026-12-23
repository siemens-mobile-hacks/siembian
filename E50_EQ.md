# E50 RM-170 media equalizer

Two simultaneous DevSound playback sessions share one audible five-band
effect. Each session has a client proxy with editable local fields.
Reading that proxy after a rejected Apply can return settings that never
reached the output.

## Reproduction

Use an EL71 bootstrap, the configured SIMBA_BASE_FULLFLASH and SIMBA_DONOR
pointing to the RM-170 v.07 donor. Run one command at a time and inspect
build/audio/boot.log and build/audio/test.wav before the next build.

```sh
BOARD=siemens-el71 tools/build-hybrid.sh --rm170-eq-test donor
BOARD=siemens-el71 tools/build-hybrid.sh --rm170-eq-test simba
```

The donor run uses stock MMFDevSoundServer.dll, AudioServer.dll and
DevSoundEffectCI.dll with the Siemens lower audio stack in QEMU LLE.
The native playback override is off. The reference donor core.rom SHA-256
is 4a4cfdac24be0b37690abda770b938242ff1ac56b858046eac9c89dd2837113b.
The Simba run uses the same clients against the replacement server.

eqscope.exe opens two CMMFDevSound instances in one process with default
priorities, A then B. Both feed 48 kHz stereo PCM16 at maximum volume.
A carries 880 and 1880 Hz, B carries 940 and 1940 Hz. Both play throughout
each trial, including release of A's EQ in the first trial. The left
and right tones are distinguishable in the mono speaker capture.

## ROM evidence

See the [IPC layout](DEVSOUND.md#e50-equalizer-protocol). Addresses below are Thumb addresses
with bit zero cleared.

- AudioEqualizerEffect.dll ordinal 5 at F8F01E92 changes a local band
  and marks it dirty. Ordinal 25 at F8F01E00 reads that local level.
- EffectBase.dll ordinals 3 and 4 at F8F019EA and F8F019E0 change the
  local enabled flag before invoking Apply. Ordinal 11 at F8F019FC
  reads update rights.
- DevSoundEffectCI.dll vtable F8221CC8 points to Apply at F821FDA4.
  F821FDB4..F821FDC4 checks update rights and can leave with
  KErrAccessDenied before serialization at F821FD0E and IPC 52 via
  F8221674. A denial here does not establish server-side validation
  of arbitrary raw IPC.
- AudioServer.dll F83B83E2..F83B844E reads the band count and levels
  and constructs EAP parameters. F83B8020 calls LibEapControlUp.dll
  ordinal 13 through F83BAE68. The EAP_EffectManagerGlobal and
  EAP_LogicalEffectGraphicEq names alone do not establish sharing.

## Public bands at 48 kHz

Ordinal 4 returned −1200 to +1200 mB. Ordinal 21 returned five bands.
Ordinals 22, 26 and 23 read offsets 12, 8 and 16 of each band.

| Band | Center Hz | Width Hz | Upper crossover Hz |
| --- | ---: | ---: | ---: |
| 1 | 100 | 220 | 220 |
| 2 | 450 | 410 | 630 |
| 3 | 1100 | 1070 | 1700 |
| 4 | 2500 | 3000 | 4700 |
| 5 | 8000 | 19300 | 24000 |

These are advertised values. They do not determine the physical filter
coefficients. The Siemens hybrid uses the original 60 Hz bank for F3/51
and a dedicated 100 Hz bank for Simba media.

## First trial

| Phase | Request | Result after callbacks |
| --- | --- | --- |
| 0 | Both open | Both report rights, disabled and zero level |
| 1 | A enables band 3 at +600 mB | Both see enabled and +600, only A has rights |
| 2 | B requests −600 mB | −21, B reads its draft −600, A still reads +600 |
| 3 | A disables | Both see disabled, B still lacks rights |
| 4 | B retries | −21, B now reads enabled locally |
| 5 | Destroy only A's EQ | B regains rights |
| 6 | B applies −600 mB | Success, both tones attenuated |
| 7 | B disables | Both tones recover |

A temporary trace after TMdaifEqualizer::Configure decoded the five
big-endian float gains at F3/51 offsets 300 + 24 × band (zero-based)
into Q12. Disabled playback gave [4096, 4096, 4338, 4096, 4338].
A's +600 gave [4096, 4096, 4096, 4096, 4338]. B's denied requests
sent no new gain vector. B's accepted −600 gave
[4096, 4096, 2174, 4096, 4338]. Disable restored the initial vector.
The positive request did not produce a 6 dB boost on this route.
The cause of that mapping remains open.

In a two-trial run the 0.5 s windows starting at 1, 13 and 14 s gave
880/940 Hz amplitudes 2115/2111, 1067/1068 and 2115/2111. When B
applied first in the second trial, the same pair fell from 2115/2111
to 1067/1067. The 1880/1940 Hz components remained above 85% of
baseline. These are steady-state measurements. MDAIF reported silence
blocks during the run, so they cannot establish gapless transitions.

## What determines write access?

A and B both reported update rights before the first Apply. Each trial
kept device creation and initialization in A, B order. The first Apply
succeeded in all four cases. After notification the first EQ interface
held update rights, even when B applied first on the second interface.

| First EQ opened | First PlayInit | First Apply | Rights after notification | Other client's Apply |
| --- | --- | --- | --- | --- |
| A | A | A | A | B denied |
| A | A | B | A | A accepted |
| B | A | B | B | A denied |
| A | B | B | A | A accepted |

The four-trial capture had median relative amplitudes of 0.504, 0.505,
0.879 and 0.888 at 880, 940, 1880 and 1940 Hz during the cuts.
The checker uses 200 ms Fourier windows and requires simultaneous
attenuation with the two upper tones still present.

## Replacement server before shared EQ

The earlier Simba variant failed the donor contract. It reported 60, 230, 910,
3600 and 14000 Hz. After A enabled +600 mB, B still reported disabled,
zero level and write access. Its −600 request succeeded immediately.
The 880/940 Hz pair measured 1993/1997 at 1 s and 3987/1006 at 5 s
in 0.5 s windows. The simultaneous boost and cut confirmed independent
processing. CDevSoundSession::EqualizerL supplied unconditional rights
and per-session levels. The mixed path filtered each source separately.

## Shared implementation

All four EL71 Simba trials passed using the stock E50 client and the
replacement server. The first open EQ interface held update rights
after notification. Disable retained the reservation and releasing A
restored B's rights. Each trial installed the PCM0 DSP EQ while both
clients played. The original playback stack still uses the legacy bank
through F3/51, so its waveform is a separate reference. A repeat
with the dual-bank DSP module passed all four donor trials with
relative amplitudes 0.505, 0.507, 0.878 and 0.888.

The replacement uses the advertised centers and a Q=1 parallel filter
bank. At 48 kHz, the expected relative amplitudes for a −600 mB cut
at 1100 Hz are 0.615 and 0.565 at 880 and 940 Hz. The captured values
were 0.617 and 0.568. At 1880 and 1940 Hz the amplitudes were 0.819
and 0.833. The ARM fallback passed isolated half-gain and channel
isolation checks at all five centers at 44.1 and 48 kHz. See
[the DSP implementation](DSP_EQ.md) for bank selection.

## Stock Music Player presets

Run `tools/build-hybrid.sh --rm170-native-test simba`. The guest opens
a 44.1 kHz MP3 containing the five center tones. Before Play it calls
AudioEqualizerUtility ordinal 16 on the player, as used in the RM-170
playback UI. Ordinal 4 selects each of the six presets for 800 ms.
A seventh index must return KErrArgument on the clean test image.
The factory needs ReadUserData to read repository 10203833.

| Preset | 100 Hz | 450 Hz | 1100 Hz | 2500 Hz | 8000 Hz |
| --- | ---: | ---: | ---: | ---: | ---: |
| Acoustic | 2 | 2 | 1 | 0 | -3 |
| Bass Booster | 9 | -3 | 0 | 0 | 0 |
| Hip Hop | 6 | 1 | -1 | 6 | 3 |
| Pop | 5 | 2 | 0 | 2 | 5 |
| R&B | 4 | -2 | 0 | 2 | 4 |
| Rock | 3 | 0 | 5 | 3 | 1 |

Values are dB from ROFx keys 0x32 through 0x3c. The host compares
each measured change from bypass against the complex sum of the
five parallel Q=1 responses at that frequency. The peak-to-peak
error per preset removes common speaker gain. The upper bound
is 1.2 dB. Worst observed errors were 0.30 dB on EL71 and 0.95 dB
on E71. Replacing the processed signal with the bypass recording
failed Acoustic by 5.21 dB. The DSP ran on PCM0 at 44.1 kHz and
both routes closed after 329 writes with no silence blocks.

## Which effects does the E50 player use?

The RM-170 v07.36 player uses the equalizer for Bass Booster. No
direct use of BassBoostEffect, StereoWideningEffect, StereoWideningUtility,
EnvironmentalReverbEffect, EnvironmentalReverbUtility or LoudnessEffect
was found in the player. Keep these separate from the [DevSound interface
availability test](DEVSOUND.md#e50-custom-interface-dispatch).

* In core.rom, MusicPlayerEngine.dll calls AudioEqualizerUtility ordinal
  19 at 0xf94bb188, ordinal 4 at 0xf94bb1a2 and ordinal 16 at 0xf94bb1ce.
  The import veneers are 0xf94c0138, 0xf94c0140 and 0xf94c0130.
* In rofs.img, elf2e32 --dump=i on the decompressed E32 images shows
  MusicPlayer.exe importing MPlayerPlaybackUi and MusicPlayerEngine.
  MPlayerPlaybackUi.dll imports AudioEqualizerUtility 16 and 19 and
  Equalizer 1, 2 and 3. Equalizer.dll imports AudioEqualizerUtility
  3 through 9, 19, 21 and 22 and AudioEqualizerEffect 4, 5, 21 and 25.
* The four other effect UIDs and DLL name stems were absent from the
  checked player code and read-only data. This does not exclude indirect
  requests from external plug-ins. The earlier E71 run below used the
  preset before Simba implemented the dedicated Bass Boost interface.

## Siemens v45 Audio Script

Ghidra shows empty AudioPath_Set3dAudio and AudioPath_SetEqualizer
functions at 0xa0513170 and 0xa0513172 on EL71, 0xa050cf28 and
0xa050cf2a on E71. The OBS setters expose parameters even when the
audio path does not implement the control.

Decompile both stock scripts with audioscript-tool and traverse calls
from open, close, volume, add and remove. EL71 has no 3DAudio switch.
E71 has switches at word offsets 0x11d9 and 0x1228, both unreachable
from those five entries. The containing paths at 0x11ac and 0x11f1
have no incoming calls. In contrast the Equalizer switches at 0x2f95
and 0x2a8e are reachable on EL71 and E71 respectively.

To inspect the dormant E71 path, run the interpreter directly at
the internal node. This does not run DSP instructions.

```sh
node ../js/audioscript-tool/packages/audioscript-tool/dist/cli.js run \
    -i baseport/siemens/dsp/e71-audio.bin -e 0x11ac \
    -s Action=PlayWired -s Format=PCM0 -s WiredAcc=8 -s MMiOpt=2 \
    -s Volume=8 -s SMVoice=8 -s SampleChn=1 -s 3DAudio=1
```

Stereo at 44.1 or 48 kHz selects JTab bank 1, rate job 5B and job
53 with preset 1. Bypass and 3DSet1 use flags 0 and 1 on setup, 2
and 3 on update. Sets 2 through 4 exit with errors. See the [DSP
analysis](DSP_EQ.md) for the preset table. No active stock control for the
three separate E50 effects was identified.

### 3DSet1 measured on E71

Run `BOARD=siemens-e71 tools/test-audio.sh spatial` with
`SIMBA_BASE_FULLFLASH` set to the E71 v45 fullflash. This test runs
the original 0801/e101 DSP code in QEMU LLE. The [guest](baseport/siemens/dsp/test/spatial.cpp)
opens wired stereo PCM0 and replaces group 3 for the test. Its Audio
Script reproduces the dormant stereo setup at 0x11ac with bank 1,
jobs 5B, 02, 53, 02 and the PCM output job 06. Only the last parameter
of job 53 changes between the two runs at each rate. Both use preset 1
and player 0. No custom DSP module is loaded. Capture taps PMIC stereo
directly. The normal wired filter chain and hotplug are outside this test.

Each input received a separate impulse of 24576 followed by deterministic
broadband noise on the left, right, both in phase and both in antiphase.
The [checker](tools/check-audio.py) groups output samples above four
PCM units, separating reflections by gaps over 40 input frames.
Times below are relative to the first response, not end-to-end latency.
The 48 kHz WAV includes output resampling in the 44.1 kHz trials.

| Source rate | Input | Response starts in ms | Last group peak L / R |
|---|---|---|---|
| 48000 | L | 0, 4.73, 8.31, 29.60 | 104 / 319 |
| 48000 | R | 0, 7.06, 9.94, 26.13 | 342 / 109 |
| 44100 | L | 0, 5.15, 9.04, 32.23 | 94 / 311 |
| 44100 | R | 0, 7.69, 10.83, 28.46 | 339 / 105 |

Bypass delivered one isolated impulse with no opposite-channel output.
3DSet1 produced a direct response and three asymmetric filtered reflections.
The last was strongest on the opposite side. No tail above the threshold
remained after 34 ms. The two sets of delays match the preset 1 table
at word offset 0xe40b in bsp/rom/dsp/0801-data-rom.bin (D:C3E7 + 36
on page 2). The fields are 0, 228, 404, 1428 and 0, 339, 483, 1261.
The observed starts agree within eight input samples at both rates.

| Source rate | Input correlation | Bypass L/R correlation | 3DSet1 L/R correlation |
|---|---|---|---|
| 48000 | +1 | +1 | +0.022 |
| 48000 | −1 | −1 | −0.047 |
| 44100 | +1 | +1 | +0.010 |
| 44100 | −1 | −1 | −0.073 |

At 48 kHz, left-only noise measured RMS 298.6 / 0 in bypass and
185.0 / 146.5 enabled. Right-only measured 0 / 298.6 and 151.0 / 189.0.
Thus this preset creates a stereo image even from duplicated mono.
A side gain alone would leave identical input channels identical.
These measurements establish a short spatial effect. They do not
establish parity with the E50 widening controls or its environmental
reverb.

### Simba wired playback

The DevSound Stereo Widening interface selects bypass or preset 1.
The primary media write carries the choice alongside its five EQ
gains. ISI applies it only on stereo headsets at a processed PCM
boundary. The wired EQ keeps using its existing software path ahead
of the DSP. The loudspeaker DSP EQ uses a separate route.

Enabling replaces PCM0 group 3 with the stereo preset and output job.
Disabling clears that group and replays only the group 3 jobs of the
board's wired open script. The isolated test uses a flat bypass reference,
whereas the wired regression checks restoration of the headset filters.
The signed update with flags 2 then 3 did not restore the reflections in
the impulse test, so the driver rebuilds the group on changes only.
The same Audio Script fragment works on the shared 0801/e101 DSP even
on EL71, whose own script lacks the dormant branch.

## Music Player on E71

On a fresh E71 production image, place a stereo MP3 in
`C:\Data\Sounds\Digital` with the same five center tones as the
preset test. Select Media, Music player, Play, Options, Equaliser.
The dialog showed Default and the six presets. Activate Bass booster,
then Rock. Pause and resume after leaving the dialog.

The median right and left frequency balance depends on the speaker
path. The following amplitudes use 100 ms windows on the first WAV
channel, with the player at the default volume.

| Profile | 100 Hz | 450 Hz | 1100 Hz | 2500 Hz | 8000 Hz |
| --- | ---: | ---: | ---: | ---: | ---: |
| Default | 10 | 135 | 198 | 139 | 182 |
| Bass booster | 24 | 121 | 190 | 138 | 181 |
| Rock | 12 | 163 | 372 | 227 | 216 |
| Rock after resume | 12 | 163 | 372 | 227 | 216 |

Both segments installed the PCM0 DSP equalizer at 44100 Hz.
MDAIF closed after 2854 and 679 writes without silence blocks.

## Limits

- The evidence covers default-priority clients in one process on the
  hybrid speaker route. Different priorities, processes, sample rates,
  headset policy and the analog frequency response
  of physical RM-170 hardware remain unverified.
