# Simba audio review

Scope at planning time covers 129 paths relative to local origin/main at `87a1f64`.
It includes `c7d3757` and `0677ff8`, 40 modified files since HEAD and 78 untracked files.
The manifest excludes this checklist. Each path has one primary stage. Expand each
file list for links. Shared code also needs a second reading with each consumer.
The two boxes in each stage track source review and verification separately.
Previous implementation results do not close review boxes.

The reviewed inventory now covers 134 paths. The review added a romlink
regression, three IRQ timestamp test files and the MDAIF startup control.
The per-stage counts include those five paths.

## Working rules

- Read [AGENTS.md](AGENTS.md), `../AGENTS.md` and `../CODE_STYLE.md`.
  Inspect history, new files in full and every changed hunk. Read callers, other
  writers, public headers, MMP, linked libraries, exported ABI and ROM contents.
  Check the relevant guest test and its host verdict in the same stage.
- Check low-level and service separation, board ownership, other clients and
  instances, asynchronous cancellation, cleanup after each failure and resource
  release. Check simplicity, naming, units, validation and binary layouts while
  reading. Preserve Symbian and firmware ABI names.
- Record each bug separately under `.memory/bugs/` or update its existing entry.
  Include reproduction, expected and actual behavior, evidence, status, fix and
  verification. Keep hypotheses separate. Add a focused regression for a fix.
  Re-read the revised diff and affected consumers before checking either box.
- Record the board, command, actual result and remaining risks under each stage.
  Keep failing or unverified requirements open. Recheck earlier stages if a
  downstream fix changes their contracts.
- Use only the main checkout and sequential builds. Reuse `build/audio/` and
  record results before overwriting outputs. Follow [README.md](README.md) for
  prerequisites, donor and matching v45 flash. Run affected guest checks in QEMU
  LLE on `siemens-el71` and `siemens-e71` unless board-specific.
- **Audio** means `tools/test-audio.sh` with one listed argument.
  **Hybrid** means `tools/build-hybrid.sh` with one listed argument group.
  Run focused checks for the current stage. These stages are review units,
  not independently buildable commits.

## Inventory and host checks

Use the first four commands to reconcile the baseline, including additions
after planning. The final three commands belong to stage 08.

```sh
git log --oneline 87a1f64..HEAD
git diff --stat 87a1f64
git diff 87a1f64 -- path/to/tracked/file
git ls-files --others --exclude-standard

python3 tools/devsound-coefficients.py > build/devsound-coefficients.inc
g++ -Ibuild -std=c++17 -Wall -Wextra -Werror -fsanitize=undefined tools/test-devsound.cpp -o build/test-devsound
build/test-devsound
```

## 01 · Build and ROM composition

- [x] Trace source selection through MMP, imports, ROM names and ECom. Compare Simba and donor defaults, import veneers, AMR controller selection, media numbers and RAM drive D. Check that temporary files cannot displace C or E.
- [x] Build `--rm170-donor` and run `python3 tools/test-rm170-native.py build/simba-hybrid-rm170-sg2-16m.bin` with Unicorn. Compare `--rm170` with `tools/check-audio.py` in `devimage` mode. Check D drive creation and file access in the guest.

**Review evidence**

Fixed donor alias collisions and scoped renames to the selected XIP path. `python3 tools/test-romlink.py` passed. EL71 and E71 v45 `--rm170-test` both reached ROFS PASS in QEMU LLE after D drive write/read/delete, C volume access and Z volume CRC 204dbe0c. EL71 `--rm170-donor` and `--rm170-48k` passed Unicorn (the latter with `--amr-only`). Both normal `--rm170` builds passed `devimage` with 479232 bytes free. The default produced neither comparison-only adaptation.

<details>
<summary>Primary files (13)</summary>

- [baseport/drivers/rofs/test/rofs.cpp](baseport/drivers/rofs/test/rofs.cpp)
- [baseport/siemens/inc/variantmediadef.h](baseport/siemens/inc/variantmediadef.h)
- [baseport/siemens/rom/estart.txt](baseport/siemens/rom/estart.txt)
- [baseport/siemens/rom/system.oby](baseport/siemens/rom/system.oby)
- [tools/audio-build.sh](tools/audio-build.sh)
- [tools/build-hybrid.sh](tools/build-hybrid.sh)
- [tools/build-kernel.sh](tools/build-kernel.sh)
- [tools/mmpbuild.py](tools/mmpbuild.py)
- [tools/rm170_native.py](tools/rm170_native.py)
- [tools/rm170_native.s](tools/rm170_native.s)
- [tools/romlink.py](tools/romlink.py)
- [tools/test-romlink.py](tools/test-romlink.py)
- [tools/test-rm170-native.py](tools/test-rm170-native.py)

