# Wired accessories and audio routing on Siemens SG2

Simba supports wired media playback on EL71 and E71 v45. Voice Recorder
and Camera use the [headset microphone](MICROPHONE.md#headset-capture)
when recording starts with a headset attached. Inserting a headset
during internal recording leaves that recording on MIC1.

## Existing detection

[PhyWAS](baseport/siemens/specific/phywas.cpp) runs as phywas.dll without
ISI. Its [kernel interface](baseport/drivers/inc/accessory.h) exposes
State(), Subscribe(), NextChange() and Unsubscribe(). State() returns the
accessory and debounced button. Drain NextChange() on the subscriber queue
for the initial snapshot and subsequent events including charger presence.
DFC notifications can coalesce. Unsubscribe on that queue before destroying
the DFC. Cancellation does not join a running callback.

| Emulator profile | Signature | PhyWAS type | Firmware identification |
|---|---|---|---|
| none | idle | — | Disconnected |
| headset-mono | 1B | 4 | HHS-100/110 |
| headset-stereo | 13 | 5 | HHS-150 |
| music-cable | 5B | 19 | IHM-100 |
| data-cable | DD | 6 after RX qualification | DCA-510 |
| usb-cable | 5D | 9 with VBUS | DCA-140, distinguish unpowered state |
| usb-cable-nc | 4C | 11 | USB without hub |
| tty | 51 | 15 | TTY |
| boot-box | 88 | 7 | Boot Box |
| atc-device | EE | 24 | ATC |

These are classifier signatures. Keep product names, PhyWAS numbers, script
selectors and Nokia accessory IDs separate. On clean EL71 v45 see 0xa06f1094
for the pin sample, 0xa06f16d4 for the final code, 0xa06f0f34 for decoding,
0xa06ed0d8 for headset labels and 0xa06ed7cc for the music cable. Capture
uses RTS, CTS, DCD and RX with TX driven high then low. Preserve USART0 mux
ownership, break handling and VBUS probing. Not every zero-gap swap produces
a new signature on the stock phone.

For a connected headset, DCD goes low on press and high on release. The
observed codes are 1B → 5F → 1B and 13 → 57 → 13. Both edges are sampled
again after about 50 ms. The state exposes `iButtonDown`. The ISI handler drains
the transition history so a single deferred callback can deliver both edges.

## From PhyWAS to S60

[ISI accessory service](baseport/drivers/isi/accessory.cpp) reports mono,
stereo and music cable as the same 01 01 state, disconnected as FF FF.
It passes the full identity to the audio service on the ISI queue before
filtering repeated state pairs. PhyWAS keeps 32 publications with a cursor
per subscriber. NextChange returns the latest snapshot on overflow and the
ISI consumer discards any incomplete press. State remains available for
clients that only need the latest snapshot. This preserves a mono to stereo
transition. [E50 RM-170 analysis](E50_ACCESSORIES.md) traces the donor from ISI
through NokiaDSY and CommonDSY to DosSrv event 0x39. Static analysis
predicts mode 2 for the current headset mapping. HeadsetStatus
accepts modes 2, 3 and 6. The donor also filters connected-to-connected
indications. Preserve local route changes independently.

SAAccessoryService handles remote controls separately. Its 1C/32 path
can produce RemCon PausePlay. The 0C/00 key 0x4001 maps to push-to-talk.
Simba sends one PausePlay click on release for both short and held
presses on the same headset. Removal cancels the gesture.
Insertion with the button down and overflow both require a fresh press.
Charger changes cannot arm the key or interrupt an existing gesture. This is a local
mapping to a known E50 decoder input. The focused player's handling and
call policy require separate tests.

## Playback evidence

[RunScript](baseport/siemens/dsp/audio.cpp) uses PlayWired for HHS-150
and HHS-100/110. The DSP driver snapshots the requested output at open
and keeps it through gain changes and close. A new source cannot join
an old route after the destination changes. Clean EL71 v45
at 0xa0512350 and 0xa0512380 gave selector 5 values 7 and 8 for mono and
stereo. The BSP at `third_party/pmb887x-dev/lib/siemens/audio-route.c`
implements AUDIO_ROUTE_HEADSET_MEDIA with PlayWired and HsetSt. The
[script decoder](baseport/siemens/dsp/audio_script.cpp) already loads both
stock images. Their SHA-256 values match the local audioscript-tool corpus.

Reproduce the following open traces from the Simba checkout with the built
sibling CLI. Repeat with the volume, close, add and remove entries for each
supported session, including the E71 ASP preselection used by Simba.

```sh
tool=../js/audioscript-tool/packages/audioscript-tool/dist/cli.js
for model in el71 e71; do
    for acc in 7 8; do
        node "$tool" run -i "baseport/siemens/dsp/$model-audio.bin" \
            -s Action=PlayWired -s Format=PCM0 -s WiredAcc="$acc" \
            -s MMiOpt=2 -s Volume=7 -s SMVoice=8 -s SampleChn=1
    done
done
```

| PCM0, 48 kHz stereo source, volume step 7 | HsetMono | HsetSt |
|---|---|---|
| Action / WiredAcc | 1 / 7 | 1 / 8 |
| DConfPcmA | 640, 0xD6DB, 640, 0x0400 | 640, 0xD6DB, 640, 0x0400 |
| ASetDacSR | 8 | 8 |
| ASwitMux path 5 | 0x11 | 0x0C |
| AStCtrl | 0x22 | 0x01 |
| ASetAmpG path 7 | 0x28 | 0x21 |
| ExtLSMic | 1 | 1 |

These are decoded commands on both models. They do not prove physical output
levels. Keep gains in the scripts. With music-cable at boot, the stock EL71
v45 Media player read bytes 0,1,10,2,19 at 0xa0512374 (R1, breakpoint
on Action). This selects PlayWired, PCM0, StdHdsfre, WiredAcc 19.
Both scripts select MUX5 0x0C, stereo control 1 and path 7 code 0x11 at
volume step 8. This route uses the internal microphone. The matching
E71 v45 breakpoint at 0xa050c8b4 showed startup and UI sounds. The
Siemens player rejected both a 700 Hz MP3 and PCM WAV from the virtual
SD card before a new PCM route appeared. The E71 choice of 19 follows
EL71 and the E71 script and is verified in Simba only. See the
[ExtLSMic message trace](E50_ACCESSORIES.md#extlsmic-message-dispatch).
Simba has no external digital audio endpoint for this command.
Check path 0 gain deferral for ringer routes before extending playback there.

## Wired PCM regression

Run `tools/build-hybrid.sh --rm170-wired-test` with each board and the
RM-170 donor. The guest uses MMFDevSound.dll and a stereo PCM source.
QEMU starts with the stereo headset inserted. The harness changes the
connector during the second stream, then inserts the mono headset after
speaker playback. The guest queries 1C/2D and checks the 2E response,
then receives 2F with FF FF and 01 01 in order on channel 24. The host
checks PASIC writes and 100 ms WAV spectra. A second DevSound client
observes Stereo Widening changes and checks its update rights. The
first stream enables and disables the preset while playing. The next
stream enables it with a +6 dB boost at 1100 Hz. The widening request
stays enabled through speaker and mono headset playback.

| Route | Stimulus | Result on EL71 and E71 |
|---|---|---|
| Stereo 44.1 kHz | 1 and 2 kHz, volume 5 to 7 | Isolated, widened, isolated again with +9 dB gain |
| Stereo 48 kHz | 1.2 and 2.2 kHz, unplug | Widening plus EQ, KErrDisconnected, no automatic speaker restart |
| Speaker 48 kHz | 1.4 and 2.4 kHz | Both tones on both channels, path 4 |
| Mono 44.1 kHz | 1.6 and 2.6 kHz | Both tones on both channels, path 7 gain 0x26 |
| IHM-100 48 kHz | 1.8 and 2.8 kHz, unplug | Separate channels, path 7 gain 0x11, KErrDisconnected |

After the cable test, the host checks for four simultaneous tones
from two speaker clients in at least four 100 ms windows. Reconnecting
the stereo headset returns KErrDisconnected to both. The client then
starts MP3 on the headset, removes it and restarts on the speaker.

The host records MUSIC_CABLE separately from the speaker and headsets.
For each 100 ms window it checks the two test frequencies on both
outputs. A component above 10 on the idle output fails if it reaches
10% of the strongest component there or persists for two windows.
This excludes isolated broadband transients at stream boundaries.

The mono path averages signed PCM pairs before publication. The speaker
EQ module and speaker-specific PCM1 trim stay off the wired outputs.
Changing the output retires private DevSound streams in secondary then
primary order. Playback can restart explicitly. These results cover the
emulated audio ports. On EL71 and E71 the guest also read the independent
04/02 volume and 05/08 enable values before and after the swaps.
The session that selects the F3 receiver route (source 4 to sink 10)
addresses a separate 05/08 enable value. A second session still controls
the current media output. Clearing the route restores media controls.
F3 receiver mute stays per stream.

The ISI audio service selects the media output and capture input together.
MDAIF keeps the requested input separate from the active recording.
The DSP snapshots the selected output at open and uses it through close.
Changing a media route leaves a running receiver stream on the earpiece.

The hotplug test checks both sessions. Insertion interrupts a pending
write during E71 script startup. EL71 completes that write before the
change. Both boards reject writes on the retired stream after insertion
and removal. An open without mapped buffers fails. Closing the mapping
owner during playback invalidates writes until a fresh map and open.
The stereo to mono swap uses a 20 ms open contact interval. The test
requires removal followed by insertion, rejects a write to the old
stream and verifies that the new output starts disabled.

A child process on ISC 37 then opens slot 0 and writes once using the
parent's mapping. It kills itself without closing the channel. The parent
reopens ISC 37, checks that a write fails and explicitly starts another
stream. MDAIF binds the stream to the opening session, even if the buffer
mapping survives the process. The receiver and both private PCM slots
use the same check.

The player regression (tools/test-audio.sh player) inserted a stereo
headset during a sustained MIDI note on both boards. The client received
KErrDisconnected, then started a tone on the new route. Removal returned
one tone-ended reply before the disconnected indication. The subsequent
seek and repeat sequence passed the position and spectral checks.
The [E71 receiver delay](E50_ACCESSORIES.md#receiver-startup) allows a
simulated unplug during WaitMS. The PlayWired sequence for the tested PCM0
sessions has no such wait. Physical levels and in-call routing remain
unverified.

## Implementation plan

Use the wired PCM regression above as the baseline. For each stage, read
[AGENTS.md](AGENTS.md), review the affected paths, fix findings and run
focused checks in QEMU LLE on EL71 and E71 v45. Record the command,
observed result and any hardware-only gaps before checking the box.

- [x] **Prerequisite — trace E50 and EL71 in Ghidra.** See the
  [static trace, board wiring and regression results](E50_ACCESSORIES.md)
  for NokiaDSY, DosSrv, SAAccessoryService, Audio Policy and RemCon.
  The trace covers PhyWAS events, script selectors and PASIC routes on
  both boards and lists the remaining runtime and hardware checks.
- [x] **1. Centralize route selection.** Combine PhyWAS state, S60 requests
  and session roles in a service. Track requested and applied inputs and
  outputs separately. Keep wiring in the board, scripts in DSP and register
  updates in PASIC. Use the applied route through close. Verify independent
  gain and mute settings for receiver, speaker and both headset types.
- [x] **2. Integrate with S60 Accessory Server.** Trace DosSrv event
  0x39 and DSClient ordinal 86. Verify the stock icon, accessory mode
  and profile on boot, insertion, mono/stereo swaps and
  removal. Check serial, USB and charger transitions with multiple PhyWAS
  subscribers. Verify RM-133 separately before claiming compatibility.
- [x] **3. Deliver headset button events.** Exercise short press, hold,
  release and unplug while pressed under queue load. Check that RemCon
  and the focused player receive the intended play/pause action exactly
  once. Leave answer/end handling to stock policy and verify it in stage 7.
- [x] **4. Add headset microphone capture.** Confirm RecordWrd, bias,
  input mux, AFE source, gain and release from schematics and firmware.
  Use distinct stimuli to verify internal and external input selection,
  interruption on unplug and recovery. Confirm playback routing alone
  cannot switch the recording input.
- [x] **5. Support Music Cable and line out.** Verify IHM-100 detection,
  stereo channel order, output gain and mute on removal. Keep this route
  output-only unless wiring proves otherwise. Check the speaker for leaks.
- [x] **6. Handle live changes across audio sources.** Cover PCM0, PCM1,
  MIDI, tones and EQ. Serialize mute, drain or cancel, close and reopen.
  Restore rate, gain, filters and position only when policy allows resume.
  Reject stale callbacks and unsafe DSP memory overlap. Test unplug during
  WaitMS, rapid swaps, failed open and owner death. Preserve the current
  explicit restart after removal unless S60 requests a different route.
- [ ] **7. Verify duplex and GSM handoff.** Prove simultaneous input and
  output with independent signals. Exercise media preemption and recovery
  with the speech fixture. Separately verify a connected GSM call, headset
  answer/end, routing during hotplug and cleanup on hangup.
- [ ] **8. Add Bluetooth audio.** Keep controller and transport independent
  of route policy. Verify SCO bidirectional speech after duplex works.
  Test A2DP stereo playback separately, including disconnect, reconnect
  and arbitration with wired outputs.

### Parallel application regression

- [x] Boot normal RM-170 on both boards. Use the stock Camera with sound
  enabled and disabled, then Voice Recorder with Pause and Stop. Check
  finalized 3GP audio tracks, AMR frame counts, duration and replay.
  Repeat with the external microphone after stage 4. Record results in
  [MICROPHONE.md](MICROPHONE.md).

### Stock headset key check

On E71 or EL71 v45 boot the normal --rm170-simba image with headset-stereo.
Append `-- -global accessory-connector.replug-delay-ms=0` to tools/run.sh
for this button check. The default gap simulates unplugging the entire
headset during a profile change. Keep that gap for physical swap tests.
Use the board from tools/accessory_board.py and a local MP3 in
C:\\Data\\Sounds\\Digital. Open Media > Music player and start the track.
Set IO_CONNECTOR accessory to test-57 and back to headset-stereo.
On E71 the player paused at 00:10. Repeat with a 1.45 s hold. The counter
advanced again to 00:12. Switch from test-57 directly to none during
playback. The two releases reached SAAccessoryService at 0xf820b58c
and the converter at 0xf8da970a exactly twice in total, both with
(4, 1, 1, 2). Unplug while held produced no third click. The two
Mdaif closes reported 460 and 506 writes with no silence blocks.

During playback MMFDevSound reports KErrDisconnected on removal.
Passing it through the MP3 controller caused Music Player to show
System error. KErrCancel produced the same dialog and KErrInUse
produced Already in use. KErrDied paused the player without a dialog.
The MP3 adapter translates only KPlaybackComplete with KErrDisconnected
during active playback. Direct DevSound clients still see the original
error. In a normal E71 build the trace recorded -13, one close after
249 writes, no third click and no error dialog. Explicit Play restarted the track on the speaker.
The stock player showed 00:00 on interruption. This check does not
establish position preservation.

On EL71 v45 the same player paused at 00:05, resumed after the long
press and paused at 00:08 when unplugged while pressed. Both presses
reached the converter once on release. There was no third click.
The MP3 adapter reported -13 and the two closes had 237 and 183
writes with no silence blocks.

## QEMU progress

The [normal RM-170 trace](E50_ACCESSORIES.md#normal-rm-170-runtime-trace)
covers DosSrv 0x39, DSClient 86, RemCon and the idle headset icon in
Offline mode on both boards. With an unlocked virtual SIM, both boards
also retained Silent through headset swaps and removal. The separate
[RM-133 check](E50_ACCESSORIES.md#n73-rm-133-runtime-trace) covers
mode, icon and profile only.

For each v45 board set BOARD and SIMBA_BASE_FULLFLASH as in
[E50 checks](E50_ACCESSORIES.md#checks-and-limits). Run these sequentially.

| Command | Verified behavior |
|---|---|
| tools/build-hybrid.sh --rm170-wired-test | Five PCM stages, cable isolation, both buttons, unplug while held, two active clients and explicit MP3 restart |
| tools/test-audio.sh hotplug | Receiver and media enable isolation, pending and stale writes, failed open, 20 ms swap, handle close and owner death |
| tools/test-audio.sh mixer | Receiver playback through mono insertion and removal, independent gain, continuous buffers and stereo removal during E71 receiver WaitMS |
| tools/test-audio.sh underrun | Recovery on both playback channels |
| tools/test-audio.sh mic | MIC1 survives insertion, MIC2 removal cancels capture, AMR recovers, AFE gain and VMIC return to zero after each session |
| tools/test-audio.sh player | MIDI interruption, tone removal, explicit restart |
| tools/build-hybrid.sh --rm170-speech-test | [Handset and headset handoff](DEVSOUND.md#handset-speech-handoff), tone and MIDI preemption, media capture exclusion, 500 Hz MIC2 input during 1000 Hz mono and 1500 Hz stereo headset tones, return to media |
| python3 tools/test-phywas.py "$SIMBA_BASE_FULLFLASH" --el71-board "../pmb887x-emu/hwdb/board/$BOARD.toml" --subscriptions | Two independent readers, queued press/release, oldest edge at 32 pending, overflow at 33, late subscription, cancellation, serial, charger and USB power transitions |
| Same invocation with --uart replacing --subscriptions | 16 KiB USART0 write across unplug and debug recovery |
| tools/build-rom.sh followed by python3 tools/test-phywas.py build/simba-sg2-16m.bin --standalone --el71-board "../pmb887x-emu/hwdb/board/$BOARD.toml" | Nine connector profiles, direct changes, VBUS during settling, RX qualification and both buttons |

Each row passed on EL71 and E71. The subscription and UART tests repack
the existing build/rom/textshell.oby. The --el71-board option accepts
the E71 board too. These checks cover separate parts of the stages above.

The Call script supports simultaneous tone output and MIC2 recording on
both wired headsets. Arbitrary PCM playback remains exclusive with recording.
PCM0 and PCM1 together occupy the recorder's entire [0xD6DB, 0xDBDB) word range.
The ISI call resource implements emergency number checks only. The speech
fixture does not provide connected call control or a Bluetooth voice link.
Do not infer SCO or A2DP audio from HCI initialization.

## Stock mode regression

Build the normal hybrid and set BOARD to match it. Run the tests one
at a time. Use the same ARM GDB as for the other firmware traces.
The --rm170 build writes the named 16 MiB image below. For --rm170-simba
use build/audio/test.bin before another audio run replaces it.

```sh
BOARD=siemens-el71 python3 tools/test-accessory-mode.py build/simba-hybrid-rm170-sg2-16m.bin
BOARD=siemens-el71_32m python3 tools/test-accessory-mode.py build/simba-hybrid-sg2-32m.bin
```

The test boots with stereo inserted. It requires DSClient mode 2,
then alternates removal with mono and stereo insertion. Each change
must produce the expected DosSrv event and the first subsequent
successful client query must agree. See the [breakpoint table](E50_ACCESSORIES.md#n73-rm-133-runtime-trace).
The monitor, trace and serial log use build/audio. QEMU uses a
temporary overlay for guest writes. The N73 image is emulator-only.

If startup prompts block the check, pass --inspect on either board and
confirm the city, time and date with sendkey f1 200 at each prompt.
With SIMBA_SIM=virtual the test also requires a successful SIM open.
The --inspect option keeps the stdio monitor available during startup and after the checks. The test
leaves the headset disconnected. Inspect the active profile and icon
with screendump and change the connector with qom-set IO_CONNECTOR
accessory headset-mono, headset-stereo or none. Use quit to exit.
Mode checks alone cannot prove the displayed icon or selected profile.

## Verification

* [test-phywas.py](tools/test-phywas.py) exercises profiles, swaps and
  disconnects. Use its standalone, subscription and UART modes with matching
  TextShell images. For DCD test profiles use the current EL71 board path
  `../pmb887x-emu/hwdb/board/siemens-el71.toml` with `--el71-board`.
  Preserve the headset audio port when adding pressed GPIO profiles for
  simultaneous sound and button tests.
* In the emulator, `hwdb/board/include/mixins/siemens-accessory-nano.toml`
  connects HEADSET_MONO, HEADSET_STEREO and MUSIC_CABLE to PMIC:STEREO on
  insertion. The D1094XX model decodes both MUX5 values. Capture the selected
  sink and check the unselected sink for silence. Use distinct left and right
  tones to detect channel swaps and check the mono mix. The EQ test's forced
  stereo connection bypasses the connector and cannot prove hotplug.
* The DSP model exposes AFE_MIC1 and AFE_MIC2. The EL71 and E71 headset profiles
  connect HEADSET_MIC to MIC2 through the board mixin. See
  [capture and removal tests](MICROPHONE.md#headset-capture).
  The [bias circuit and AFE settings](E50_ACCESSORIES.md#headset-microphone-supply)
  match the v45 scripts. Both boards passed all 15 capture sessions with
  MIC2 at 0x1A30 and MIC1 at 0x1C30 (EL71) or 0x142C (E71).
  Physical bias and gain need a handset check.
  The BSP MIC2 measurement without a headset establishes a baseline only.
* Check both boards in QEMU and on physical phones. Report script decoding,
  electrical detection, S60 behaviour and audible output separately.

### Bluetooth audio baseline

From the emulator checkout with QEMU already built, run
`tools/unit.py -d siemens-e71 -u bt-sco-route -t 90 --no-build -- --bt-vhci`.
The E71 BSP test passed 33 checks in QEMU. It exercises both SCO directions
separately with a host HFP peer. It runs independently of Simba.

See `bsp/unit/bt/sco-route.c`, `bsp/lib/siemens/audio-route.c` and
`bsp/unit/bt/siemens.c` in that checkout. USART1 carries HCI control.
I2S1 uses CLK0 and WA0 with RX on BT_PCM_OUT and TX on BT_PCM_IN.
The E71 and EL71 v45 scripts select PlayBtSco (2), Call (1), MMiOpt 2,
HsetBT (4), SMVoice 0 and SampleChn 0. Check job 0x4007 and the BRF6150
PCM interface reset when integrating a live SCO connection with Simba.
