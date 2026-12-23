# E50 RM-170 wired accessory paths

The current Simba headset reply selects DOS mode **2**. The E50
HeadsetStatus client accepts this mode. Changing mono to stereo needs
a local audio route change even if the two ISI bytes change in the future.
NokiaDSY filters indications by connection state before publishing a mode.

A media click has its own path through SAAccessoryService. The stock
converter maps it to PausePlay. The separate key code 0x4001 controls
push-to-talk. Neither result identifies the electrical DCD button as one
of those keys. Keep the physical edges available until the policy decision.

## Reproduce the analysis

Use the RM-170 v07.36 hybrid extractor in [donor-extract.py](tools/donor-extract.py).
The addresses below refer to its XIP `build/audio/donor/core.rom` before
romlink, SHA-256 `4a4cfdac24be0b37690abda770b938242ff1ac56b858046eac9c89dd2837113b`.
This image includes the extractor's SIP and ADN fixes. In Ghidra use
`/Nokia/E50/RM170_core_rom`, ARM little-endian v6, base 0xf8000000.
Use Thumb at the handlers. Resolve import veneers through the word after
ARM `ldr pc, [pc, #-4]` and match exports with [romlink.py](tools/romlink.py).
Check switch tables manually. The helper at 0xf80d02c0 uses the first byte
at the aligned return site as the unsigned bound, followed by byte offsets
and a default. Add twice the selected offset to the table base. Ordinary
decompilation loses branches here.

### State query and indication

[Simba ISI](baseport/drivers/isi/accessory.cpp) publishes six payload bytes.
[The wired client](baseport/siemens/dsp/test/wired.cpp) checks these full
frames on channel 24. All bytes below are hex.

| Operation | Frame |
|---|---|
| Query | `00 00 6c 1c 06 00 00 18 01 2d 00 00` |
| Connected reply | `00 6c 00 1c 0a 00 18 00 01 2e 01 01 00 00 00 00` |
| Removal | `00 6c 00 1c 0a 00 18 00 00 2f ff ff 00 00 00 00` |
| Insertion | `00 6c 00 1c 0a 00 18 00 00 2f 01 01 00 00 00 00` |

NokiaDSY registers at 0xf81aece0, sends 1C/2D at 0xf81aee9a and dispatches
at 0xf81af376. ISIMSG field IDs 7 and 8 resolve to absolute byte offsets
10 and 11 (0xf81a6754). Call these bytes A and B. For 2E and 2F the
subblock count is at 15 and the first subblock at 16. For 32 these offsets
are 11 and 12 (0xf81a6906, 0xf81a6978). Subblock ID 1 uses a one-byte
length. Fields 0x2a and 0x2b are 16-bit words at +2 and +4
(0xf81a0aa2, 0xf81a6a54).

| ISI | Handler | Action |
|---|---|---|
| 1C/2E | 0xf81af10a | Cache A/B, update state, always send internal (-1, 0x601) with mode and zero status |
| 1C/2F | 0xf81af2c6 | Cache A/B, update state, send (-1, 0x47) only if the filter passes |
| 1C/32 | 0xf81af22a | Reuse cached A/B, reconsider state only if subblock 1 exists and its first word intersects 0x0880, then apply the same filter |

At 0xf81af0a4 state +0x2c becomes 0 for either byte FF or the pair FD FD.
Otherwise it starts at 2. Let M and V be the two words, zero when absent
on 2E/2F. State becomes 1 if either masked bit (0x0080 or 0x0800) is
absent from V while present in M, or both are present in M. The filter
passes a transition into or out of 2. FD FD forces publication even when
unchanged. A change between two ordinary connected pairs stays in 2.
FE FE also reaches 2 with zero words despite converting to mode 0.

Mode conversion at 0xf81af022 uses tables at 0xf81af044 and 0xf81af068.
Read the rows in order. All field values are hex. This describes the
decoder's outputs, not a catalog of physically valid Nokia accessories.