</details>

## 02 · DSP hardware and Audio Script

- [x] Trace clock, pin and memory ownership from Open to Close, including script failure, IRQ, DFC cancellation and restart. Keep ISI policy outside the DSP. Check that changing one channel cannot reset its peer. Revisit module loading in 03, capture in 10 and speech in 13.
- [x] Audio `script`, `irq`, `rates`, `shared`. Verify independent rates, release after partial startup and both board scripts.

**Review evidence**

Fixed readiness and notification registration after channel close. The E71 fixture also cancels a pending first open and immediately reopens at 44100 Hz. The initial EL71 IRQ run returned 16 with a 59995 us delta measured in 4615 us ticks. The test HAL now reads STM without relaxing timing bounds. `rates`, `script`, `irq` and both `shared` captures passed on EL71 and E71 v45 in QEMU LLE. Reviewed IRQ bind rollback and the script error paths statically.

<details>
<summary>Primary files (12)</summary>

- [baseport/pmb8876/inc/pmb8876_dsp.h](baseport/pmb8876/inc/pmb8876_dsp.h)
- [baseport/pmb8876/specific/dsp.cpp](baseport/pmb8876/specific/dsp.cpp)
- [baseport/siemens/dsp.mmp](baseport/siemens/dsp.mmp)
- [baseport/siemens/dsp/audio.cpp](baseport/siemens/dsp/audio.cpp)
- [baseport/siemens/dsp/audio_script.h](baseport/siemens/dsp/audio_script.h)
- [baseport/siemens/dsp/test/irq.cpp](baseport/siemens/dsp/test/irq.cpp)
- [baseport/siemens/dsp/test/irq.h](baseport/siemens/dsp/test/irq.h)
- [baseport/siemens/dsp/test/irq_driver.cpp](baseport/siemens/dsp/test/irq_driver.cpp)
- [baseport/siemens/dsp/test/rate_change.h](baseport/siemens/dsp/test/rate_change.h)
- [baseport/siemens/dsp/test/rates.cpp](baseport/siemens/dsp/test/rates.cpp)
- [baseport/siemens/dsp/test/shared.cpp](baseport/siemens/dsp/test/shared.cpp)
- [baseport/siemens/eabi/dsp.def](baseport/siemens/eabi/dsp.def)

</details>

## 03 · Teak modules and JTAB

- [x] Check address units, range and overlap checks, relocation, register preservation, job ordering and unload. Follow the generated module into dsp.cpp and the script dispatcher. Compare stock and custom paths.
- [x] `python3 tools/test-teak-module.py` and audio `jtab`. Exercise the custom jobs in 04.

**Review evidence**

Both modules assembled (40 and 873 words). The wide example matched the documented digest. Host tests passed for malformed, overlapping and out-of-range modules. EL71/E71 v45 `jtab` passed all five stereo sweeps. The corrected gain report stayed identical after inserting 97 silent frames. Updated DSP_EQ.md. Custom module use is checked in 04.

<details>
<summary>Primary files (8)</summary>

- [baseport/pmb8876/specific/dsp_module.h](baseport/pmb8876/specific/dsp_module.h)
- [baseport/siemens/dsp/equalizer_module.h](baseport/siemens/dsp/equalizer_module.h)
- [baseport/siemens/dsp/modules/equalizer.teak.asm](baseport/siemens/dsp/modules/equalizer.teak.asm)
- [baseport/siemens/dsp/modules/wide_eq.teak.asm](baseport/siemens/dsp/modules/wide_eq.teak.asm)
- [baseport/siemens/dsp/test/jtab.mmp](baseport/siemens/dsp/test/jtab.mmp)
- [tools/jtab_eq.py](tools/jtab_eq.py)
- [tools/teak_module.py](tools/teak_module.py)
- [tools/test-teak-module.py](tools/test-teak-module.py)

</details>

## 04 · EQ arithmetic and state transfer

