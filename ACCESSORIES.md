# Wired accessories and audio routing on Siemens SG2

Simba supports wired media playback on EL71 and E71 v45. Voice Recorder
and Camera use the [internal microphone](MICROPHONE.md). Changing the
media destination does not select an external microphone.

## Existing detection

[PhyWAS](baseport/siemens/specific/phywas.cpp) runs as phywas.dll without
ISI. Its [kernel interface](baseport/drivers/inc/accessory.h) exposes
`PhyWas::State()`, `Subscribe(TDfc&)` and `Unsubscribe(TDfc&)`. A subscription
queues an initial notification. Read the accessory and debounced button in
one snapshot on the consumer queue. Updates can coalesce. Unsubscribe on that
queue before destroying the DFC. Cancellation does not join a running callback.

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
again after about 50 ms. The state already exposes `iButtonDown`. Check short
presses under queue load before depending on coalesced state for key delivery.

## What is missing above PhyWAS

[ISI accessory service](baseport/drivers/isi/accessory.cpp) reports mono,
stereo and music cable as the same 01 01 state, disconnected as FF FF.
It suppresses an indication when this pair is unchanged and ignores the
button. It passes the full accessory identity to MDAIF on the ISI queue
before filtering repeated indications. This preserves a mono to stereo
transition. E50 NokiaDSY uses resource 1C, request 2D, response
2E and indication 2F. Inspect RM-170 dispatch at 0xf81af10a and 0xf81af2c6
and mode conversion at 0xf81af022. Existing mapping selects modes 2 and 0.

Trace NokiaDSY, Accessory Server, Accessory Policy, Audio Policy and RemCon
with real donor messages before adding new values or key codes. Verify RM-133
separately. Check whether each client expects a headset with microphone,
headphones, line output or a generic wired device. Test press, release,
hold, disconnect while pressed, play/pause and answer/end in context.
Let the stock policy choose the action. Do not synthesize UI keys in PhyWAS.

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
levels. Keep gains in the scripts. Confirm IHM-100 from stock traces before
assigning a selector. The tool shows ExtLSMic suspending for a message
(0x1651 on this path). Simba currently accepts it without action. Establish
which external control, completion and cancellation are needed on each board.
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

The mono path averages signed PCM pairs before publication. The speaker
EQ module and speaker-specific PCM1 trim stay off the wired outputs.
Changing the output retires private DevSound streams in secondary then
primary order. Playback can restart explicitly. These results cover the
emulated audio ports. Physical gain, external microphone, button policy,
MIDI hotplug and in-call routing still require separate evidence.

## Further work

1. **Separate route choice from transport.** A service observes PhyWAS and
   combines the physical state with S60 requests and session roles. Keep
   desired and applied routes distinct. Model output choices such as receiver,
   speaker, mono headset, stereo headset and line out separately from input
   choices such as internal and headset mic. Let the board describe wiring,
   DSP execute scripts and PASIC own register updates. Keep Nokia IDs and
   button policy out of all three. No direct PhyWAS dependency in DSP.
2. **Open a stable wired output.** Exercise PCM0 before adding PCM1, MIDI,
   tones and EQ. Apply one route snapshot to open, volume, add, remove and
   close. Audit ESpeakerPcm checks for effects, restoration and rate changes.
   Keep the old route for close. Check mute and separate volume policy before
   unmuting the new output. Avoid copying speaker gain to headphones.
3. **Handle changes while active.** Serialize routing with stream operations.
   Mute, drain or cancel pending work, close, apply the latest choice, restore
   rate, gain, filter and client position, then resume if policy allows.
   Invalidate callbacks from older opens. Test unplug during WaitMS, rapid
   swaps, insertion at boot, failed open and owner death. Verify no speaker
   leak or unrequested fallback on removal. Reject unsafe DSP memory overlap.
4. **Complete S60 integration.** Verify the stock accessory icon and mode,
   button press/release and focus handling with and without a call. Keep
   music cable output-only unless wiring proves otherwise. Retest serial,
   USB and charger transitions with multiple PhyWAS subscribers.
5. **Add external capture.** Trace RecordWrd, bias, input mux, AFE source,
   gain and release against the schematic and the stock phone. Test a
   different stimulus at each input. Check capture interruption and policy
   when a headset is removed. Prove duplex independently before calls and
   Bluetooth SCO. Bluetooth controller and transport remain separate.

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
* The DSP model exposes AFE_MIC1 and AFE_MIC2. The standard headset profiles
  currently connect output only. Confirm the external input from primary
  wiring evidence before adding a source. The BSP MIC2 measurement without
  a headset establishes a baseline only.
* Check both boards in QEMU and on physical phones. Report script decoding,
  electrical detection, S60 behaviour and audible output separately.