| Condition | Mode |
|---|---|
| State 1 | 0 |
| B = FD | 1 |
| B = FE or FF | 0 |
| A = 00 | 2 for B = 01, 4 for 02 or 10, otherwise 0 |
| A = 01 | 3 for B = 02, otherwise 2 |
| A = 02 | 5 for B other than 02, 2 for 02 |
| A = 05 | 2 for B = 00, otherwise 0 |
| A = FD | 1 |
| Other | 0 |

A second NokiaDSY subscriber at 0xf81b2962 tests exactly **07 01** in
0xf81b28de and 0xf81b2856. It stores a Boolean and can emit 0x1000001f
when its +0x44 field is 2. Do not assign this pair to a cable by analogy.

### From NokiaDSY to clients

CommonDSY 0xf90b53a6 matches both message fields and optionally the
transaction. NokiaDSY registers for (-1, 0x47) at 0xf81ae7de. Its relay
at 0xf81aeca8 → 0xf81aeb48 → 0xf81aea74 accepts a four-byte value or
an eight-byte value/status pair with zero status. It sends the mode as
four bytes under (0, 0x10000028). The 0x601 reply takes a different path
at 0xf81aebca. Transaction role 5 returns 0x85 and can substitute a cached
mode for zero. Role 6 forwards the mode event. A separate input at
0xf81aead8 caches modes, forwards 6/7 and requests a fresh 0x600 on zero.

CommonDSY registers (0, 0x10000028) at 0xf90b5fc8. The switch at
0xf90b6024 uses index 20 in the table at 0xf90b60a2, reaching 0xf90b6278.
It passes one word to DosSrv ordinal 54 (0xf91166ac), which queues
**event 0x39, size 4** via 0xf911645e for listeners. The CommonDSY
registration for (0, 0x47) has a different first field from (-1, 0x47).

The client query uses DSClient ordinal 15 (0xf911a96c, subsession 105)
and ordinal 86 (0xf911aa68, IPC 0x451 with four bytes of output).
These are useful breakpoints in a normal donor boot.

| Consumer | Observed branch |
|---|---|
| ROFS HeadsetStatus.dll | Code +0x11e queries through DSClient. On success +0x168 tests 2, 3 and 6 as connected. Inspect the decompressed code with `build/hosttools/elf2e32 --e32input=HeadsetStatus.dll --dump=hci`. The extracted ROFS image has this file at 0x9de890, length 876. |
| SysAp.exe | 0xf9974a9c, 0xf9974d54 and 0xf9974f0e group 2, 3, 4 and 5. The branch at 0xf99758da also accepts 7. |
| PhoneEngine.dll | 0xf95ba8b8 calls ordinal 86. The table at 0xf95ba892 maps modes 0 through 7 to 0, 1, 3, 4, 7, 5, 8, 9. |
| bteng.dll | 0xf901230a also queries ordinal 86. |

The XIP and ROFS inventories did not reveal separate AccServer or
AccPolicy binaries. The observed RM-170 interfaces are DOS for mode,
SA for remote control and AudioPolicy for streams. Later Symbian
Accessory Server APIs cannot establish the E50 contract. None of the
client tests above identifies an external microphone or proves icon,
profile or in-call behavior.

## Remote control

SAAccessoryService registers 1C/2F, 1C/32 and 0C/00 at 0xf820b24a.
Its dispatcher at 0xf820b316 also handles 1C/2E. The query at 0xf820b3ea
sends 1C/2D. The handlers at 0xf820b482 and 0xf820b52c treat **FF FF**
and **FE FE** as absent. The indication discards prior key state first.
Other pairs create state at +0x0c, including FD FD. This distinction
matters even where DOS mode conversion yields zero.