- [x] Review fixed-point bounds, coefficient generation, both Teak implementations, stereo history, bank changes, bypass and saturation. Check the same filter as linked in ISI and in the user mixer.
- [x] `python3 tools/check-eq-precision.py`, audio `equalizer`, `history`, `tails`. Compare all 20 state values and frequency response on both boards.

**Review evidence**

Extended `history` to compare 20 state words immediately after transfer and after 320 frames for both banks at 44100 and 48000 Hz. All four trials, `equalizer` and `tails` passed on both v45 boards. `check-eq-precision.py`, `check-eq-fit.py` with UBSan and `fit-eq.py` passed. The 3125-profile split fit reached 0.01068 dB maximum error. PCM0 kept a one-frame delay across PCM1 rate changes.

<details>
<summary>Primary files (10)</summary>

- [baseport/drivers/isi/equalizer.cpp](baseport/drivers/isi/equalizer.cpp)
- [baseport/drivers/isi/equalizer.h](baseport/drivers/isi/equalizer.h)
- [baseport/siemens/dsp/test/eq_test.cpp](baseport/siemens/dsp/test/eq_test.cpp)
- [baseport/siemens/dsp/test/equalizer.mmp](baseport/siemens/dsp/test/equalizer.mmp)
- [baseport/siemens/dsp/test/filter_script.h](baseport/siemens/dsp/test/filter_script.h)
- [baseport/siemens/dsp/test/history.cpp](baseport/siemens/dsp/test/history.cpp)
- [baseport/siemens/dsp/test/history.mmp](baseport/siemens/dsp/test/history.mmp)
- [tools/check-eq-history.cpp](tools/check-eq-history.cpp)
- [tools/check-eq-precision.py](tools/check-eq-precision.py)
- [tools/fit-eq.py](tools/fit-eq.py)

</details>

## 05 · ISI, MDAIF and shared memory

- [x] Review F3 and E9 decoding, mapped ranges, sender identity, request lifetime and teardown. Trace TMdaifPlayback, shared state and all writers. Keep hardware control behind the DSP API. Revisit TMdaifCapture in 10 and route changes in 13.
- [x] Audio `isi`, `startup`, `mixer`, `tails`, `underrun`. Check malformed frames, foreign sessions, unmapping during I/O and recovery.

**Review evidence**

Immediate F3 and asynchronous opens now roll back on failed delivery of a successful start. Traced allocation failure and endpoint loss through SendToSender. Allocation failure was not injected. Audio isi, startup, mixer, tails and underrun passed on EL71 and E71 v45 (tails also exercised in 04). E71 mixer initially measured 0.036 and 0.037 at 1 kHz. The control now installs the same JTAB chain with a one-step Q12 deviation at 60 Hz. Both channels passed the unchanged 0.18–0.42 limits. Later runs reuse an empty guest-formatted C volume with each board’s original v45 bootcore and EEPROM.

<details>
<summary>Primary files (13)</summary>

- [baseport/drivers/isi/audio.cpp](baseport/drivers/isi/audio.cpp)
- [baseport/drivers/isi/isc.cpp](baseport/drivers/isi/isc.cpp)
- [baseport/drivers/isi/isi.cpp](baseport/drivers/isi/isi.cpp)
- [baseport/drivers/isi/isi.h](baseport/drivers/isi/isi.h)
- [baseport/drivers/isi/mdaif.cpp](baseport/drivers/isi/mdaif.cpp)
- [baseport/drivers/isi/test/audio.cpp](baseport/drivers/isi/test/audio.cpp)
- [baseport/drivers/s60mdaif/aamdaifdriver.cpp](baseport/drivers/s60mdaif/aamdaifdriver.cpp)
- [baseport/drivers/s60mdaif/mdaif.h](baseport/drivers/s60mdaif/mdaif.h)
- [baseport/drivers/s60mdaif/mdaif_api.h](baseport/drivers/s60mdaif/mdaif_api.h)
- [baseport/drivers/s60mdaif/test/startup.cpp](baseport/drivers/s60mdaif/test/startup.cpp)
- [baseport/drivers/s60mdaif/test/tails.cpp](baseport/drivers/s60mdaif/test/tails.cpp)
- [baseport/drivers/s60mdaif/test/tails.mmp](baseport/drivers/s60mdaif/test/tails.mmp)
- [baseport/siemens/isi.mmp](baseport/siemens/isi.mmp)