For 1C/32, 0xf820b58c searches from byte 12 for subblock 1. The
ISIMESSAGE constructor at 0xf819f944 selects big-endian reads at
0xf819f8fa. M and V are the words above. X and Y are bytes +6 and +7
relative to the subblock. The tests are independent. Several events can
come from one message. SA sends (0x10014, 0x01000001) with four 32-bit
fields. The second field is always 1. Each tuple below gives all four.

| Condition | Tuple | Converted operation |
|---|---|---|
| M bit 0 set, V equals zero | (4,1,1,2) | Core 0x61 PausePlay, click |
| M bit 1 set, V equals zero | (5,1,1,2) | Core 0x45 Stop, click |
| M bit 2 or 3 set | (k,1,2,1) if corresponding V bit set, else (k,1,1,2) | k=2 VolumeUp 0x41, k=3 VolumeDown 0x42, press or release |
| X and Y both have bit 2 or 3 | (k,1,2,4) | k=6 Rewind 0x48, k=7 FastForward 0x49, press and remember hold |
| X bit 0 or 1 set, matching Y bit clear, state present | (k,1,1,3) after hold, else (k,1,1,2) | k=6 or 7 respectively, release seek and clear hold, else click 0x4c or 0x4b |
| M and V both have bit 8 | (9,1,2,2) | Synchronization 0x10205052 operation 1 |
| 0C/00 instead, subblock 1 word +2 = 0x4001 | Byte +4 = 1 gives (8,1,2,4), 0 gives (8,1,1,3) | PoC 0x1020504d down 2 or up 1 at 0xf820b852 |

RemConAdaptation uses SAClient and the bearer observer at 0xf820ac5c.
RemConKeyEventConverter builds 17 entries at 0xf8da9844 from the tuples
at 0xf8da9ee0 through 0xf8da9fe0. Lookup at 0xf8da970a compares all four
words at 0xf8da9808. The tuple for PausePlay is at 0xf8da9f60.
Core UID is 0x10205e60. Operation names follow the Symbian
`remconcoreapi.h` and `RemConExtensionApi.h` headers. The table contains
no CallHandling UID 0x1020504c or SendEnd tuple. Do not copy the newer
Symbian converter's AnswerEnd mapping into this build.

The Simba release mapping uses the derived 1C/32 payload after the message
ID is `00 01 01 08 00 01 00 00 00 00` (reserved byte, count, ID, length,
M, V, X, Y). This targets a single PausePlay click without triggering
NokiaDSY's 0x0880 mask. It is not a phone capture. No proof yet links a
single-button Siemens headset to this control, a hold threshold, or a call
action. Trace the actual recipient in RemConServer and the focused app
before implementing DCD delivery. Check call control independently.

## Audio policy and wiring

The stock audiopolicyserver.dll contains CAccessoryManager (vtable
0xf818de3c), COutputSelectionRulebase (0xf818e060) and CAudioPolicyHwIf
(0xf818ddf8). At 0xf818beaa the manager matches streams via AudioStream
ordinal 106, applies 8 via ordinal 31 and removes a matching list entry.
0xf818b364 and 0xf818b378 call the manager's stream handlers. Output
selection at 0xf8189e7a considers other streams and the request type.
It writes values including 1, 4 and 8 through 0xf818cc3c. These belong
to the audio API. No mapping from these values to PhyWAS types is established.

NokiaDSY 0xf81af868 and 0xf81af8f0 can call AudioServerProxy ordinal 59
with (0,0) or (1,0). At 0xf819056a the proxy issues IPC 0x21 with two
four-byte arguments. AudioServer 0xf83b67da → 0xf83b677c → 0xf83b49f6
reads both. These paths reply under 0x5d and 0x5b respectively. No direct
call from the 2F handler to this IPC was found. Neither AudioServer nor
AudioPolicyServer directly imports DSClient ordinal 86. Keep the link
from mode notification to stock route policy open for a runtime trace.

| SG2 event | Current Simba result |
|---|---|
| 1B mono / 13 stereo | PhyWAS 4 / 5 → ISI 01 01 → DOS 2. Local PlayWired selector 5 is 7 / 8. |
| 5B IHM-100 | PhyWAS 19 → same ISI and mode. PlayWired selector 5 is 19 per the stock EL71 PCM trace. Internal recording remains available. |
| Removal or non-headset profile other than music | FF FF → DOS 0. MDAIF defaults to loudspeaker. An interrupted wired stream requires an explicit restart. |
| DCD low / high | 1B ↔ 5F or 13 ↔ 57, sampled again after 50 ms. An uninterrupted press and release generates one 1C/32 click. |

The charger and VBUS share PM_INT. The BSP case
pmic-d1094xx/interrupt.c test_status_acknowledge shows that reading
IRQ_STATUS_2 alone leaves the charger interrupt pending. PhyWAS also
reads IRQ_STATUS_1 and publishes charger presence on each subscriber
cursor. A charger change triggers another VBUS sample because the
shared line can stay high while the driver reads the two registers.
In the subscription test on EL71 and E71, both readers saw
charger insertion and removal with powered USB attached, followed by
VBUS loss with signature 5D unchanged. This tests connector power
detection only. Battery charging policy remains separate.

See [PhyWAS](baseport/siemens/specific/phywas.cpp),
[MDAIF](baseport/drivers/isi/mdaif.cpp) and [RunScript](baseport/siemens/dsp/audio.cpp).
EL71 v45 0xa06f0f34 decodes the signatures, 0xa06ed774 installs the
IHM-100 label and 0xa0512380 reads selector 5 from byte index 4.
The selector accessor alone cannot identify the cable route.

The Siemens TD Repair Diagram Set R1.0 drawings show EL71 X1510
(PDF page 11) and E71 X1504 (page 12). Both have DCD on pin 6,
GND_MIC on 8, MICEA on 9, STEREO2_OUT on 10, PHANTOM_BUF_OUT on 11
and STEREO1_OUT on 12. R1508 (5.6 kΩ) connects GND_MIC to MICEB.
MICEA and MICEB reach MICP2 and MICN2 via C1075 and C1074 respectively
(EL71 page 6, E71 page 7). MIC1A/B go to MIC1. PASIC stereo nets
appear on pages 9 and 10 respectively. E71 also branches to FM_IN.

### Headset microphone supply

On EL71 page 13 and E71 page 16, VMICP feeds MICBIAS_F through
R1930 (470 Ω). C1930 and C1931 return to GND_MIC. On the connector
pages, MICBIAS_F biases both MICEA and MICEB through 2.2 kΩ resistors.
EL71 uses R1524 for MICEA and R1525 for MICEB. E71 reverses those
designators. R1508 loads the MICEB branch.