</details>

## 06 · DevSound ABI and session lifetime

- [x] Start with CMMFDevSoundServer, session creation, ServiceL, InitializeL, subscriptions and Stop. Check ordinals, fixed layouts, capabilities, descriptor bounds, leaves and exactly one completion per IPC. Follow the switch into the specific stages below.
- [x] Hybrid `--rm170-session-test`. Inspect denial, short descriptors, cancelled events, dead clients and reopening from another process.

**Review evidence**

Checked StartThread, the export map, session identity, settings size, event ownership and teardown. A failed playback descriptor write now completes IPC 19 directly, allowing a valid retry without Stop. Hybrid --rm170-session-test passed on EL71 and E71 v45, including malformed descriptors, cancellation, client death, reopen, gains and WAV checks.

<details>
<summary>Primary files (7)</summary>

- [baseport/drivers/s60devsound/server.cpp](baseport/drivers/s60devsound/server.cpp)
- [baseport/drivers/s60devsound/server.map](baseport/drivers/s60devsound/server.map)
- [baseport/drivers/s60devsound/server.mmp](baseport/drivers/s60devsound/server.mmp)
- [baseport/drivers/s60devsound/serveru.def](baseport/drivers/s60devsound/serveru.def)
- [baseport/siemens/dsp/test/devsession.cpp](baseport/siemens/dsp/test/devsession.cpp)
- [baseport/siemens/dsp/test/devsession.mmp](baseport/siemens/dsp/test/devsession.mmp)
- [baseport/siemens/dsp/test/pcm_observer.h](baseport/siemens/dsp/test/pcm_observer.h)

</details>

## 07 · Playback, policy and worker transport

- [x] Follow CPlaybackRequest and CDrainRequest in server.cpp through policy admission, worker IPC, CSpeaker and MDAIF. Check stale callbacks, pause, Stop, drain and preemption. Verify worker identity and privileged access.
- [x] Hybrid `--rm170-streams-test simba` and `--rm170-session-test`. Compare `--rm170-streams-test donor` for policy differences. Check both admission orders and cleanup.

**Review evidence**

Checked the policy DLL ordinals, cancellation, private worker identity, wait-for-drain and both speaker channels. Finish now clears the pause flag when a stream terminates. The new speech case exercises restart without Stop. Both v45 boards passed --rm170-session-test and all ten --rm170-streams-test trials for Simba and donor, including reversed admission, replacement and race for the fifth slot. The paused handoff and subsequent restart passed on both boards in 13.

<details>
<summary>Primary files (7)</summary>

- [baseport/drivers/s60devsound/audio_channel.h](baseport/drivers/s60devsound/audio_channel.h)
- [baseport/drivers/s60devsound/playback.cpp](baseport/drivers/s60devsound/playback.cpp)
- [baseport/drivers/s60devsound/playback.h](baseport/drivers/s60devsound/playback.h)
- [baseport/drivers/s60devsound/speaker.cpp](baseport/drivers/s60devsound/speaker.cpp)
- [baseport/drivers/s60devsound/speaker.h](baseport/drivers/s60devsound/speaker.h)
- [baseport/siemens/dsp/test/streams.cpp](baseport/siemens/dsp/test/streams.cpp)
- [baseport/siemens/dsp/test/streams.mmp](baseport/siemens/dsp/test/streams.mmp)

</details>

## 08 · PCM mixing and resampling

- [x] Trace CSource scheduling, direct output, mixing, consume, CMixer configuration and RenderL. Check accumulator limits, rounding, silence, buffer wrap, rate changes and source removal. Revisit reservations in 10–11 and effects in 12.
- [x] Run the host commands below, then hybrid `--rm170-streams-test simba`. Check independent channel frequencies, clipping, tail length and sample counters.

**Review evidence**

Checked queue limits, mono expansion, ring accounting, converter phases and clipping. Host coefficient generation and test-devsound with UBSan passed, including all five ratios, membership changes and impulse tails. Hybrid --rm170-streams-test simba and --rm170-session-test passed on both v45 boards. On E71 all ten Simba trials had zero silence blocks. For 3/4/5/16 requests the donor logged 7/25/28/144 on E71 and 6/24/26/131 on EL71. These counts include setup and teardown.

<details>
<summary>Primary files (6)</summary>

- [baseport/drivers/s60devsound/mixer.cpp](baseport/drivers/s60devsound/mixer.cpp)
- [baseport/drivers/s60devsound/mixer.mmp](baseport/drivers/s60devsound/mixer.mmp)
- [baseport/drivers/s60devsound/pcm.h](baseport/drivers/s60devsound/pcm.h)
- [baseport/drivers/s60devsound/resample.h](baseport/drivers/s60devsound/resample.h)
- [tools/devsound-coefficients.py](tools/devsound-coefficients.py)
- [tools/test-devsound.cpp](tools/test-devsound.cpp)

</details>

## 09 · Codecs and MP3 controller

- [x] Trace DecodeL, plugin selection and renamed donor imports through romlink.py. Check factory ownership, event forwarding, position validation and failed pause or replay. Verify protected content denial and original controller instructions.
- [x] Hybrid `--rm170-decoder-test`, `--rm170-position-test simba`, `--rm170-position-test simba-player`, `--rm170-native-test simba`. Inspect both WAV channels, readback and paused position.

**Review evidence**

Checked the controller wrapper, factory lifetime, seek path and unmodified donor instructions. MP3 synchronization now accepts a final frame before an ID3v1 trailer even after a stray byte. The decoder compares the entire frame with direct codec output. Hybrid decoder-test, position-test simba, position-test simba-player and native-test simba passed on both v45 boards. Both WAV channels passed after accounting for two switching windows at the EL71 track boundary. Removing 50 ms from the tail still failed. Seek read back 17000000 us, pause held position. The new ID3v1 case matched all 4608 bytes.

<details>
<summary>Primary files (13)</summary>

- [baseport/drivers/s60devsound/audio_decoder.cpp](baseport/drivers/s60devsound/audio_decoder.cpp)
- [baseport/drivers/s60devsound/audio_decoder.h](baseport/drivers/s60devsound/audio_decoder.h)
- [baseport/drivers/s60devsound/mp3.cpp](baseport/drivers/s60devsound/mp3.cpp)
- [baseport/drivers/s60devsound/mp3.map](baseport/drivers/s60devsound/mp3.map)
- [baseport/drivers/s60devsound/mp3.mmp](baseport/drivers/s60devsound/mp3.mmp)
- [baseport/drivers/s60devsound/mp3u.def](baseport/drivers/s60devsound/mp3u.def)
- [baseport/siemens/dsp/test/decoder.cpp](baseport/siemens/dsp/test/decoder.cpp)
- [baseport/siemens/dsp/test/decoder.mmp](baseport/siemens/dsp/test/decoder.mmp)
- [baseport/siemens/dsp/test/native.cpp](baseport/siemens/dsp/test/native.cpp)
- [baseport/siemens/dsp/test/native.mmp](baseport/siemens/dsp/test/native.mmp)
- [baseport/siemens/dsp/test/position.cpp](baseport/siemens/dsp/test/position.cpp)
- [baseport/siemens/dsp/test/position_player.mmp](baseport/siemens/dsp/test/position_player.mmp)
- [tools/audio-no-rights.py](tools/audio-no-rights.py)

</details>

## 10 · Capture, AMR and recording applications

- [x] Trace DSP3 through TMdaifCapture, routes 11 and 18, server IPC, mixer reservation and DevSoundAudioInput. Check opener versus reader, first cursor, wrap, cancellation, overrun and drain. Include Camera and Voice Recorder file completion.
- [x] Audio `mic` and hybrid `--rm170-record-test simba`. Check eight AMR modes, replay and recovery. Run `--rm170-record-test donor` separately. The known client-exit fault must remain visible. Inspect recorded AMR and 3GP duration and audio tracks after application changes.

**Review evidence**

Checked routes 11/18, reader identity, cancellation, queue pressure, capability checks and input drain. Failed capture event delivery now completes the buffer subscriber alone and keeps the same block for retry. The application input and file writers did not change. On EL71 and E71 v45, mic and --rm170-record-test simba passed including all eight AMR modes, callback retry, exit, pause and 5120-sample 500 Hz replay. The separate donor comparison failed on both boards at PC 0xf83b0e18, LR 0xf83b0e05. This remains a donor fault. No new Camera or Voice Recorder file captures in this review.

<details>
<summary>Primary files (11)</summary>