The PMB 7870 Design Specification rev. 1.06, pages 540–541, defines
AFE_VTXCTRL. The v45 RecordWrd open for both WiredAcc 7 and 8 sets
DConf2S word 6 to 0x1A30. Bits 12:11 select the nominal 2.2 V VMIC
setting (Vdd 2.5–2.75 V), bits 10:8 select MIC2, bits 6:5 select Talk
and bit 4 enables the +24 dB stage. For MIC1, Record (Action 6, Format 2,
MMiOpt 2) uses 0x1C30 on EL71 at script offset 0x0EBA and 0x142C
on E71 at 0x0BBE. E71 selects 2.0 V and enables the +6 and +12 dB
stages. Both ASP 0 and 2 give these values. See the [capture check](MICROPHONE.md#headset-capture).
The voltage under load at pin 9, transducer polarity, physical channel
order and ExtLSMic completion remain unmeasured.

### ExtLSMic message dispatch

The v45 command executors at EL71 0xa04b33e0 and E71 0xa04ad2bc
post 0x1651 for ExtLSMic(1) and 0x1650 for ExtLSMic(0). The script
suspends. The routing dispatchers at 0xa04b4872 and 0xa04ae4aa
handle these messages. For the ordinary branch (device ID other
than 0x1f), the following handlers run.

| Operation | EL71 | E71 | Conditional message payload byte |
|---|---|---|---|
| Enable | 0xa04b5020 | 0xa04aec58 | 0x35 |
| Disable | 0xa04b5108 | 0xa04aed40 | 0x34 |

Both handlers require a device handle and matching state before
sending the eight-byte message. Each resumes the interpreter with
arguments 0 and 1 even when it sends nothing. EL71 message 0x1646
at 0xa04b50b8 looks up the device via 0xa04caa60, 0xa05436f8 and
0xa0543c2c. A successful lookup installs destination 0x4500 and
message 0x1a32. A failed lookup clears the handle. Device 0x1f has
a separate path, including a timer on disable. The registration ID
is distinct from the script's WiredAcc selector.

For WiredAcc 7, 8 and 19 on both boards, the PCM0 script invocation
in ACCESSORIES.md with -e open -e volume -e close shows ExtLSMic(1)
and ExtLSMic(0), with no WaitMS in that sequence. The E71 hotplug
test interrupts the speaker delay by inserting a headset. Removal
during wired playback exercises the wired close path separately.

### Receiver startup

E71 v45 also runs WaitMS(200) at 0x2DC4 on the receiver path. Decode
open with Action 0, Format 10, MMiOpt 0, SMVoice 0 and SampleChn 0.
ASP 0 and 2 both take the delay. The mixer test reinserts HHS-150,
stops receiver PCM, requests another receiver open and unplugs during
that request. PhyWAS reported removal before the successful F3/33
reply at 212290 us in both E71 runs. The following F3/34 write completed.
EL71 v45 has no WaitMS on this route.
This trace establishes neither the physical microphone bias nor which
devices register a handle on a live phone.

## Checks and limits

From Simba with SIMBA_DONOR set to RM-170 v.07, run sequentially.

```sh
BOARD=siemens-el71 SIMBA_BASE_FULLFLASH=../clean-fullflashes/EL71v45.bin tools/build-hybrid.sh --rm170-wired-test
BOARD=siemens-e71 SIMBA_BASE_FULLFLASH=../clean-fullflashes/E71v45.bin tools/build-hybrid.sh --rm170-wired-test
```

Both QEMU LLE runs printed `Wired regression result 0` and passed the
PASIC and WAV checks. The five stages yielded 32/12/31/33/11 analysis
windows on EL71 and 32/12/31/31/10 on E71. This checks Simba DevSound,
the ISI frames and the emulated outputs. It does not execute the full
donor UI policy or prove physical levels.

Repeated the [script command](ACCESSORIES.md#playback-evidence) with
`-e open -e volume -e add -e remove -e close` for both boards and
WiredAcc 7/8, using Format 10/11 with SMVoice 8 and 4/5 with SMVoice 0.
All 16 combinations decoded all five entries. E71's separate
`-s ASP=2 -e volume` pass issued no AspQuery for these cases, leaving
the query at zero. Used ASP 2 for a cold open per SelectE71Asp.
PCM0 mono/stereo gave MUX5 0x11/0x0c, stereo control 0x22/0x01,
gain path 7 0x28/0x21 and ExtLSMic 1 on both boards. Decoding the
secondary entries in isolation does not prove a live multi-source swap.

### Normal RM-170 runtime trace

On E71, build with tools/build-hybrid.sh --rm170-simba and use the
generated build/audio/test.bin with the stereo headset at boot. In GDB
break at 0xf91166ac and read R1 for event 0x39. At 0xf911aa90 read R0
as the IPC result and dereference the pointer at SP+8 for the mode.
Inserting Music Cable and then stereo with an intervening removal
produced events 2, 0, 2. DSClient returned status 0 and matching values.
An earlier removal during the splash screen also produced 0.
A second run inserted mono before the cable. Both the initial stereo
and subsequent mono press/release reached the stock converter at
0xf8da970a exactly once each with four words 4,1,1,2 at R1.
On EL71, 0xf820b58c and the converter each ran once per gesture.
DosSrv and DSClient agreed on 0 after removal and 2 on mono insertion.
The first EL71 trace ended by SIGTERM after the mono gesture. A repeat
completed with DSClient mode 2 at startup, events 0 and 2 across a
stereo unplug and replug, and one converter hit with Camera in front.

On E71, exit the first-boot prompts and decline the tutorial. With no
SIM, the idle screen showed Offline and the headphone icon on the
right. Insert mono after removing stereo, remove mono, then reinsert
stereo. The icon was present with mono, absent after removal and back
with stereo. The displayed profile remained Offline. DosSrv emitted
0,2,0,2 and the last two DSClient values were 0 then 2. EL71 also
showed Offline, the icon with mono, no icon on removal and the icon
again with stereo. A zero-delay mono to stereo substitution produced
no new signature on EL71. Both profiles have the same RTS and DCD
levels. Only RX differs with TX high. Use a disconnect between them.

With the virtual SIM ready on both v45 boards, boot a fresh RM-170
--rm170-simba image with stereo and run test-accessory-mode.py with
--inspect. Confirm the city, time and date with F1. The first successful
DSClient query returned 2. Removing stereo, inserting mono, removing
mono, inserting stereo and removing stereo produced 0, 2, 0, 2, 0 at
both probes. Decline the tutorial with F2.

On EL71 select Silent in the F5 menu on standby before inserting mono.
On E71 insert mono and then select Silent in the F6 menu. Change directly
to stereo with the default replug delay, then disconnect. Both displays
kept the Silent label. Both showed the headset icon with mono and stereo
and cleared it after removal. The replacement produced modes 0 then 2.
The virtual card was unlocked and GSM remained off. This checks local
profile retention without network registration. The known FaxModem
startup exception recurred independently of the mode changes.

The [Music Player check](ACCESSORIES.md#stock-headset-key-check)
verified delivery while the player had focus on both boards.
The physical headset button, microphone, cable output and connected
GSM calls remain unverified.

### N73 RM-133 runtime trace

Build the [32 MiB N73 hybrid](README.md#nokia-n73-rm-133-32-mib-emulator)
for siemens-el71_32m with the EL71 v45 base. Use only the emulator for
this 128 MiB flash image. The test reads the exported code addresses from
the hybrid and checks the Thumb instructions before tracing register and
stack arguments. The ordinal and instruction layout match the E50 image.

| Probe | RM-170 v07.36 | RM-133 4.0839.42.2.1 |
|---|---|---|
| DosSrv ordinal 54, event 0x39, mode in R1 | 0xf91166ac | 0xf8f0b47c |
| DSClient ordinal 86 return, status in R0, mode via pointer at SP+8 | 0xf911aa90 | 0xf8f0f860 |

On RM-133 the boot log identified HHS-150. Removing stereo and inserting
mono during startup gave DosSrv modes 0 and 2. After SysAp started,
removal, stereo, removal and mono gave 0, 2, 0, 2 at both breakpoints.
DSClient returned success each time. This run showed the invalid SIM
notice after a T=0 SELECT timeout. It establishes the mode protocol
through the stock client, independently of profile and icon rendering.

After the [SIM DMA change](SIM.md#shutdown-after-failed-reactivation),
the same image configuration booted with SIM open 0 pin 0. Confirming
city, time and date led to standby without the invalid SIM notice.
DSClient returned 2 at boot. Both probes reported 0, 2, 0, 2, 0 for
the same automated sequence as RM-170. Decline the tutorial with F2
and choose Silent with F5. Inserting mono, switching directly to stereo
with the default delay and disconnecting produced 2, 0, 2, 0. The icon
appeared with each headset and cleared on removal. Silent remained
selected throughout. The FaxModem exception also occurred on this build.
This check covers local accessory mode and UI only. It does not establish
RM-133 audio or call compatibility.