- [baseport/drivers/s60devsound/capture.cpp](baseport/drivers/s60devsound/capture.cpp)
- [baseport/drivers/s60devsound/capture.h](baseport/drivers/s60devsound/capture.h)
- [baseport/drivers/s60devsound/input.cpp](baseport/drivers/s60devsound/input.cpp)
- [baseport/drivers/s60devsound/input.h](baseport/drivers/s60devsound/input.h)
- [baseport/drivers/s60devsound/input.map](baseport/drivers/s60devsound/input.map)
- [baseport/drivers/s60devsound/input.mmp](baseport/drivers/s60devsound/input.mmp)
- [baseport/drivers/s60devsound/inputu.def](baseport/drivers/s60devsound/inputu.def)
- [baseport/drivers/s60mdaif/test/mic.cpp](baseport/drivers/s60mdaif/test/mic.cpp)
- [baseport/drivers/s60mdaif/test/mic.mmp](baseport/drivers/s60mdaif/test/mic.mmp)
- [baseport/siemens/dsp/test/devrecord.cpp](baseport/siemens/dsp/test/devrecord.cpp)
- [baseport/siemens/dsp/test/devrecord.mmp](baseport/siemens/dsp/test/devrecord.mmp)

</details>

## 11 · Tones and resource exclusion

- [x] Check duration units, sequence and DTMF parsing, ownership of tone reservations in mixer.cpp and cancellation during playback or capture. Verify unrelated sessions keep their own notifications.
- [x] Hybrid `--rm170-tone-test simba` and audio `click`. Check timing, silence intervals and reservation release after cancellation.

**Review evidence**

Checked note, duration and repeat decoding, gap timers, cancellation and mixer reservations. Embedded infinite loops and held notes now prevent capture waiting indefinitely. Host finite/held/loop/DTMF cases passed with UBSan. Host sequence tests passed with UBSan. Both boards passed click and --rm170-tone-test simba. The 65.2 s dual tone completed in 65219 ms on EL71 and 65417 ms on E71, and overlay playback logged zero silence blocks.

<details>
<summary>Primary files (7)</summary>

- [baseport/drivers/isi/tone.cpp](baseport/drivers/isi/tone.cpp)
- [baseport/drivers/isi/tone.h](baseport/drivers/isi/tone.h)
- [baseport/drivers/isi/tone_protocol.h](baseport/drivers/isi/tone_protocol.h)
- [baseport/drivers/s60devsound/tone_job.cpp](baseport/drivers/s60devsound/tone_job.cpp)
- [baseport/drivers/s60devsound/tone_job.h](baseport/drivers/s60devsound/tone_job.h)
- [baseport/siemens/dsp/test/devtone.cpp](baseport/siemens/dsp/test/devtone.cpp)
- [baseport/siemens/dsp/test/devtone.mmp](baseport/siemens/dsp/test/devtone.mmp)

</details>

## 12 · Effects, permissions and stereo output

- [x] Trace CMediaEffect, EffectL and CustomCommandL in server.cpp to PublishEffect and RenderL in mixer.cpp. Check rights, observer death, effect state, bass headroom, delay bounds, mono bypass and coexistence with EQ.
- [x] Hybrid `--rm170-effects-test simba`, `--rm170-eq-test simba`. Audio `spatial` on E71 only. Inspect decay, channel separation, preset response and second-client notifications.

**Review evidence**

Checked effect ownership, handover, packed notifications, delay limits, bass clipping and stereo processing. Room attenuation no longer stalls at four Q12 units. The host checks all 12001 gain settings against floating point within one Q12 unit. --rm170-effects-test simba passed on both boards, 100 Hz bass ratios 2.25/2.80. E71 spatial passed. --rm170-eq-test simba passed on EL71 and on E71 after using the second disabled phase past the gain ramp. Replacing a cut with neutral audio failed the four-interval assertion.

<details>
<summary>Primary files (10)</summary>

- [baseport/drivers/s60devsound/reverb.cpp](baseport/drivers/s60devsound/reverb.cpp)
- [baseport/drivers/s60devsound/reverb.h](baseport/drivers/s60devsound/reverb.h)
- [baseport/siemens/dsp/test/effects.cpp](baseport/siemens/dsp/test/effects.cpp)
- [baseport/siemens/dsp/test/effects.mmp](baseport/siemens/dsp/test/effects.mmp)
- [baseport/siemens/dsp/test/eqscope.cpp](baseport/siemens/dsp/test/eqscope.cpp)
- [baseport/siemens/dsp/test/eqscope.mmp](baseport/siemens/dsp/test/eqscope.mmp)
- [baseport/siemens/dsp/test/spatial.cpp](baseport/siemens/dsp/test/spatial.cpp)
- [baseport/siemens/dsp/test/spatial.mmp](baseport/siemens/dsp/test/spatial.mmp)
- [baseport/siemens/dsp/test/stereo_driver.cpp](baseport/siemens/dsp/test/stereo_driver.cpp)
- [baseport/siemens/dsp/test/stereo_driver.mmp](baseport/siemens/dsp/test/stereo_driver.mmp)

</details>

## 13 · Accessory events and speech handoff

- [x] Trace PhyWAS through ISI, MdaifAccessoryChanged, MdaifSetHandsetSpeech, speaker errors and DSP teardown. Check interrupted starts, exclusive capture, secondary channel release and owner death. Inspect the production link for test resource E7.
- [x] Hybrid `--rm170-wired-test`, `--rm170-speech-test`. Check all four wired stages, 700 and 1300 Hz windows and error codes. A connected GSM call and physical headset validation remain separate.

**Review evidence**

Checked accessory changes, stream interruption, speech ownership and cleanup. The additional muted speech cycle tests preemption while paused and restart without Stop. Connected calls and physical accessories are outside QEMU coverage. --rm170-wired-test passed all four stages including KErrDisconnected. --rm170-speech-test passed on both boards including KErrInUse, paused restart and clean drain. The 700/1300 Hz windows were 15/19 on EL71 and 13/19 on E71.

<details>
<summary>Primary files (7)</summary>

- [baseport/drivers/isi/accessory.cpp](baseport/drivers/isi/accessory.cpp)
- [baseport/drivers/isi/test/speech_route.cpp](baseport/drivers/isi/test/speech_route.cpp)
- [baseport/siemens/dsp/test/speech.cpp](baseport/siemens/dsp/test/speech.cpp)
- [baseport/siemens/dsp/test/speech.mmp](baseport/siemens/dsp/test/speech.mmp)
- [baseport/siemens/dsp/test/wired.cpp](baseport/siemens/dsp/test/wired.cpp)
- [baseport/siemens/dsp/test/wired.mmp](baseport/siemens/dsp/test/wired.mmp)
- [baseport/siemens/isi_speech.mmp](baseport/siemens/isi_speech.mmp)

</details>

## 14 · Test harness and final integration

- [x] Review the full runners and all remaining hunks including mode dispatch, timeouts, stale artifacts, WAV windows, thresholds and negative cases. Reconcile documentation and bug entries with evidence. Compare all variants with 01 and verify test-only code is absent.
- [x] Run `git diff --check 87a1f64`, shell syntax checks and only the affected focused checks. Finish with normal `--rm170` on both boards. Check linked image, startup audio, silence count and clean close. Reconcile the manifest with the final worktree.

**Review evidence**

Reconciled all 134 primary paths against 87a1f64 and the untracked list, without duplicates. Shell syntax and git diff --check 87a1f64 passed. The runner now rejects exception dumps even beside a successful result. Checked mixed-log, missing tail and missing EQ cut cases. Both fresh --rm170 builds passed devimage and excluded the speech test handler and guest fixtures. QEMU LLE with each original v45 base produced 207 startup writes, zero silence blocks and close 0. Captured 194144 stereo frames on EL71 (peak 3253) and 184319 on E71 (peak 318). Measured payload after verifying the 48 kHz stereo PCM16 header because the emulator left RIFF lengths unset. The external donor recording fault remains open as noted in 10.

<details>
<summary>Primary files (10)</summary>

- [ACCESSORIES.md](ACCESSORIES.md)
- [AUDIO_MIXER.md](AUDIO_MIXER.md)
- [AUDIO_NATIVE.md](AUDIO_NATIVE.md)
- [DEVSOUND.md](DEVSOUND.md)
- [DSP_EQ.md](DSP_EQ.md)
- [E50_EQ.md](E50_EQ.md)
- [MICROPHONE.md](MICROPHONE.md)
- [README.md](README.md)
- [tools/check-audio.py](tools/check-audio.py)
- [tools/test-audio.sh](tools/test-audio.sh)

</details>
