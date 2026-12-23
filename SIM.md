# SIM support for Symbian S60 in emulation

Scope: Simba at `f8e736b`, E50 RM-170 v07.36 userspace, PMB8876, 16 MiB RAM and 64 MiB NOR, 2026-12-16. Validate SIM services only in the emulator with GSM off, using the original S60 clients, focused ISI tests and disposable virtual cards. The baseline measurements below precede the fixes.

**Dynamic flags.** The handler uses the SIM server state checks. The card layer attempts DF Orange and restores DF GSM after a successful directory change. The original E50 NOKIATSY.DLL dispatch at 0xf81bee24 calls 0xf81be35a. On status 01 it reads the first byte of ISIMSG field 80, whose descriptor at 0xf81a2ed6 and 0xf81a2fd4 spans four bytes at frame offset 12. The default virtual card lacks the file. With the optional 3F00/7F40/6F9F storage entry, the cphs guest received 01 00 00 00 for A5 after cphswrite and a restart. The als guest received 00 00 00 00 for A4 (cphs_fixture.py --auxiliary). Both opened the card and read IMSI after switching back to GSM. Unknown service FF and excess payload returned F0 01 29 before the valid auxiliary read. The sim guest checks the short request. These tests cover the ISI interface. The startup, SIM and PIN guest regressions passed with disconnected, unavailable and locked replies respectively.

The ATR probe now uses the 1 MHz STM and the first-byte and inter-byte limits from the PMB8876 BSP card test. The delayed and interrupted ATR profiles below ran in emulation. The virtual-card stall was isolated to GetLockInfo as described below.

## What counts as complete

| Milestone | Exit condition | Current evidence |
| --- | --- | --- |
| E50 startup, stage 5 | No card, usable card and PIN-required card reach the appropriate prompt, standby and Menu. A missing optional service completes promptly. Startup does not depend on a telephony timeout. | All three paths previously reached Menu in emulation. Both minute-long startup waits were removed in emulator traces. The remaining observed timeout on the CPHS and default profiles was packet attach mode (43002). |
| Everyday GSM SIM use | Symbian reports consistent identity, service availability, security state, contacts, SMS storage and supported SIM settings across restart and card replacement. | ADN import, FDN and MSISDN reads, GSM service queries, PIN1 verification and EF_SMS and EF_SMSP updates in emulation. |
| SIM Toolkit | The original S60 client can open the SIM menu, process supported proactive commands and refresh changed files. | Menu, Info and REFRESH modes 00 through 04 verified with the virtual card and S60. Reset with PIN reached the S60 PIN prompt and reopened the menu after verification. |

The current card contract is a direct-convention GSM SIM using T=0 at the default rate. Record unsupported cards explicitly. USIM application selection, other transport protocols and hot swap need separate capability decisions.

## Stage 5 closeout

The original E50 emulator checklist is complete with GSM off. The remaining
roadmap item belongs to the owner on a physical EL71 with a direct-convention
T=0 GSM SIM. Check supply sequencing, ATR, the provider name from a real card
and standby before network registration.

The emulator evidence covers the following paths.

| Check | Evidence |
| --- | --- |
| Card transport | PMB8876 clock, PASIC supply, ATR, T=0 and TX/RX DMA. Timeout and reactivation cases are recorded below. |
| ISI and card state | Status, security, ready indications, PIN1, IMSI, language, service table and optional SPN. |
| Original S60 clients | Offline without a SIM and standby and Menu with PIN disabled or enabled. GetALSLine completed in 6 ms and Telephone in 15 ms in the separate traces below. |

The extended service tests below cover virtual card replacement between boots,
contacts, SMS storage, PIN recovery and Toolkit. ALS writes persisted across
restart in guest tests. The S60 settings switch itself was not exercised.
The original voicemail notification behavior is preserved.

No failure of a required S60 flow has been traced to D4 or E4/E6. Keep these
protocol findings as reference until a reproducible failure links them to a
required flow. Packet attach, network registration and incoming radio traffic
belong to the network stage.

## Where the work belongs

1. S60 services call ETel. The original Nokia TSY and DOS components use ISC channels. [ISC](baseport/drivers/isi/isc.cpp) and the [ISI router](baseport/drivers/isi/isi.cpp) handle delivery, client capabilities, subscriptions, transaction IDs and endpoint lifetime.
2. [SIM and security](baseport/drivers/isi/sim.cpp) translate PN_SIM and PN_SECURITY into card state, requests, replies and indications. [Phone info](baseport/drivers/isi/phoneinfo.cpp) owns the product profile. Keep SIM state independent of [network state](baseport/drivers/isi/network.cpp).
3. [TSimCard](baseport/drivers/isi/simcard.cpp) owns GSM file selection, APDU results and card data. [DPmb8876Sim](baseport/pmb8876/specific/pmb8876_sim.cpp) owns reset, ATR, T=0 and DMA channel 0. The board controls the supply through PASIC. Keep ISI after DMA and PASIC in ROM initialization.
4. The emulator supplies the card. Its virtual files and commands exercise the guest driver. They do not define what Nokia TSY expects. Keep S60 policy in Simba.

## Startup findings and order of work

### 1. Complete GetALSLine without waiting for ETel to time out

ALS is Alternate Line Service. IPC numbers here are decimal. ISI bytes and file IDs are hexadecimal. In [Simba frames](baseport/drivers/isi/isi.h) resource, transaction and message are at offsets 3, 8 and 9. Payload starts at 10. Transaction 06 and channel 7 below identify one observation only.

Emulator with a v45 base image, freshly built C: on both runs, GSM off, no SD, no SIM. Same timer settings and instrumentation. Each kernel tick is 3 ms.

| Event | Baseline tick | One diagnostic change |
| --- | ---: | ---: |
| DosServer sends ETel 20026, EMobilePhoneGetALSLine | 6630 | 6630 |
| PN_SIM 09, request 29, payload 35 00 | 6631 | 6631 |
| Reply at tick 6632, message followed by payload prefix | F0 01 29 | 2A 35 06 |
| Next IPC on the same DosServer slot | 26334 | 6633 |
| Gap between sends | 59.112 s | 0.009 s |
| Later Telephone IPC 1000036 | 30334 | 14001 |

The later milestone advanced by 48.999 s. Startup work overlaps the wait. Neither gap measures time to a complete desktop. The trace captured sends and routed frames, so the gap is a proxy for synchronous completion.

Implementation checklist for [KSimRequests](baseport/drivers/isi/sim.cpp):

- [x] Match 29/35 with exactly two payload bytes and preserve the transaction in 2A. The sim and als guests cover short and long requests, an unknown service and nonzero padding.
- [x] Verify 2A/35 at the ISI boundary. The startup, refreshfailed, simpin, blocked, unrecoverable and sim guests cover disconnected (06), rejected (07), PIN required (02), PIN blocked (22), exhausted PUK (23) and missing data (24).
- [x] Verify the RM-170 response field in the original TSY. Exercise both lines and missing flags with a subsequent GSM file read. At 0xf81be3ac the TSY maps wire 01 to ETel value 0 and 00 to value 1.
- [x] Keep PN_PHONE_INFO 1B/02 independent. The cphswrite guest checks the same disabled product flag with the auxiliary line selected and after switching to primary.
- [x] Query the auxiliary line before card status and check the same request after loss of the card in the same refreshabsent build.
- [x] Verify both request orderings in the original E50 clients, including prefetch before DosServer asks for the line.

RM-170 RAP3 dispatch entry 30DDD0 selects constructor 2DDC08. The
selector at 2DDB30 and read handler at 2DDB4C ignore request byte 3.
In Unicorn with mocked file reads, all 256 trailing values for each of
A4 and A5 produced the same line bit for that file. Only the transaction
and service bytes were read by these routines. This verifies padding
behavior for 35 only. Simba still checks the request length.

#### DosServer request ordering

The same diagnostic RM-170 v07.36 hybrid at `52c5b2f` booted from the
same initialized C: snapshot for each row, with GSM off and no SD.
Temporary probes recorded DSession::Send, the ARM MessageComplete path
in cipc.cia and the ISI router's Route and Deliver calls. The client
and message slot matched across each send and completion. Values below
are kernel ticks since boot except for the hexadecimal 2A/35 status.

| Card | IPC 1000019 send → complete | IPC 20026 send → complete | 29/35 request → reply | Status |
| --- | --- | --- | --- | --- |
| Absent | 4759 → 4761 | 4763 → 4765 | 4764 → 4765 | 06 |
| Auxiliary line (cphs_fixture.py --auxiliary) | 4981 → 5024 | 5025 → 5027 | 5023 → 5023 | 01 |
| Default virtual SIM without dynamic flags | 4674 → 4717 | 4718 → 4720 | 4716 → 4716 | 24 |

Without a card the line request followed DosServer's 20026. Both
card-present boots fetched the line before 1000019 completed. The
exchange used channel 7 and transaction 06 in all three runs. Both
IPCs completed with result 0. GetALSLine took two ticks (6 ms) in
each run, including when no line data was available. This measures
IPC completion only. The probes were removed after the experiment.

#### SetALSLine

RM-170 NOKIATSY.DLL at 0xf81bef74 calls 0xf81be29a with service 36.
The six bytes for message 29 are `36 00 line 01 00 00`. Primary uses 01 and auxiliary 00.
The handler at 0xf81be3ee reports a failure only for status FB. Any other status publishes
the requested line, even if a generic SIM status would mean an error. For a recognized write
the server therefore returns `2A 36 01` on success and `2A 36 FB` on failure.
This is based on the client code. A modem trace has not confirmed the reply padding.

The write requires WriteDeviceData. The card layer changes only bit 0, keeps the remaining
bits of the cached byte and restores DF GSM after selecting DF Orange. The product profile
is unchanged. On the disposable --before-update profile the cphswrite guest rejected a bad
field, switched auxiliary to primary, back to auxiliary and finally to primary. The cphs
guest read primary after restart and the storage check confirmed A4 became A5. The als
guest without WriteDeviceData received KErrPermissionDenied on a valid write.
The S60 settings UI switch remains untested.

### 2. Isolate the virtual-card stall

With initialized C:, virtual SIM and the diagnostic 29/35 handler, 2A 35 24 arrived at tick 4788. DosServer issued 20026 at 4799 and its next IPC at 4801. Telephone sent 1000019 at 7798. The next observed phone-info 1B/02 was at 27334, followed by Telephone 20026 at 27335 on the same slot. The gap was **58.611 s**. An ARM IPC completion trace isolated the blocking operation.

In the control run Autolock 22006 was pending from tick 7623 to 27334 and finished with KErrTimedOut. Telephone 1000019 waited from 7850 to 27336 (58.458 s). With a specific SEC_CODE_STATE_FAIL_RESP for the unsupported lock query, Autolock completed with KErrGeneral at 7626 and Telephone completed successfully at 7853 (9 ms each). The Offline confirmation was visible at STM 35.59 s. Standby and Menu worked after the prompt. No ETel timer changed. SMS 23026 had a separate cancellation at 60 s in the control run.

#### IPC acceptance and ISI dispatch

On 1ca63a5 both RM-170 boots started from the same initialized C: image with the virtual SIM,
GSM off and unchanged timers. Only the response to the 23-byte 08/01 request starting with
06 04 differed. Times are guest ticks (3 ms each). The table follows the first Telephone
1000019 on slot 65f16a80. Autolock 22006 used slot 65f30000.

| Event | Stock 03 FF 00 | Control F0 01 01 |
| --- | ---: | ---: |
| Autolock send / server accept | 7103 / 7104 | 7103 / 7104 |
| Channel 7, transaction 7, 08/01 request / reply | 7236 / 7236 | 7236 / 7236 |
| Autolock completion | 7237 (-2) | 27001 (-33) |
| Telephone send / server accept | 7733 / 7735 | 7825 / 7826 |
| Channel 7, transaction 0, 1B/02 request / 1B/03 reply | 7737 / 7737 | 27002 / 27003 |
| Telephone completion | 7738 (0) | 27004 (0) |
| Telephone send to completion | 15 ms | 57,537 ms |

In the control, 57,528 ms elapsed between server acceptance and the product profile request.
The request left one tick after Autolock timed out. The reply took one tick or less in both
runs. This locates the wait before ISI dispatch. The trace did not inspect the internal TSY queue.

The card keeps CHV1 enablement separate from verification pending. Selector 02 reports enablement even after verification. The E50 handler at 0xf81c077e dispatches replies 02 and 03 and reads the first payload byte. For unsupported selectors FF is a local unknown cause that maps to a general error on this TSY. Its standardized meaning is unverified.

| Observed request | Interpretation and required check |
| --- | --- |
| 08/01, payload starts 06 04, 13 bytes | Autolock 22006 GetLockInfo. Decode selector 06, query 04 and both 02/03 reply layouts in E50. Selector 06 is outside the PIN/PUK IDs 02–05 in oFono. The failure reply completes the query without claiming the lock is disabled. The exact lock identity still needs verification. |
| 09/DC services 11 and 0F | Phonebook config, selection and read. The second DD byte counts subblocks. A diagnostic DD 11 24 incorrectly advertised 36 subblocks. See SIM contacts. |
| 09/19 service 2F | READ_HPLMN now returns 1A with the home identity derived from EF_IMSI and EF_AD. |
| 09/BC service 01 | EF_SMS capacity, followed by service 02 record reads. See SIM message store. |
| 09/D4 01, 09/E4 01 | D4 receives F0. E4 service 01 receives E5 with status 1C. See [D4 and E4 startup requests](#d4-and-e4-startup-requests) for the observed frames and donor checks. Their effect on startup is unproven. |
| 02/06 and 02/18 | Separate PN_SMS resource. ETel 23026 sets the outgoing SMS bearer. ETel 23026 now completes in 1–2 ticks on RM-170. See SMS routing below. |

- [x] Match ETel send, server acceptance and completion by client, slot and function. Compare the synchronous Telephone wait with outgoing ISI traffic separately from notifications.
- [x] Repeat with only the Autolock reply changed under identical startup conditions. Keep CTelServer timers unchanged and trace only IPC and ISI metadata. Never log PINs, PUKs, raw subscriber identities, message contents or full APDUs.

### 3. Remove the independent no-card probe delay

[SimStart](baseport/drivers/isi/sim.cpp) opens the card synchronously before the file server starts. After power sequencing the baseline driver polled for ATR using 1000 attempts. Observed supervisor activations were 6 ms apart, so 999 waits cost about 5.99 s. This occurs before the ALS query.

- [x] Measure reset release to first and final ATR interrupts separately. Preserve power and reset sequencing and use elapsed guest time.
- [x] Compare the BSP deadlines with the card clock and the applicable specification.
- [x] Verify when the first card state becomes visible and distinguish no response, failed activation, PIN required, blocked and ready at the ISI boundary.
- [x] Check partial ATR and a late card response in the guest, parity and overflow in the host test, and DMA and supply shutdown in the register trace.
- [x] Check shutdown with pending SIM interrupts and reopen the card.
- [x] Check the command timeout and DMA cancellation during an active EF_SMS read independently of ATR reception.

Temporary STM readings immediately before releasing reset, inside the
receive interrupt and after WaitForAtr gave the following results in µs.
The diagnostic code was removed after measurement.

| Virtual delay | First byte | Final byte | Wait returned |
| --- | --- | --- | --- |
| 3680 | 5056 | 7803 | 12002 |
| 850000 | 851376 | 854123 | 858002 |
| 1200000 | none | none | 1002002 (timeout) |

The toolkit kernel test expects a working card and returned -1 after the
timeout, causing the diagnostic extension boot to fault. The separate
startup guest passed on that same delay with the ordinary ISI driver.
These are guest measurements, not card timing requirements.

### First observable SIM state

[SimStart](baseport/drivers/isi/sim.cpp) waits for TSimCard::Open before registering
the SIM and security services. The [router](baseport/drivers/isi/isi.cpp) installs
the ISC devices afterwards. A client cannot query the initial probe in progress.
The sim guest with `gsm-sim.atr-delay-us=850000` received a present card and the
ready indication. A failed transfer in an established session follows the separate
[transport recovery path](#transport-recovery-without-a-toolkit-reset).

| Initial condition | Guest | Open result | PIN status (09/0A service 97) | Security state (08/12) |
| --- | --- | --- | --- | --- |
| No ATR | startup | -1 | 06 | 05 13 |
| Malformed TS (00) | rejected | -20 | 07 | 1E 13 |
| Unsupported inverse convention (3F) | rejected | -5 | 07 | 1E 13 |
| Missing TA1 (3B10) | rejected | -33 | 07 | 1E 13 |
| PIN1 required | simpin | 0 | 02 | 02 13 |
| PUK1 required | blocked | 0 | 22 | 03 13 |
| PUK1 exhausted | unrecoverable | 0 | 23 | 1A 13 |
| Ready after PIN verification | simpin | 0 | 20 | 05 13 |

Build [rejected.mmp](baseport/drivers/isi/test/rejected.mmp) and replace eshell.exe
with isirejectedtest.exe in the ISI TextShell ROM. Use a fresh virtual card and one
of `-global gsm-sim.atr=00`, `-global gsm-sim.atr=3F` or `-global gsm-sim.atr=3B10`
on the first activation. All three returned `ISI rejected SIM regression result 0`.
The guest subscribes before querying card status so an unexpected ready indication
would displace the next reply. It also checks the PIN enablement query and ALS read.
With `gsm-sim.atr=none` the same guest failed at step 1 as expected, while startup
accepted the disconnected status. The security state alone cannot distinguish
a missing card from a ready one.

### ATR deadlines on the emulated EL71

[Pmb8876StartPll](baseport/pmb8876/bootstrap/pmb8876_init.cpp) selects half the 104 MHz PLL
for FPI1. The emulator supplies that 52 MHz clock to SIM. [Activate](baseport/pmb8876/specific/pmb8876_sim.cpp)
sets RMC to 4 and the model divides by another 4 for the card clock, giving 3.25 MHz.
At the initial rate of 372 clocks per etu, a 12 etu character takes 1.374 ms.
This agrees with the 2.747 ms between the first and third interrupts above.
See [ETSI TS 151 011 V4.2.0, clauses 5.7–5.8](https://www.etsi.org/deliver/etsi_ts/151000_151099/151011/04.02.00_60/ts_151011v040200p.pdf#page=20).

[ETSI TS 102 230-1 V17.0.0, clauses 5.1.5.6 and 5.1.5.9](https://www.etsi.org/deliver/etsi_ts/102200_102299/10223001/17.00.00_60/ts_10223001v170000p.pdf#page=40)
gives two useful UICC terminal checks. They cover different phases of activation.

| Phase | Reference at 3.25 MHz | WaitForAtr |
| --- | --- | --- |
| No ATR after reset release | At least 40,000 clocks before deactivation (12.308 ms) | 1,000 ms until the first received byte |
| TS to format character T0 | Up to 9,600 initial etu (1,098.831 ms) | 1,098,831 µs after observing TS alone |

The first limit is a minimum wait before deactivation. The driver sees a completed
character through an interrupt, then samples the count on wakeup. Using 12.308 ms
as a hard receive deadline would omit character time. The existing 850 ms reactivation
case also depends on the longer allowance. The SIM guest passed with
`-global gsm-sim.atr-delay-us=12308` and the startup guest passed with `-global gsm-sim.atr=none`.

The previous 100 ms gap limit rejected a delayed T0. The [ATR timer](baseport/pmb8876/specific/sim_atr.h)
now allows 9,600 × 372 clocks rounded up to whole microseconds while only TS has arrived.
After T0 the existing 100 ms gap limit still applies. These values assume the emulated EL71
clock path. The virtual card delay shifts the entire ATR, so the guest tests do not exercise
a delayed T0 in isolation.

The [host regression](tools/test-sim-atr.cpp) supplies byte counts and STM timestamps directly.
It covers no response, a delayed T0, a missing T0 across timer wrap and a missing byte after T0.

```sh
g++ -std=c++11 -Wall -Wextra -Werror tools/test-sim-atr.cpp -o build/test-sim-atr
build/test-sim-atr
```

### Receive errors at the ATR deadline

After masking and disabling the receive interrupt, the driver checks the final SIM_STAT
and byte count. A parity error, hardware overrun or count beyond the receive buffer
returns KErrCorrupt even if the last poll timed out. A clean timeout with zero bytes
returns KErrNotFound. A partial response retains KErrTimedOut. If the wait returned KErrBadPower, that result takes priority.

The host regression supplies the final status bits directly. The virtual SIM does not
inject parity faults. In the emulator, refreshfailed with 3B10 and refreshabsent with a
1,200,000 µs delay checked rejection and disconnection respectively. The transport guest
reopened the card and read records after a dropped write response. This exercises reuse
of the DMA channel. The driver allocates that channel only after a successful ATR.
On failed activation the card layer deletes the driver, which unbinds the interrupt
and requests supply shutdown. The tests do not measure the supply voltage.

### T=0 DMA request order

Enable SIM_DMAE before writing SIM_INS, then write SIM_P3 and queue
the transfers. Clear DMAE before cancelling the channel on every exit.
In the BSP sim-card-dma-start fixture on EL71, enabling it after INS
can lose the first request. With the virtual SIM the old order stalled
SELECT with STAT 1 and one DMA transfer pending. The shutdown checker
requires DMA enabled at each instruction including SELECT and GET RESPONSE.

### Shutdown after failed reactivation

Use the [reactivation failure fixtures](#reactivation-failures) with synthetic data only.
For the current gsm-sim device, use the refreshfailed guest with
--sim-storage build/simcheck-sms.json, --qemu-monitor stdio and
-global gsm-sim.refresh-menu=on. After the serial log shows SIM: open 0
pin 0, send qom-set SIM_CARD atr 3B10 before the guest requests REFRESH.
The current device accepts the ATR string at runtime and lacks atr-skip.
With this procedure EL71 and E71 both returned ISI REFRESH regression
result 0 and passed tools/test-sim-shutdown.py after the DMA change.

The following older runs used an emulator with atr-skip support.
Run refreshfailed with `gsm-sim.atr=3B10` and refreshabsent with
`gsm-sim.atr-delay-us=1200000`. Add `--trace-io PMIC,SIM --trace-time` before
the emulator argument separator and capture the emulator trace in `build/simcheck-emu.log`.
Keep the guest serial output separate. After each guest reports
`ISI REFRESH regression result 0`, check its trace before starting the next run.

```sh
python3 tools/test-sim-shutdown.py build/simcheck-emu.log
```

Both traces showed PMIC register 06 changing from 0D to 1D and back twice.
The [board driver](baseport/siemens/specific/board_sim.cpp) uses supply 9,
labelled VSIMREGA_EN (bit 4). The other supply bits stayed unchanged.
Before each falling edge SIM_CON, SIM_IMSC, SIM_IRQEN and SIM_DMAE were zero.
Only the first activation enabled DMA. In the delayed case the second reset was
released at 7.379 s and the supply bit cleared at 8.381 s of guest time.
The guest checked again 350 ms later, past the configured 1.2 s response delay.
This checks shutdown in the model. It does not force an already pending interrupt
or measure the physical rail.

### Closing a card with pending interrupts

Build [simirq.mmp](baseport/siemens/test/simirq.mmp) with
`python3 tools/mmpbuild.py build -I baseport/siemens baseport/siemens/test/simirq.mmp`.
Use a TextShell ROM with system.oby and load the extension in place of isi.dll
at priority 0x09880001. Boot with the default virtual SIM and PIN off.

```text
extension[0x09880001]= build/epoc32/release/armv5/urel/_sg2_simirqtest.dll \sys\bin\simirqtest.dll
```

The [guest](baseport/siemens/test/simirq.cpp) opens the card and sets OK and ERR through SIM_ISR.
It unmasks OK at the peripheral while the VIC line remains disabled after ATR reception.
Before close, SIM_RIS read 05 and SIM_MIS read 04. After close, SIM_RIS read 00.
The guest checks the controller, DMA and interrupt enables before reopening the card.
The second open binds the interrupt again, receives a new ATR and selects the GSM directory.

Expected output is `SIM IRQ regression result 0`. Omitting the SIM_ICR write in
the driver destructor in a diagnostic build produced result 3 for a pending event
after close. Restoring the write returned 0. No command was in flight during this first close.

### Command timeout with receive DMA in progress

The second part of simirq uses a fresh virtual SIM with 20 erased EF_SMS records.
During READ RECORD 1, kernel timers sample DMA channel 0 at 30 and 75 ms.
Both callbacks require an active transfer from SIM_RXB. The second clears UARTON.
The destination must advance between samples by less than one record. The test
requires KErrTimedOut, an empty output descriptor, disabled DMA requests, an idle
channel and no outstanding terminal count or error status. After reopening, the
guest reads the same record and checks all 176 bytes against 00 followed by 175 FF.

With and without SIM and DMAC tracing, the destination advanced 33 bytes between
samples. ReadRecord returned -33 after 5,995,599 µs of guest time including cleanup.
Kern::PollingWait uses up to 1,000 polls with 999 intervening sleeps. The trace
showed channel 0 still enabled just before cancellation, followed by writes to
DMAC_CH_CONFIG0, DMAC_TC_CLEAR and DMAC_ERR_CLEAR. The measured duration is
diagnostic. It does not define a protocol deadline.

## Read-only PIN status

RM-170 NOKIATSY sends PN_SIM 09 with 97 00 at f81bf28c. The 0A handler at
f81bfd86 distinguishes a pending verification (02), no outstanding PIN (20)
and blocked states (22 and 23). For 97 20 it clears the flag at object
offset 44. A virtual card boot recorded 97 20 and the subsequent PN_SECURITY
01 query 01 04 at tick 12031. The 97 query is separate from PN_SECURITY
01 with 02 04, which reports whether PIN1 is enabled. After verification
the former returns 20 while the latter still reports enabled.

In the RM-170 RAP3 NOR image, dispatch entry 30DD30 selects the
constructor at 2DBF08. The 09/97 handler at 2DBED4 calls 2D3800
and stores the result in byte 3 of a four-byte response. Without
a PIN object 2D3800 returns 20. Otherwise 2D4140 reads the state byte
at object offset 16. In Unicorn, supplying 02, 20, 22 and 23 as
object states produced those values unchanged. This verifies the
query path only. The test did not derive PIN states from a real card.

DF GSM SELECT response bytes 19 and 20 (one-based) describe CHV1 and
UNBLOCK CHV1. See [GSM 11.11 section 9.2.1](https://www.etsi.org/deliver/etsi_ts/100900_100999/100977/08.14.00_60/ts_100977v081400p.pdf#page=42).
The low nibble holds remaining attempts. Treat a zero unblock counter as
exhausted only when the status is present and initialized. If PIN1 is
blocked and the unblock counter is exhausted, the modem reports PN_SIM
23 and PN_SECURITY 1A (SIM rejected). Otherwise the blocked replies are
22 and 03 (PUK required). The security cause for an exhausted card is a
model choice. No code is submitted by these queries.

On the ordinary E50 hybrid with initialized C: and GSM off, the blocked
fixture displayed "PIN code blocked. Enter PUK code" after declining Offline
at STM 39 s. The prompt remained visible at 49 and 62 s. The unrecoverable
fixture displayed "SIM card rejected" at 44 and 55 s without input. Both
virtual storage files were byte-identical after shutdown.

## PIN1 recovery

The RM-170 security dialog sends PN_SECURITY 07 with selector 03 and two
11-byte fields. A length-only trace recorded eight digits in the first
field and four in the second. The ISI handler requires WriteDeviceData,
an attached session and a pending PUK request. An absent or uninitialized
unblock counter does not establish permanent rejection. This implementation
declines recovery without a known counter.

The card layer checks both fields locally and sends one UNBLOCK CHV1
command with the PUK followed by the replacement PIN. It clears the
temporary buffer after the command. No automatic retry follows an error.
After success the server reads protected files before publishing readiness.
Subscriber history waits while PIN1 or PUK1 verification can still succeed.

The disposable recovery fixture starts with a single unblock attempt.
A short replacement PIN and a short PUK each return 09 03 01. The IMSI
remains locked until a valid request produces 08, the security and SIM
indications, and the expected IMSI. The virtual card persisted three PIN
attempts and ten unblock attempts, with CHV2 unchanged. The S60 dialog
showed "PIN code changed" after confirmation of the replacement PIN.
After a cold boot with the same virtual storage, S60 requested PIN1,
showed "Code accepted" for the new PIN and reached standby.

## PIN1 settings

In Tools > Settings > Security > Phone and SIM, the RM-170 client changes
the PIN with PN_SECURITY 04, selector 02 and two 11-byte fields. It sets
the PIN request with 01, selector 02, action 00 or 01 and one 11-byte field.
Action 04 remains a query. Mutations require WriteDeviceData and an attached
session. The card validates the current and replacement code formats before
issuing a single command. Successful settings operations leave the current
session ready and do not send startup indications.

The change failure handler at f81c0478 maps causes 06, 07 and 08 to errors
with low halves -21, -6 and -22 respectively. The guest checks rejection
before login, local rejection of a malformed replacement, a change to an
eight-digit PIN, disable, enable, both queries and final readiness.
The startup guest checks the capability boundary without a SIM.

On a disposable virtual SIM, S60 showed "PIN code changed" after setting
a four-digit replacement, then "Code accepted" for each change of the
request switch. The displayed On/Off setting and persisted CHV1 state
matched after each operation. The retry count stayed at three. This settings check used the correct current code on a virtual SIM.

## PIN2 and PUK2

DF GSM response bytes 21 and 22 (one-based) describe CHV2 and its unblock
counter. The card layer tracks those separately from CHV1. PN_SECURITY
04 with selector 04 changes PIN2. Request 07 verifies PIN2 with selector
04 or uses PUK2 and a replacement PIN2 with selector 05. Both operations
use CHV reference 02 and require an initialized CHV2 and a ready SIM.
The card layer rejects missing unblock status and validates both fields
before submission. Neither PIN2 verification nor recovery sends the
security startup indication or reopens the subscriber files.

The RM-170 Settings client checks PN_SECURITY 01 with 04 04 before
requesting a change. For initialized PIN2 with recovery available, return
the enabled setting and report a block on the change request itself.
A blocked change returns 06 08 00 locally. The original secui.dll then
dispatches EPuk2Required. Returning a failure from the setting query
instead produces "PIN2 code rejected" and ends the dialog. Reserve that
failure for a blocked card without an available unblock counter.

Both normal PIN2 change and PUK2 recovery through Phone and SIM showed
"PIN2 code changed" and persisted the replacement on virtual storage.
Before entering the fixture PUK2, the single remaining attempt was intact.

The pin2 guest starts with PIN1 disabled and a single remaining PUK2
attempt. It checks the PIN2 state query, rejection of a blocked change,
continued IMSI access, a short replacement, recovery, change, verification,
and both PIN states. The persisted CHV1 object must be identical and
CHV2 must contain the final replacement and restored counters.

## PIN prompt and emergency number checks

PhoneServer sends ETel 1000062 for each edit of the entry field. With the generic rejection for PN_CALL 28, four checks timed out in sequence (ticks 15151 to 28334), then Securitynotifierappserver issued 23025 at 28336. This explains the delay before the SIM driver received a verification request.

The [call service](baseport/drivers/isi/call.cpp) answers 28 with 29. E50 NOKIATSY uses destination address subblock 03 in both directions (0xf81d05ec and 0xf81d0652). It checks the matched suffix length itself in normal mode. The service uses the built-in sets from [https://www.etsi.org/deliver/etsi_TS/122100_122199/122101/19.03.00_60/ts_122101v190300p.pdf#page=31](https://www.etsi.org/deliver/etsi_TS/122100_122199/122101/19.03.00_60/ts_122101v190300p.pdf#page=31) section 10.1.1 and the GSM SIM's transparent EF_ECC (6FB7) when available. The card layer reads EF_ECC before PIN verification. The default virtual card lacks EF_ECC. The matcher has a separate synthetic BCD fixture. Call setup and network-provided numbers remain unsupported.

With the normal image and a fresh C: the prompt appeared by STM 32.74 s, four masked characters and OK were visible at 40.81 s after 350 ms spaced key presses, and Code accepted was visible within 1.3 s of F1. Standby and Menu worked after setup. The initialized C: repeat also showed Code accepted within 1.3 s of F1 and opened Menu. GSM was off.

## Home network

NOKIATSY.DLL sends 19 2F 00 at 0xf81c2abc and 0xf81ccf8e. Both consumers at 0xf81c3428 and 0xf81cd30e check service 2F and status 01 before reading ISIMSG field 135 (three bytes at offset 12). The MCC and MNC decoders at 0xf81dad72 and 0xf81dadca use PLMN semi-octet order.

In the RM-170 v07.36 RAP3 NOR image the 19/2F constructor at 2DB228
sets the reply size through 2DB1DC. The handler at 2DB216 returns
eight bytes including the transaction byte. The three PLMN octets
are followed by one zero. The 1D/2D constructor at 2D8C0C uses 2D8BBC
for the thirteen-byte IMSI reply. A failed identity read in 2DB1FA
or 2D8BDA returns status 24 and keeps the zero-filled field. No-card
and pending PIN states are handled before these reads in Simba.

The GSM path at 2D108A reads EF_IMSI and checks the entire fourth
byte of EF_AD for 02 or 03. Otherwise 2D0F84 uses a forty-byte MCC
table (persistent group 117, item 19, decimal). Its factory defaults
at 30C9B5 give three MNC digits for 302, 310, 311, 316, 334, 338,
342, 344, 346, 348, 708, 722 and 732. All other MCCs default to two.
Simba uses the factory list. For a six-digit IMSI without an explicit
MNC length, Simba retains two MNC digits to leave one subscriber digit.
This is a Simba validation rule. Custom modem settings are outside this model.

Unicorn ran the donor handlers with synthetic IMSI and EF_AD reads
and simulated persistent storage. The donor allocated and cleared
the reply through 2C659A using a stub allocator. For MCC 310 the PLMN
was 13 70 62 with no fourth byte and 13 F0 62 with explicit 02.
MCC 312 returned 13 F2 62 by default. These checks cover the handler
logic without a physical modem.

[DecodeSimIdentity](baseport/drivers/isi/simidentity.h) checks the nine-byte
EF_IMSI before publishing subscriber information or updating history.
The length counts significant octets after the length byte. The first low
nibble gives type 1 and odd/even parity. Significant digits must be decimal
and every unused nibble must be F. See [https://www.etsi.org/deliver/etsi_ts/100900_100999/100977/08.14.00_60/ts_100977v081400p.pdf](https://www.etsi.org/deliver/etsi_ts/100900_100999/100977/08.14.00_60/ts_100977v081400p.pdf)
section 10.3.2 and [https://www.etsi.org/deliver/etsi_ts/124000_124099/124008/17.09.00_60/ts_124008v170900p.pdf](https://www.etsi.org/deliver/etsi_ts/124000_124099/124008/17.09.00_60/ts_124008v170900p.pdf) section 10.5.1.4.
Simba requires at least one subscriber digit after the MCC and MNC. An invalid
identity rejects the card. The FDN invalidation path skips decoding when
EF_IMSI is inaccessible.

In RM-170 ISIMSG at 0xf81a2f08, field 136 spans the value of frame byte 12
plus one, starting at that same byte. NOKIATSY dispatches 1E at 0xf81bee1a,
validates both nibbles before the last significant byte at 0xf81bed1e and
skips a final high F at 0xf81beda4. The transport still returns all nine
EF_IMSI bytes. The history test checks the exact 12- and 13-digit encodings
with a shared prefix and verifies the previous-subscriber response after
switching between them. The hplmn guest covers bad length, type, parity,
non-decimal digits, invalid padding and the three-digit MNC boundary.
The guest also checks legacy and reserved EF_AD values and an explicit two-digit override.

Before correcting the reply size, on a fresh E50 boot with the virtual 310-267 card and PIN off, channel 7 received five-byte 1A payloads at ticks 4764 and 7105 (transactions 04 and 00). City selection was visible at STM 38.86 s. With PIN enabled S60 reached standby and Menu after verification and setup. Before PN_CALL support the prompt accepted buffered input late. In a separate trace the verify request arrived at tick 25003 after input had finished by STM 41.48 s. The ISI reply followed 396 ms after the request. HPLMN queries preceded verification and no retry was seen through tick 26803. Check when the client refreshes its home identity after unlock. Do not expose protected files early.

## SIM startup queries in RM-170 v07.36

The custom IPC numbers in this build differ from later Symbian releases.
NOKIATSY handles PN_SIM 61 at 0xf81cfe24. Transaction zero completes
1000035 with the indicator setting from EF_AD byte three, bit 0.
Status 30 enables the indicator and 31 disables it. This is the SIM
preference, independent of the current network. The simpin guest
checks verification-required before unlocking and disabled afterwards.

PN_SIM 23/25 asks for SIM cell broadcast topic information. The 24/25
handler at 0xf81d1f8e completes 1000003 with KErrNotFound if status is
not 01. Topic browsing is unavailable. This is independent of the CBMID
download subscription. Both calls previously timed out. On a replacement
virtual SIM the ARM message completion trace recorded 1000035 returning
0 at tick 8167 and 1000003 returning -1 at tick 12514. No ETel timer
changes were needed.

### D4 and E4 startup requests

An RM-170 v07.36 hybrid boot on cd820c6 with initialized C:, GSM off and a default
virtual SIM captured the following PN_SIM requests at DIsiRouter::Route. Length
includes the ten-byte ISI header. The payload column includes trailing padding.

| Transaction | Request | Frame bytes | Payload |
| --- | --- | --- | --- |
| 04 | D4 | 16 | `01 01 00 70 00 00` |
| 06 | E4 | 20 | `01 04 22 00 24 00 03 00 23 00` |

NOKIATSY builds D4 at F81C2A56 with service 01, count 01 and identifier 0070.
The D5 dispatch at F81C3EDE reaches F81C3336. It requires service and status 01,
looks up subblock 0070 and, if found, copies field 214 to object offset 44.
RAP3 NOR dispatch entry 30DCF8 maps D4/D5 to constructor 2D73FE. For service 01
the length check at 2D7358 requires at least four bytes plus twice the count,
starting at the transaction byte. Passing the decoded value 0070 to 2D717E
returned index 12 in table 30D798. Passing 7000 returned FF. The wire bytes
are 00 70. This isolated lookup did not exercise the modem byte-order conversion. Constructor 2E13CE selects a 12-byte subblock. The writer
at 2E1378 sets its status at offset 4 to 01 or 02 based on the result of 2D101C.
The send path at 2D71DC can change the outer status to 4B.

NOKIATSY builds E4 at F81BE0CA. Each selected entry occupies two bytes.
The E5 dispatch at F81BE022 reaches F81BDAB4. For service 01 it completes
IPC 1000666 with zero for status 01 and KErrGeneral otherwise. RAP3 dispatch
entry 30DDE0 maps E4/E5 to constructor 2DFDC6. The service 01 handler at
2DFD5E starts with status 1C and changes it to 01 only if 2D5662 succeeds.
The validator at 2DFD1C requires a nonzero count and enough two-byte entries.
It checks the first byte of each pair against the inclusive range 01–5F.

For the length checks, run the Thumb routines in the SOS+ISASW blocks of
RM170p_0736.C01 mapped at 63100000 plus the NOR offset. Pass the object in R0,
the message pointer at object offset 28, and the 16-bit message size at message
offset -12. For the lookup at 2D717E pass the decoded identifier in R1. Messages begin with transaction and request bytes, excluding the
eight preceding ISI header bytes. Unicorn returned the following results.

| Check | Accepted | Rejected |
| --- | --- | --- |
| D4 at 2D7358 | Captured message, also without its two pad bytes | Missing one identifier byte or count 03 with the captured length |
| E4 at 2DFD1C | Captured message, also with first identifier 01 or 5F | Last byte removed, zero count, first identifier 00 or 60 |

The E4 wrapper at 2D6ACC was also run in Unicorn with registration disabled
(byte 27 of the backend at [[object + 16] + 100] set to zero). The harness
supplied a four-byte allocation at 2C659A, returned client 7 at 278084 and
skipped logging at 295F80, 295F9E and 2E9B50. The header checks at 2D69F8
and 2DFC0C run before list validation. Responses below start at the transaction.

| E4 input | Response |
| --- | --- |
| Captured request, truncated by one pair, zero count or first identifier 00 | `06 E5 01 1C` |
| `06 E4 01` | `06 E5 01 FA` |
| `06 E4` | `06 E5 FA FA` |
| `06 E4 02 00` or `06 E4 02 FF` | `06 E5 02 1C` |
| `06 E4 02` | `06 E5 02 FA` |

Simba implements the unavailable backend replies for registration (01)
and removal (02). Both guest profiles also check the two removal lengths.
D4 still receives F0 while the card data for 0070 remains unknown.

Two RM-170 boots from the same initialized C: with a virtual SIM traced
transaction 06 at the router at tick 4716. The control delivered `F0 01 E4`
and the updated server delivered `E5 01 1C` (message and first two payload
bytes). This verifies ISI delivery only. The trace did not show a matching
ETel completion for 1000666. The sim and simodd guests check the complete
startup reply and both short headers.

### E4 client lists in RAP3

With backend byte 27 set to one, the same Unicorn probe used synthetic
client IDs 7 and 8, a scratch allocator and no-op release functions.
Both clients registered the startup list and received `E5 01 01`.
Removing the last pair from client 7's request without changing its count
returned `E5 01 1C` and preserved both lists. A valid replacement with
one pair `03 01` changed only client 7. The list head is at backend offset 4.
Each node holds the next pointer at 4, a copy of the pairs through a pointer
at 12, the count at 27 and a 16-bit client ID at 28.

Service 02 at 2DFCE2 calls 2D56A8. Sending `E4 02 00` twice for client 8
returned `E5 02 01` both times and left client 7 intact. Removing client 7
then emptied the list. These results cover explicit removal only.

The constructor at 2D5FD2 selects 87 static entries at 30D574. With no
dynamic entries, 2D5C98 expands the first byte of each startup pair as
follows and carries the second byte into each match record.

| Selector | Internal IDs |
| --- | --- |
| 22 | 0BBE, 0BBF |
| 24 | 0BC2, 0BC3 |
| 03 | 0132 |
| 23 | 0000 |

Passing those six IDs followed by 3412 to 2D5D2A with the original client
list produced six matches at node offset 20, zero at offset 16 and state 3
at offset 26. The probe stopped before any notification delivery. The IDs
are internal to RAP3. Their mapping to card files remains open.

### E6 notifications and E4 acknowledgements

NOKIATSY dispatches E6 to F81BD9D4 at F81BE026. RAP3 constructs E6 at
2E6CD6. Its writer at 2E6C76 sends to the client ID on resource 09.
The conversion at 2E6C18 maps internal IDs back to selectors and drops
duplicates in first occurrence order.

The following Unicorn runs extended the list probe above. Call 2D5D2A
with the same seven IDs, then 2D5E58 on the client node. Capture R0
(destination) and the message at R3 on entry to 275104, substituting
a scratch buffer at 2760EE. Bytes start at the transaction and omit padding.

| Client and setup | Observed message |
| --- | --- |
| 7, startup list | `00 E6 08 04 22 24 03 23` |
| 8, change pair 03 00 to 03 01 | `00 E6 07 01 03` during matching |
| 8, after accepting via 2D5E28 | `00 E6 08 04 03 22 24 23` |
| 9, startup list with backend byte 31 set to 1 | `00 E6 08 05 22 24 03 23 04` |

For client 8, calling 2D5E28 with client 7 and service 03 left state 1
unchanged. Client 8 with service 04 set state 4. Service 03 from client 8
set state 2 and allowed the second message. These are isolated node calls.
The full backend controls when each phase runs.

With registration disabled, the E4 probe intercepted the outgoing response
at 2D69AE and skipped buffer release at 2C66C0. Both 2DFC96 (03 and 04)
and 2DFC4E (05 and 06) send E5 with the original service and status 01
before checking backend state. NOKIATSY at F81BE1FA selects 05 for a
zero result and 06 otherwise. Omitting the byte after the service yielded
FA for all four. Services 00, 07 and FF also yielded FA with or without
that byte. Simba acknowledges these messages without changing card state.
The sim and simodd guests cover 03 through 07 and a short 03 request.
Simba does not yet accept registration or deliver E6.

## Customer service profile

ETel 20038 issued PN_SIM 31 3B 00 00. This is CPHS EF_CSP (6F15) under DF GSM, separate from EF_SST (6F38). NOKIATSY.DLL at 0xf81be79c reads ISIMSG fields 127 and 132. The descriptors at 0xf81a2ece and 0xf81a2eac place a four-byte big-endian mask at frame offset 12 and 60 service bytes at 16. The mapping at 0xf81be490 matches the [ETel CSP fields](https://raw.githubusercontent.com/SymbianSource/oss.FCL.sf.os.cellularsrv/master/telephonyserver/etelmultimode/INC/ETELMM.H). Only bit 24 gates the value-added group in this handler. Unobserved bits stay clear.

The guest regression exercises [the encoder](baseport/drivers/isi/simcsp.h) against a fixed profile and rejects an incomplete pair. The cphs guest test reads a provisioned EF_CSP both through 31/32 and BA/BB. The RM-170 trace shows 32 with status 01 and 66 payload bytes. Check how ETel clients use the profile separately.

## Startup file read

RM-170 requests PN_SIM BA with payload `64 00 FF FF 00 00 3F 00 7F 20 6F 48 00 00 00 00` during startup.
This is a whole-file read of EF_CBMID under DF GSM. The SIM stores two-byte cell broadcast identifiers for data download.
The card layer reads the optional file after CHV1 verification when required. It accepts up to 254 bytes (one short read with complete pairs).
NOKIATSY at F81D097A encodes a zero API size as FFFF. The RM-170 v07.36
RAP3 dispatch table at NOR offset 30DD48 points to the constructor at
2D70E8. For service 64, 2D70A8 calls 2D6E16. The length at BA payload
bytes 2–3 and offset at 14–15 are big-endian. The path occupies bytes
6–13. The modem scans backwards in two-byte steps, skipping components
whose first byte is 00 or FF. With MF/DF/EF, bytes 12–13 are padding.
Moving the offset from 14–15 to 12–13 changed a three-byte read at offset 6
into a read at offset 0 in the original handler.

The transparent file path at 2D6F60 limits the result to the remaining
bytes. The cached read at 2CEBA2 rejects an offset past EOF. Testing
the Thumb handler in Unicorn with a ten-byte SST, stubbed file selection,
metadata, allocation and copy routines gave these results. The range
checks ran in the donor code. No physical modem was used.

| Offset | Requested | BB status | Returned data |
| --- | --- | --- | --- |
| 6 | 3 | 01 | 30 03 00 |
| 6 | FFFF | 01 | 30 03 00 0C |
| 9 | 2 | 01 | 0C |
| 10 | 2 | 01 | Empty |
| 256 | 2 | 24 | Empty |

A failed selection reaches 2D700E and returns 45. A failed transparent
read reaches 2D6FC4 and returns 24. Both replies have an eight-byte
header including the transaction byte and a zero data length. NOKIATSY
at F81D25AC maps 24 to KErrNotFound and 45 to KErrPathNotFound. ISIMSG
F81A2F40 reads field 103 at frame offset 16 using the 16-bit length at
offset 14 (field 107, F81A2E38). Simba keeps the file allowlist and
returns 45 for paths outside it. Incomplete CBMID pairs return 24.

SIMATKTSY f81f7e38 passes field 103 to f8201ca4, which copies it into the descriptor at object offset 4.
The constructor at f81f5c98 gives it 80 bytes. The next step at f81f7cbe builds a six-byte routing header plus up to 80 bytes of identifiers.
A larger successful reply caused CTelServer to panic with USER 23. Limit BA/BB replies to 80 data bytes in the ISI service.
Return 24 if the result after clipping at EOF still exceeds 80 bytes. This is a compatibility decision for RM-170.
The card layer retains all complete pairs. The cphs guest test requests 254 and 82 bytes, verifies an exact 80-byte slice and reads the final pair at offset 252.
Run sim.mmp with default storage and simodd.mmp with storage generated by `python3 baseport/drivers/isi/test/cphs_fixture.py --invalid-names`. Raw reads of absent SPN and CBMID return 45. The second profile expects 24 for invalidated SPN and the incomplete CBMID pair 100110.
This tests identifier retrieval only. Delivery of cell broadcast messages to the SIM requires separate support.

## CPHS message waiting and call forwarding

The virtual SIM accepts optional transparent files under DF GSM through the storage JSON. Generate a disposable profile with `python3 baseport/drivers/isi/test/cphs_fixture.py >build/simcheck-cphs.json` and use `--sim-storage build/simcheck-cphs.json`. The profile also supplies a 17-byte EF_SPN. The guest verifies the full SPN response. The default card omits all five files.
For the E50 UI use `python3 baseport/drivers/isi/test/cphs_fixture.py --rm170 >build/simcheck-short.json` with `--sim-storage build/simcheck-short.json`.
This supplies the same two CBMID entries without the 250 trailing FF bytes used to stress the ISI frame length.
The short profile exercises successful whole-file reads in the E50 client.

Read 6F11 for voicemail and 6F13 for forwarding. The first byte holds line 1 in the low nibble and line 2 in the high nibble. The optional second byte holds fax and data in the same order. Absent fax and data return unknown (0). Value A marks an active service and 5 marks an inactive one. These are CPHS flags without message counts or a forwarding destination.

ISIMSG at f81a3566 and f81a35fe places the count at frame byte 15 and the first subblock at byte 16 for 2C/02 and 2E/04. Subblocks 01A4 and 01A6 hold the result at byte 4 and four flags at bytes 8–11. NOKIATSY f81c1b34 checks 01A7 first, then 01A6. Its CPHS writer at f81c182e uses the same order.

With initialized C: and GSM off, the E50 issued 2D twice and 2B once. Replies at ticks 4796, 4884 and 4885 had status 01 and length 18. The Offline confirmation was visible at STM 36.82 s. At 71.76 s standby displayed “New voice message”, the voicemail icon and a line 2 forwarding icon. Exit and F5 reached Menu. The existing FaxModem exception recurred. Release 4 records remain unverified.

### Missing indicator files on RM-170 v07.36

The RAP3 code in RM170p_0736.C01 distinguishes failed reads from
successfully read inactive flags. Offsets below refer to the NOR image
assembled at the FPSX block addresses, before the Symbian ROM.

| Request | Dispatch table | Thumb handler | CPHS file | Reply after both reads fail |
| --- | --- | --- | --- | --- |
| 2B/02 | 30DE00, 30DE48 | 2DD88E | 6F11 | `2C 02 1C 00 00 00 00` |
| 2D/04 | 30DE08, 30DE58 | 2DD5B8 | 6F13 | `2E 04 1C 00 00 00 00` |

Both handlers first try a record read at 2CE640, then a transparent file
read at 2CEB6A. The failure paths at 2DD974 and 2DD722 set status 1C
(SIM_SERV_NOT_OK) with no subblocks. The fixed part is eight bytes
including the transaction byte. Running the handlers in Unicorn with
stubbed file operations reproduced both results. No physical phone was used. The [SIM guest](baseport/drivers/isi/test/sim.cpp)
checks the full ISI frames for the default virtual SIM.

NOKIADSY at F81B6668 accepts only status 01 for 2C/02. In the hybrid,
both the previous 24 and the corrected 1C produced KErrNotSupported
(−5) and an initial voicemail status of KErrUnknown (−19). With an
actual 6F11 containing 55 55, the DSY returned success and NcnList read
status 1, clearing the notes. Reporting inactive flags for a missing
file would incorrectly advertise card support.

### Voicemail notification after a SIM change

On RM-170 v07.36, stop the emulator with the line 1 voicemail popup
open on subscriber A using the short CPHS profile. Restore the same
writable C: snapshot before each boot. Avkon restores the saved note
(0283D010) from softnote.dat. With the corrected modem response and
the original NcnList, the final display depends on the subscriber
and the availability of the voicemail file.

| Virtual SIM | Key 100052EA | Voicemail 100052E3 | Standby |
| --- | --- | --- | --- |
| A with active 6F11 | 1 | 3 | Line 1 note reissued and row visible |
| A without 6F11 | 1 | −19 | Restored note and generic voicemail row |
| B without 6F11 | 2 | −19 | Restored note only |
| No SIM, no key presses | Change handler skipped | −19 | Restored note and generic voicemail row |

At F94F056C the startup code compares 100052EA with 2. On B,
F94EF5B4 received true. Neither missing-file boot reached the
voicemail cleanup at F94EF568. After selecting Switch off! on A,
B started without the note. The note had already disappeared from
view while selecting the power menu item, so this run does not
isolate the effect of shutdown itself.

NcnList reads the voicemail status key 100052E3 at startup. When the
value is KErrUnknown, the original branch at F94F05CA skips both
publication and the notification update. Simba preserves this behavior.
Exit dismisses the restored popup. Forcing cleanup on every unknown
status would also discard notifications for an unchanged subscriber.

### CPHS updates

E50 code at f81b5eaa builds 2B/01 with one 12-byte 01A4 block. The writer at f81c182e builds 2D/03 with 01A6. The first uses 01 in the block status byte and the second uses 00. Both place the four flags at the same offsets. Require WriteDeviceData for updates and ReadDeviceData for queries. The card layer selects DF GSM and the target EF, checks the structure and exact size, then uses UPDATE BINARY at offset zero. Simba accepts 05 or 0A for changed flags in the stored bytes. On a one-byte file, ignore fax and data in the request and report both as unknown on readback. No automatic retry follows an uncertain transfer. The flags affect the SIM display state only. Network forwarding and voicemail configuration are separate operations.

RAP3 dispatch entries 30DE50 and 30DE60 select the writers at 2DD9BE
and 2DD3F2. The CPHS paths at 2DDA70 and 2DD52C limit the write to
the first one or two bytes of the file. With the original Thumb code
in Unicorn and simulated file operations, flags 05 0A 0A 05 produced
A5 for a one-byte file and A5 5A for a two-byte file. Both handlers
returned 01 on success and 1C on missing files or failed writes.
The simpin guest checks missing files after PIN verification. The
cphswrite guest checks the immediate readback of A5 as 05 0A 00 00.

Generate the disposable initial state with `python3 baseport/drivers/isi/test/cphs_fixture.py --before-update >build/simcheck-cphs.json`. Boot [cphswrite](baseport/drivers/isi/test/cphswrite.cpp) with that storage, then boot [cphs](baseport/drivers/isi/test/cphs.cpp) with the same file. Run `python3 baseport/drivers/isi/test/cphs_fixture.py --verify build/simcheck-cphs.json` to check 6F11 changed from A55A to 5AA5 and 6F13 from 5A to A5 while 6F15, 6F46 and 6F48 stayed intact. The write test runs on a disposable virtual SIM only. Direct ISI tests cover these updates. After verification, shortening only CBMID to 10011002 and booting
RM-170 with this storage showed a line 1 voicemail notification and
the line 2 forwarding icon. Both indicators remained on standby after
dismissing the popup. The writes came from the ISI guest.

## SIM contacts

The RM-170 TSY constructs PN_SIM DC/11 at 0xf81c8b70 and processes DD at 0xf81c9116. The observed sequence is F8, DC/13 F6, F9, FA. Replies carry a subblock count, 16-bit big-endian IDs and sizes and an FB status subblock. D0 and D3 hold ADN and FDN capacities and field sizes. D8 holds the own-number limits at offsets 11–13. Each comes from DF TELECOM file metadata. DC/0F searches (FF) start after the previous location, initially FFFF. Direct FE reads are one-based. The cache loop at 0xf81c99ea accepts status 16 as end of search. Text and number lengths include a terminating UCS-2 zero.

The disposable EXT1/EXT2 fixture covers ADN and MSISDN via EXT1 and FDN via EXT2. The guest test checks the reconstructed digits up to the 100-character limit including any leading plus sign. Searches skip cyclic, out-of-range, malformed and oversized chains. On RM-170, SIM directory listed all five valid records. Opening Long showed the expected final digits in the clipped number field.

Contacts sends ETel 20040 (GetFdnStatus). NOKIATSY starts PN_SIM 13/72 and on success requests DC/0F with an E4 tag list containing DF. E50 appends four bytes beyond the subblock. Service 3 in EF_SST determines FDN availability. With service 3 active and service 2 inactive, FDN is always enabled. When both are active, EF_ADN invalidation determines whether FDN is enabled. The 23 GSM service selectors at 0xf81e0afc map to EF_SST service numbers through the TSY bit packing at 0xf81bdc76. The loop at 0xf81bde04 accepts 01 or 50. A generic rejection can leave the phone without a usable service table.

Build [phonebook.mmp](baseport/drivers/isi/test/phonebook.mmp) with isiphonebooktest.exe in place of eshell.exe. Run with synthetic data only.

```sh
python3 baseport/drivers/isi/test/phonebook_fixture.py >build/simcheck-pb.json
SIMBA_SIM=virtual tools/run.sh build/simcheck.bin build/simcheck.log --sim-storage build/simcheck-pb.json
```

For the FDN-only case build [fdnonly.mmp](baseport/drivers/isi/test/fdnonly.mmp) with isifdnonlytest.exe in place of eshell.exe. Add --fdn-only to the fixture generator and reuse the same storage path and launch command. The fixture retains populated EF_ADN records while disabling service 2. The guest verifies service availability, enabled status, FDN-only capacity, rejection of direct ADN reads and a successful FDN read. This checks status and directory access only.

With both services active, generate the same fixture with `--fdn-active` instead. Run [fdnactive](baseport/drivers/isi/test/fdnactive.cpp) followed by [fdnonly](baseport/drivers/isi/test/fdnonly.cpp) on that disposable virtual storage. Both tests passed without changing the storage. The former attempts to clear a restricted book. Never run it on a physical SIM.

Use `phonebook_fixture.py --fdn-shared` for invalidated ADN with b3 set. Run `fdnshared.mmp` twice on the same disposable storage and run `phonebook_fixture.py --verify-fdn-shared STORAGE` after each boot. Both ISI runs passed with FDN still active. The verifier checked all 276 records and the persisted ADN flags. On RM-170 with GSM off and fresh `--fdn-shared` storage, Contacts > Options > SIM contacts > SIM directory displayed "Fixed dialling active. Unable to perform operation." Fixed dialling contacts showed "Fixed dial active" and both F and АБ. The JSON file remained byte-identical. The UI restriction persists with b3 set even though the ISI client can access ADN. Keep the FDN status independent of directory access.

[GSM 11.11](https://www.etsi.org/deliver/etsi_ts/100900_100999/100977/08.14.00_60/ts_100977v081400p.pdf) section 9.3 distinguishes validity (b1) from permitted access while invalidated (b3). The FDN capability procedure uses b1 for status. Local directory access also considers b3. If IMSI is invalidated and FDN is confirmed active, keep local SIM services available. IMSI and home network reads return 24 with zero-filled fields. Subscriber comparison returns 2B without adding an unreadable identity to history. Leave IMSI and LOCI invalidated.

### Fixed dialling setting

Contacts sends PN_SECURITY 07 with selector 04, then PN_SIM DC/10 with
one DF block of length 8. The first value is 19 for active and 1A for
inactive. The ISI service accepts a single setting change after a successful
PIN2 verification in the same ISC session. Closing the channel discards
the confirmation. An unrelated query between the two requests is allowed.

With both ADN and FDN services active, the card selects EF_ADN, sends
INVALIDATE or REHABILITATE and selects the file again to confirm its
validity flag. The T=0 driver sends a five-byte header with no data phase.
See [TS 100 977 section 11.5.1](https://www.etsi.org/deliver/etsi_ts/100900_100999/100977/08.14.00_60/ts_100977v081400p.pdf#page=127).

Generate default phonebook_fixture.py storage once. Boot fdnenable,
fdnactive, fdndisable and phonebook in that order on the same virtual
storage. Run phonebook_fixture.py with --verify-fdn-active STORAGE after
the first two boots and --verify-fdn-inactive STORAGE after the last two.
All four guests passed and the validity checks and 276 records matched
after every boot. Both switches also worked through S60 Contacts with
the same storage checks.

### Fixed dialling entries

The RM-170 editor sends PN_SECURITY 07 with selector 04 before creating
a contact. The DC/10 write carries a DE block. Location zero requests the
first free slot. DD returns the DE location in an FE block. Delete uses
DC with book DE. The card encodes the first 20 digits in EF_FDN and
continues in EXT2. The FDN wildcard is encoded as nibble D. Before reuse,
the writer checks EXT2 references from every FDN entry.

WriteUserData and a confirmed PIN2 in the same ISC session are required.
The E50 application edits and deletes further entries without another
PIN2 dialog in that session. Closing the channel or processing a new PIN2
operation clears the previous confirmation. Directory access cannot
authorize a mode change.

Boot [fdnwrite.mmp](baseport/drivers/isi/test/fdnwrite.mmp) with a fresh
default phonebook fixture. Expect `ISI FDN write regression result 0`.
Run `python3 baseport/drivers/isi/test/phonebook_fixture.py --verify-fdn-write build/simcheck-pb.json`.
This checks all 276 records, including the independent EXT2 bytes and
unchanged ADN, MSISDN and EXT1. The guest checks rejection before PIN2,
a mode change without fresh verification and reuse of a closed channel.

On S60, creating and editing a contact changed only FDN slot 3. Deleting
it restored all 276 records.

### Recent subscribers and Contacts import

Contacts checks SIM ownership through PN_SECURITY 12
byte 11, independently of PN_SIM 3C. The Symbian MSimAdaptation::GetSimOwned
contract describes membership in the recently used group. See
[https://github.com/SymbianSource/oss.FCL.sf.os.devicesrv/blob/ce33ac3d46a302f839e326636a065bd35a6406e4/sysstatemgmt/systemstatemgr/inc/ssmadaptation.h#L194](https://github.com/SymbianSource/oss.FCL.sf.os.devicesrv/blob/ce33ac3d46a302f839e326636a065bd35a6406e4/sysstatemgmt/systemstatemgr/inc/ssmadaptation.h#L194).
Simba uses the five most recently read subscribers. Five is a local policy.
This is a startup hint, not proof of the user's identity.

| Boot with readable IMSI | PN_SECURITY 12 ownership | PN_SIM 3C comparison |
| --- | --- | --- |
| New or evicted | 13 | 2B |
| Same as last | 12 | 2A |
| Previously seen, after another SIM | 12 | 2B |

RAP3 entry 30DF30 selects 2D8CF2 for 3B/FA. The handler at 2D8CCE
returns 2A for a match and 2B otherwise. The comparison at 2D0ED6
uses the eight bytes after the EF_IMSI length octet and persistent
group 117, item 6 (decimal). The first decision is cached. In Unicorn,
a failed file read with a different nonzero saved value produced 2B.
Simba reports 2B for a present card with no readable identity at
startup, without replacing the saved subscriber. This is separate
from ownership and from the disconnected status 06.

On ordinary RM-170 startup, EStart launches simstore.exe after C: mounts.
The SIM server checks the history once on its DFC queue. A locked card defers
identification until PIN verification. The file worker waits asynchronously,
so EStart can continue to the PIN prompt. No SIM or an unavailable IMSI leaves
the list intact. The startup decision stays fixed for that boot.
Only the simstore SID can open the history channel. The file in its C: private
directory contains a 16-byte local salt, ordered SHA-256 digests of the salt
and the used EF_IMSI bytes including the length octet, and a CRC32. The CRC
detects damage. Neither the CRC nor salting protects against someone who can
edit a fullflash. A changed list is flushed to a temporary file and replaced
through RFs. File errors do not prevent startup. A bad CRC loses the history.
The ordinary E50 image needs a writable C: across boots (use --rw only on a
disposable emulator copy). TextShell guests without simstore have no history.

With the same initialized C: restored before each boot, default virtual
files, PIN enabled and GSM off, the RM-170 UI accepted the PIN on both
cards. After verification, the known subscriber gave 12/2A at NOKIADSY
F81B63B6 and F81B62AA, SAE F971CC64 received 2 and NcnList F94EF5B4
received 0. Contacts opened directly. Changing only the synthetic IMSI
gave 13/2B, SAE 1 and NcnList 1. Contacts offered to copy SIM entries.
PbkEng at F956B028 read ownership 2 and 1 respectively. No copy was
confirmed. These observations cover subscriber recognition after PIN
entry, independently of the size of the recent-subscriber list.

Keeping the writable C: from the new subscriber's boot and switching
back to the earlier SIM with PIN enabled gave 12/2B after verification.
SAE received 2 and NcnList received 1. PbkEng read 2 and Contacts opened
without offering another import. The phone recognized the returning
subscriber while reporting that the SIM had changed.

Run `python3 tools/test-sim-history.py` with SIMBA_BASE_FULLFLASH set to a
clean v45 emulator base image. The runner rebuilds build/simcheck.bin and boots only virtual
cards and a disconnected slot. The runner checks the initial PIN state
as well as both replies after verification for a new, unchanged and
returning subscriber. The guest tests a fixture PIN, so keep this
ROM off physical phones.

The four short-IMSI boots in test-sim-history.py use the same writable C:.
The even profile has the Simba provider name and a known SMS in slot 1.
The odd profile has no provider name and an empty first slot. The ISI guest
checks both replies against the selected identity. The sequence even, odd,
odd, even returned 13/2B, 13/2B, 12/2A and 12/2B respectively. This tests
replacement between boots. It does not exercise live card removal.

### Single ADN updates

The RM-170 TSY builds a DC/10 request at 0xf81c869a. A C8 block carries the location, name and number. FFFE requests a free location. DD returns the FE location block consumed at 0xf81c9dda and an FB status. A single deletion uses DC as the block ID and carries the book and index. These requests require WriteUserData. The card layer encodes GSM default and extension characters or uncompressed UCS-2 and up to 100 number characters including the leading plus. The first 20 digits fit in ADN. Subsequent digits use EXT1. New ADN slots must be all FF. Single-record updates to entries with capability references are unsupported.

The stock RM-170 ADN editor first deletes the old slot, so an interrupted replacement could erase a contact. The hybrid extractor checks the v07.36 NOKIATSY sequence and routes ADN writes directly to the existing writer at 0xf81c8768. Explicit deletion still reaches 0xf81c89ea. A C8 with location zero or FFFE allocates an unused record. For compatibility with older clients the server acknowledges deletion of zero or FFFF without changing storage.

Run `uv run --no-project --with unicorn python tools/test-rm170-phonebook.py build/hybrid-rm170/hybrid.img` to check initial dispatch, location and writer arguments for ADN and FDN. On a fresh disposable phonebook fixture with `-global gsm-sim.drop-record-command=1`, change Alice from +12345 to +123456. After the failure all 276 records matched the fixture. The editor kept the new number. Pressing Done again saved only slot 2. Explicit deletion cleared slot 2 and a new A 1234 used slot 1.

After a write or deletion the TSY at 0xf81c8bce requests PN_SIM 23 with selector 6E for ADN or 6F for FDN. The response handler at 0xf81c8dbe reads the status and the number length including the terminator at payload offset 7. Without this reply the card can change while the editor remains open. On the virtual E50, editing Alice, reopening the entry and deleting it all succeeded. Only ADN slot 2 changed during those operations. Creating A with number 1234 through New SIM contact then populated slot 1 and returned to SIM directory. All other records were unchanged.

Use [pbwrite.mmp](baseport/drivers/isi/test/pbwrite.mmp) with isipbwritetest.exe in place of eshell.exe. Run only on disposable virtual data. The write profile leaves two slots free. The test allocates both, replaces the first, checks failure on a full book, malformed input, unauthorized FDN writes and capability references, then deletes slot 2. Verify all five files before regenerating the fixture.

```sh
python3 baseport/drivers/isi/test/phonebook_fixture.py --write >build/simcheck-pb.json
SIMBA_SIM=virtual tools/run.sh build/simcheck.bin build/simcheck.log --sim-storage build/simcheck-pb.json
python3 baseport/drivers/isi/test/phonebook_fixture.py --verify build/simcheck-pb.json
```

### Clear ADN

RM-170 builds PN_SIM DC/10 at 0xf81c8a82 with a single DB subblock of size 8, the C8 book and two zero bytes. This is separate from the DC deletion block with index zero used to prepare a new contact. Require WriteUserData and reject other books and nonzero reserved bytes. The server processes one slot per callback, skips empty records and stops on a card error or client disconnect. Already erased slots remain erased. Clearing ADN leaves all other files intact, including EXT1 and capability records.

Run [pbclear.mmp](baseport/drivers/isi/test/pbclear.mmp) with isipbcleartest.exe in place of eshell.exe on disposable virtual data only. The test checks rejected requests before deleting the entire book. The verifier checks 250 erased slots and 36 unchanged FDN, own-number, last-dialled and extension records.

```sh
python3 baseport/drivers/isi/test/phonebook_fixture.py --clear >build/simcheck-pb.json
SIMBA_SIM=virtual tools/run.sh build/simcheck.bin build/simcheck.log --sim-storage build/simcheck-pb.json
python3 baseport/drivers/isi/test/phonebook_fixture.py --verify-clear build/simcheck-pb.json
```

### Shared EXT1 records

Short numbers can share a suffix in EXT1. Deleting a contact releases the ADN slot without clearing shared extensions. Before allocating any EXT1 record, the card layer follows every reachable chain from ADN, MSISDN and cyclic LND, one source record per deferred callback. Even an all-FF record may have incoming links. Among unreferenced records, prefer erased slots before reclaiming old data. It writes the chain from the tail and updates ADN last. A failed operation may leave unreferenced extension records. A later scan can reclaim them.

Build [extwrite.mmp](baseport/drivers/isi/test/extwrite.mmp) with isiextwritetest.exe in place of eshell.exe. The 21-digit number takes the last free EXT1 slot. A 43-digit replacement must fail without modifying ADN slot 4. Deleting ADN slot 249 releases only the first extension in its chain. A new 43-digit write can now reuse it and one orphan. The verifier checks all six files, including the shared MSISDN tail and the last record in LND.

```sh
python3 baseport/drivers/isi/test/phonebook_fixture.py --extensions >build/simcheck-pb.json
SIMBA_SIM=virtual tools/run.sh build/simcheck.bin build/simcheck.log --sim-storage build/simcheck-pb.json
python3 baseport/drivers/isi/test/phonebook_fixture.py --verify-extensions build/simcheck-pb.json
```

On the virtual RM-170, start from the extensions fixture with EXT1 record 4 also set to all FF. In SIM directory create A with number 1234567890123456789001234567890123456789123. The editor closed and reopening Edit showed all 43 digits. ADN 1 referenced EXT1 4, then 5, with a final filler nibble. All 286 records matched the expected image.

Expect ISI phonebook regression result 0. Check the E50 user interface separately with Contacts > Options > SIM contacts > SIM directory. The test image listed all three entries after a first import into the phone. The original SIM directory also showed all three. No contact writes to the SIM were tested.

## SIM message store

PN_SIM BC/01 reads the linear EF_SMS capacity under DF TELECOM. BC/02 uses a one-based slot index. The E50 handler at 0xf81cd4fc starts enumeration with record one. The loop at 0xf81cd782 requires the location at frame offset 12 even for an empty record. A failure at a malformed occupied slot must not stop the remaining scan. The TSY consumes the record status at 13, the subblock count at 15 and the first subblock at 16. The [encoder](baseport/drivers/isi/simsms.cpp) uses the E50 layouts for SMS-DELIVER, SMS-SUBMIT and the core SMS-STATUS-REPORT fields. The RAP3 reader at 0x2da6fc copies the timestamps and TP-ST, then emits
two address blocks. In Unicorn, adding 07 00 04 02 41 42 after TP-ST
left all three blocks unchanged. Slot 3 exercises this case with TP-ST
20. Reading leaves the optional fields on the card. Writing the ISI
report to a new slot reproduces only the fields returned by the reader.

The shared RAP3 service centre encoder at 0x2da644 emits an eight-byte
address block (01 64 00 08 02 00 00 00) when the EF_SMS address length
is zero. A nonempty address includes its length octet. Simba accepts
both the empty block and the older single-zero representation on write.
Both store one zero length octet before the TPDU. The write guest checks
readback of the older representation in slot 8 before deleting it.

RM-170 uses the same length helper at RAP3 NOR offset 0x260dd4 for
SMS-DELIVER and SMS-SUBMIT in both directions. For DCS 40 through DF
it treats TP-UDL as a septet count. This is donor-specific behavior.
For example, with DCS 44 and TP-UDL 8 only seven bytes are exposed on
read. The card record itself is unchanged. With DCS 24 the same count
requires eight bytes. The write guest rejects a seven-byte payload in
that case, then writes and reads packed messages with DCS 44 and 60 in
slots 12 and 13. The storage verifier checks the complete records.

On BC/03 the RAP3 SMS-SUBMIT encoder at 0x2da0e6 initializes the
record to FF. At 0x2da1ba it copies TP-MR only for a sent message
(status 05). An unsent message (07) keeps FF. Reads return the byte
already on the card, and BC/05 changes only the status. The write
guest checks that marking slot 6 sent preserves FF and that a new
sent message in slot 14 retains reference 2A and its absolute validity
period. The full-store guest verifies FF in the reused slot 20.

RAP3 handles a relative validity period as one byte and an absolute
period as seven bytes. For enhanced format (TP-VPF 01), the reader
at 0x2daab6 consumes the first validity byte as TP-UDL and the writer
at 0x2da208 skips the validity block. Simba keeps the seven-byte
enhanced field to avoid shifting the payload.

The smswrite guest fills all 176 bytes of slot 15 with an SMS-SUBMIT
using enhanced validity and a 140-byte payload from 00 to 8B. It checks
the entire ISI reply. A six-byte validity field and an address extended
by one byte beyond the record capacity must each return 45. The storage
verifier checks that the original record survives both rejected writes.

The [card layer](baseport/drivers/isi/simcard.cpp) checks the selected file type, 176-byte record length and whole record count. It remembers empty slots for this activation and reads occupied records on demand. Update the cached bits after a successful write and discard them on I/O failure. A new activation or file refresh clears the empty-slot bitmap. BC/01 and BC/02 require ReadUserData. Changes require WriteUserData. The virtual test uses synthetic data only. Build [sms.mmp](baseport/drivers/isi/test/sms.mmp) like the other ISI fixtures, replacing eshell.exe with isismstest.exe. Prepare the writable emulator fixture with

```sh
python3 baseport/drivers/isi/test/sms_fixture.py >build/simcheck-sms.json
SIMBA_SIM=virtual tools/run.sh build/simcheck.bin build/simcheck.log --sim-storage build/simcheck-sms.json
```

Expect `ISI SMS regression result 0`. The test includes a packed GSM alphabet message, an outgoing message with validity period, a delivery report, an invalid length, invalid timestamps, mismatched record direction and TPDU type in slots 9–11, an empty slot, a 140-octet payload in the last slot and an out-of-range index. Keep the fixture separate from any personal card image. No SMS is transmitted.

With the uninstrumented E50 build, Messaging > Options > SIM messages showed all four valid entries, including slot 20 after malformed slots 4, 6, 7 and 8. Copy to Inbox preserved the sender and text ABCDEFGH across a reboot without a SIM. The full viewer opened from Inbox. The USER 113 investigation traced the initial Show error to a malformed SMS timestamp. Validate swapped decimal digits, calendar dates and time fields on read and write for SMS-DELIVER and both timestamps in SMS-STATUS-REPORT. Return 45 for invalid records without changing the card. The write guest checks rejection without replacing a valid SMS and accepts 29 February 2024 at 23:59:59.

On the normal RM-170 build, Copy > Inbox followed by F4 > Show opened the text viewer. The original slot 1 became read. For a distinct copy change the first packed text byte from 41 to 58 and the day byte from 61 to 71. Select XBCDEFGH by text, since sorting depends on the date. Both Show and opening the Inbox item displayed XBCDEFGH from +5678. All 20 SMS and three SMSP records matched the input except for slot 1 status 03 becoming 01.

The E50 TSY builds BC/03 at 0xf81cbbfa with one message subblock. BC/04 deletes a single record, or all records when the slot is zero (0xf81cc41c). BC/05 at 0xf81cb1d8 marks an incoming message as read. BC/03 validates the complete message before UPDATE RECORD. Delete-all skips empty records and stops at the first error. Earlier successful writes remain committed.

The RAP3 BC dispatcher at 0x2daff4 calls 0x2dadc4 for capacity,
0x2dacf2 for reads and 0x2d9d6c for status changes. All five BC services
return 14 when the store has no capacity. A record outside the store
returns 2C and record I/O failure returns 1C. A read returns 2D with
the slot and original status when the low three status bits are zero
or the service centre length is FF. Only status 00 can be represented
by the empty-slot bitmap without losing the status byte.

Build [smsmissing.mmp](baseport/drivers/isi/test/smsmissing.mmp) as
`isismsmissingtest.exe` on a disposable virtual SIM. Follow the
[REFRESH debugger setup](#failed-ef_sst-read-during-refresh) without
`-global gsm-sim.refresh-menu=on` and substitute
[smsmissing.gdb](baseport/drivers/isi/test/smsmissing.gdb) for
`refreshread.gdb`. The script redirects the first five EF_SMS selections
from 6F3C to absent file 6FFE and checks KErrNotFound each time.
The guest checks the exact capacity, read, write, delete and status
responses, then reads the original slot 1 after GDB detaches.
Expect `ISI SMS write regression result 0` and unchanged storage.
Without injection the capacity check stops the test with result 1.

BC/05 replaces byte zero with the requested status. RAP3 calls 0x2ce780
with offset zero and length one. Simba reads the full record even for
a cached free slot and preserves bytes 1 through 175. Changing the status
to 00 leaves those bytes intact.

RAP3 BC/04 at 0x2d9dc2 requests a zero status for each selected slot,
including free slots. The partial update at 0x2ce7c2 reads the record,
replaces byte zero and passes all 176 bytes to the card callback at
0x2ce80c. In Unicorn with synthetic records, bytes 1 through 175 were
unchanged for both single and bulk deletion. Simba currently erases
the body of occupied messages and skips free slots.

BC/03 initializes the failure status to 1C at 0x2da578 and replaces it
with 01 on successful update. BC/04 returns 1C at 0x2d9e22 on the first
failed update. Simba also returns 01 if readback confirms a single
write after transport loss. See [single SMS record recovery](#single-sms-record-recovery).

With the 2D empty response and the --smsp fixture, RM-170 Messaging
listed slot 20, AB, ABCDEFGH and Delivery report. Opening SIM messages
left all 20 EF_SMS and three EF_SMSP records byte-identical.

Only run [smswrite.mmp](baseport/drivers/isi/test/smswrite.mmp) on a disposable virtual SIM. It clears the SMS store. Generate the fixture above, boot isismswritetest.exe with the same storage options, expect ISI SMS write regression result 0, then stop the emulator and run

```sh
python3 baseport/drivers/isi/test/sms_fixture.py build/simcheck-sms.json
```

All 20 stored records matched the independent fixture after deleting the store, writing three message types, rejecting a truncated write, marking slot 5 read, changing slot 6 from 07 to 05 to 00 and back to 05, and changing the status of erased slot 8 before restoring 00. The read-only test also checks that a caller without WriteUserData cannot delete or mark messages. Regenerate the fixture before repeating the tests.

In the E50 Messaging application, deleting the first displayed entry (slot 20) and confirming the prompt left three entries. Only slot 20 changed on disk, to 00 followed by 175 FF bytes. After a full restart with the same virtual SIM, SIM messages still listed AB, ABCDEFGH and the delivery report. Writing new records and marking them read were exercised through the guest ISI test only.

### SMS parameters

RM-170 uses PN_SMS (02) for EF_SMSP (6F42, DF TELECOM, SST service 12). The count exchange is 16/17, followed by 14/15 for each one-based record. The TSY at 0xf81cd992 reads the count at payload offset 1. The handler at 0xf81cda50 reads a 0B block with the location, absence mask, PID, DCS, validity and nested block count. The optional 81 block contains a UCS-2 name. Address blocks 82 distinguish the destination (1, digit count) and message centre (2, byte count). The write path at 0xf81cc7b0 builds 12/13. ReadDeviceData and WriteDeviceData follow the ETel retrieval and storage APIs. The card layer uses the 28-byte trailer in GSM 11.11 section 10.5.6 and the shared SIM alpha-identifier codec.

Build [smsp.mmp](baseport/drivers/isi/test/smsp.mmp) with isismsptest.exe in place of eshell.exe. Always regenerate the disposable virtual card first.

```sh
python3 baseport/drivers/isi/test/sms_fixture.py --smsp >build/simcheck-sms.json
SIMBA_SIM=virtual tools/run.sh build/simcheck.bin build/simcheck.log --sim-storage build/simcheck-sms.json
python3 baseport/drivers/isi/test/sms_fixture.py --verify-smsp build/simcheck-sms.json
```

The smsp profile has three 42-byte slots. The test reads +1234, +5678 and an empty entry, rejects location 4,
then replaces only slot 2 with ЯA and +98765. The host checks the persisted bytes of all three slots and all 20 SMS records.
With service 12 disabled the same file stays present. Generate it with
`python3 baseport/drivers/isi/test/sms_fixture.py --no-smsp >build/simcheck-missing.json`.
Run [smspmissing](baseport/drivers/isi/test/smspmissing.cpp) on this disposable virtual card.
Expect zero capacity, cause 08 for read and clear, and no storage changes.
Compare the file with a freshly generated --no-smsp profile after shutdown.

On the same initialized C: snapshot, changing only the first two names left the existing message centre labels in place.
Changing both numbers and the synthetic IMSI displayed Delta and Harbor alongside the existing two entries.
The empty slot added no entry. The separate effects of the new numbers and IMSI have not been isolated.

On the earlier single-record card, Messaging > Options > Settings > Text msg. > Message centres displayed ЯA and +98765. Editing the number locally and reopening the menu showed the local change. No PN_SMS 12 was observed. The file verifier still found the original test profile and all 20 unchanged SMS records. The ISI test exercises writes directly. No SMS was sent. Other requests observed during boot and browsing include 06, 18, 25 and 1E. See the routing and SIM Toolkit sections for current coverage.

### SMS routing and bearer preference

[PN_SMS](baseport/drivers/isi/sms.cpp) owns the all-TPDU registration and the outgoing bearer preference. Neither operation selects a SIM file. A single ISC session can register with 06 and subblock 0D type 06. Release or session close frees the route. Registration requires NetworkServices and ReadUserData. Setting the preference with 18 requires WriteDeviceData. NOKIATSY collapses the four ETel options into a single packet/circuit bit. The setting is volatile. No radio sender consumes it yet.

The smsp regression covers competing sessions, release, disconnect, both bearer values and invalid requests. Startup covers capability denial. On initialized C: with the virtual card, both observed 23026 calls completed successfully in 6 and 3 ms. No over-the-air transfer tested.

PN_SMS 1E/1F resumes SMS reception. NOKIATSY dispatches ETel 27004 at f81cd15e to f81cc994,
which sends transaction 05 with a zero status byte. The reply dispatcher at f81ce7f0 calls
f81cd8f0, reads cause field 33 and completes 27004 for transaction 05.
The registered TPDU owner gets an idempotent success. The service has no suspended receive queue yet.
Cause 05 without a route and 04 for a competing owner are model choices. The guest checks these paths
and startup checks access denial.

Build [smsfull.mmp](baseport/drivers/isi/test/smsfull.mmp) as
`isismsfulltest.exe` with the ISI extension. Use only a disposable virtual
card. Generate the full store, boot the guest and stop the emulator after
`ISI SMS write regression result 0` before verifying the saved records.

```sh
python3 baseport/drivers/isi/test/sms_fixture.py --full >build/simcheck-sms.json
SIMBA_SIM=virtual tools/run.sh build/simcheck.bin build/simcheck.log --sim-imsi 001010123456789 --sim-storage build/simcheck-sms.json
python3 baseport/drivers/isi/test/sms_fixture.py --verify-full build/simcheck-sms.json
```

The guest reads all 20 incoming messages. BC/03 rejects slots 0 and 21
with 2C, matching the RAP3 checks at 0x2da4c8. The route owner deletes
slot 20, receives a successful 1F reply to Resume and reuses the slot
for SMS-SUBMIT. The verifier checks all 176 bytes of each saved record.
This exercises the ISI reply and local slot reuse only. Delivery of a
queued incoming message remains untested.

### SIM Toolkit card transport

The T=0 driver waits for receive DMA on 9000 and 91xx. The card layer records the
pending FETCH length on 91xx and returns success to the current file operation.
A small destination leaves the command pending. The next FETCH consumes the
announcement and a subsequent TERMINAL RESPONSE may announce a new command.
See [ETSI TS 100 977, sections 9 and 11.6](https://www.etsi.org/deliver/etsi_ts/100900_100999/100977/08.14.00_60/ts_100977v081400p.pdf).

Build baseport/drivers/isi/test/toolkit.mmp and load _sg2_toolkittest.dll at
extension priority 0x09880001 in a TextShell ROM in place of isi.dll. It owns
the SIM controller exclusively. Use only the default virtual SIM with PIN off
and empty SMS records. The test checks a complete SET UP MENU, including an
intervening EF_SMS read and an undersized FETCH, then selects Info by ENVELOPE
and checks DISPLAY TEXT and both TERMINAL RESPONSE exchanges. The test
clears the cached service table after FETCH to check that the pending
response can still complete while a new menu selection is refused. Expected log:
`SIM toolkit regression result 0`. The virtual card accepts any terminal
response, so verify the encoding against independent expected bytes.

### SIM Toolkit in S60

The RM-170 SIMATKTSY dispatch at f81f8d06 sends resource 5A to f81f8708.
The client subscribes to 41–4A, 56 and 67 on that resource, but not 10.
A broadcast 10 produced no response. The modem delivers 10 directly to the
session that registered the toolkit route and successfully configured SMS
control. This readiness condition is a model choice. The [profile](https://www.etsi.org/deliver/etsi_gts/11/1114/05.02.00_60/gsmts_1114v050200p.pdf) 09 00 81 20
advertises profile download, menu selection, DISPLAY TEXT, REFRESH and SET UP MENU.
The driver and test extension do not share the controller.

At f8201f6a the client reads a big-endian size at frame offset 12 and a
D0 object at 14. The size must include the two status bytes after the object.
Sending just the 31-byte menu returned result 32. Sending 33 bytes with
90 00 returned 00 in message 11 and an ordinary RM-170 boot showed the
Virtual SIM icon in the main menu. The response includes the transaction
at frame offsets 8 and 10 and a big-endian length at 12 excluding padding.
The service checks the session, transaction, command details and device
identities before passing the response to the card. ISIMSG f81a8308 maps
message 13 fields 65 and 66 to status bytes at offsets 12 and 13.
The smsp guest checks the exact menu, rejects a response from a second
channel and a mismatched command and rejects a duplicate after completion.

At f81f7668 SIMATKTSY builds 5A/12 with a control byte, a one-byte
length and an envelope. The smsp guest sends a synthetic D3 envelope,
checks rejection of truncated and unknown selections, selects the installed
item, receives DISPLAY TEXT and completes it with a second 11. The server
uses a six-byte 13 payload with 90 00 on success and 6F 00 on card failure.
Padding and failure mapping are model choices.

### REFRESH File Change Notification

The [refresh guest](baseport/drivers/isi/test/refresh.cpp) runs with a fresh
`sms_fixture.py --smsp` storage file and `-- -global gsm-sim.refresh-menu=on`.
The virtual card offers Refresh only when the terminal advertises it.
Selection changes the first byte of EF_LP and queues a D0 command with
qualifier 01 and one file path in tag 92. The guest initially failed at
step 5 because PN_SIM BA still served the original seven FF bytes.

On FETCH, the card service discards cached files, record selection and
empty SMS slots, then rereads the GSM files without resetting CHV state.
The reread precedes delivery to the TSY. If a file error leaves the cache
incomplete, mark the card unavailable and queue recovery. While transport
is still available, send the failure response for the fetched command
even if EF_SST is no longer cached.
The guest now observes FF, 01 and 00 for the first byte across two
selections without restarting. The final value also persisted in storage.

The original RM-170 Virtual SIM menu sent E2/01 on PN_SIM after selecting
Refresh. SIMATKTSY builds 0193 path blocks at f81f9660 and dispatches
E3 at f81f8434 to f81f820c. Without E3 no terminal response arrived in
the 12-second observation window. With E3 01 01, the client returned
command 01 qualifier 01 result 00. The server matches the pending session,
file count and paths. The guest checks mismatched and truncated blocks and
rejects E2 after the terminal response. See initialization modes below.

### Failed EF_SST read during REFRESH

Build `refreshread.mmp` as the TextShell guest `isirefreshreadtest.exe`
with the normal ISI extension. Keep the matching rombuild log at
`build/simcheck-rom.log` and use a fresh disposable virtual card.

```sh
python3 baseport/drivers/isi/test/sms_fixture.py --smsp >build/simcheck-sms.json
SIMBA_SIM=virtual tools/run.sh build/simcheck.bin build/simcheck.log --sim-imsi 001010123456789 --sim-storage build/simcheck-sms.json -- -global gsm-sim.refresh-menu=on -S -gdb unix:build/simcheck.gdb,server=on,wait=off
```

From another shell in the same checkout, load the extension at its ROM
code address and run the [GDB check](baseport/drivers/isi/test/refreshread.gdb).

```sh
code=$(awk '/^Processing file .*_sg2_isi[.]dll$/ {isi=1} isi && /^Code start addr:/ {print $NF; exit}' build/simcheck-rom.log)
arm-none-eabi-gdb -batch -ex "add-symbol-file build/obj/_sg2_isi.dll/_sg2_isi.dll.sym 0x$code" -x baseport/drivers/isi/test/refreshread.gdb
```

The check uses the ARM calling convention and the Symbian TBuf8 layout.
On the first reload of 6F38 it sets the READ BINARY offset to the file
length. The card returns 6B00. GDB checks the next APDU, including all
13 bytes of TERMINAL RESPONSE with result 20 00, and requires 9000.

Require GDB exit 0 and `ISI REFRESH regression result 0` on serial.
The guest checks SIM Ready, a new menu, the updated EF_LP byte 01,
rejection of the stale E2 request and a second successful REFRESH
with EF_LP byte 00. Without injection this guest returns 73 because
the original REFRESH reaches the client. The normal refresh guest
passes without injection.

### Multi-file REFRESH

Use `refreshmulti.mmp` and `sms_fixture.py --refresh` with the same menu
option to change EF_LP and the EF_SPN display condition together. With
`cphs_fixture.py --rm170`, the original SATUI sent two 0193 blocks in the
order of the File List (6F05, 6F46). Reading these in reverse order failed
at guest step 8. After matching them in order, S60 requested 21/2C.
Without this reply the terminal response was still missing after 12 s.

### REFRESH initialization

The virtual menu also supports three initialization modes. RM-170
SIMATKTSY f81fc8a6 swaps 00 and 03 before building PN_SIM E2.
The original S60 menu produced the following traces with GSM off.

| Menu | Card qualifier | E2 service | File paths | Terminal result |
| --- | --- | --- | --- | --- |
| Refresh | 01 | 01 | EF_LP and optional EF_SPN | 00 |
| Init + files | 02 | 02 | EF_LP | 00 |
| Init | 03 | 00 | None | 00 |
| Full refresh | 00 | 03 | None | 00 |

The three guest builds use the same test and check all four modes. Use
`refresh.mmp` and `refreshmulti.mmp` with the profiles above. For
`refreshpin.mmp`, set `chv1.enabled` to true in a fresh disposable
`sms_fixture.py --smsp` profile, keeping its synthetic test PIN.
This guest verifies the PIN once, then checks unlocked status and EF_LP
after each refresh. Do not use a physical card. Initialization reuses
the selected voltage and the verified session. A new ATR and PIN state
belong to SIM Reset, described below.

During initialization, NOKIATSY requests 62/4C after 23/25.
Without a reply the next menu selection did not reach the SIM. The
request builders at f81d11f8 and f81d1254 and response handlers at
f81d20ea and f81d2074 match the Viag Home Zone parameter and cache
operations by layout. This identification is inferred. The virtual
card lacks these optional files. Replying with 63 and status 24 for
these reads allowed S60 to proceed. No Home Zone data is synthesized.
33/3E reads the optional CPHS operator name as described below.

### SIM Reset

Choose Reset from the extended virtual menu. RM-170 asks for confirmation
before E2/04. The request has no file blocks. The SIM server cancels a
pending phonebook continuation, clears PIN2 authorization and closes the
card. Reopening powers the interface and receives a new ATR. The SIM
server reports the result in E3 and announces readiness for this card
session or sends PN_SECURITY 10 with code-required event 01 and PIN1
selector 02. The 12 state query uses a different layout. NOKIATSY at
0xf81c02ce reads event 01 and selector 02 and completes ETel 20095
with EPin1Required. On RM-170 the PIN dialog reopened over Menu,
verification succeeded and Virtual SIM reopened.

After a successful reset the original client sent 5A/11 on transaction 2
with payload 02 00 00 00 and two bytes of padding. Acknowledge it once
without forwarding an empty APDU to the new session. The terminal profile
starts again, after PIN verification if required. The card starts its
command counter at 1. The modem keeps its transaction sequence. RM-170
accepted the new SET UP MENU on transaction 3 with result 00. The uninstrumented S60 build
returned to Menu after confirmation and opened Virtual SIM again.

The three refresh guests exercise Reset after modes 01, 02, 03 and 00.
They check the new menu, rejection of stale completion and E2 frames,
one ready indication per card session, and retained EF_LP contents.
The PIN variant verifies that protected reads are blocked again and uses
a second channel for verification. The original toolkit channel must
receive the menu. Immediately before sending E2/04 the guest starts an
ADN search from FFFF on an empty 250-record book. The previous transaction
returns FB before E3. A new search starting after record 248 reaches the
end of the book after successful reset.

Build refreshwrite.mmp with phonebook_fixture.py --reset-write and the extended menu.
Reset cancels a pending long-number update during allocation. The guest checks FB
before E3, reads the original second contact, then writes a new number to slot 1.
Run phonebook_fixture.py --verify-reset-write STORAGE to compare all 276 records.
ADN slot 3 and MSISDN already point to erased EXT1 slots 1 and 2, so the new
number must use slot 3. This covers cancellation before the first UPDATE RECORD.

### Lost UPDATE RECORD response

A transport error closes the T=0 session and invalidates selected files,
cached data and PIN state. A returned card status word still belongs to a
live session. PN_SIM and PN_SMS share the card result. Neither replays an
uncertain write. While the toolkit owner holds a pending Reset, recovery waits for E2/04.
If the owner releases the route or closes the channel, the server resumes
recovery on the ISI queue without replaying the write.

Generate a fresh phonebook_fixture.py --reset-write profile for each run.
Use the extended menu and add the indicated QEMU property with -global.

| Guest | Property | After reset | Storage check |
| --- | --- | --- | --- |
| refreshext | gsm-sim.drop-record-response=1 | EXT1 record 3 is an orphan. Alice remains in ADN slot 2. | --verify-lost-extension STORAGE |
| refreshlost | gsm-sim.drop-record-response=2 | ADN slot 1 contains the full new number using EXT1 record 3. | --verify-reset-write STORAGE |
| refreshdetach | gsm-sim.drop-record-response=2 | The toolkit owner closes before E2/04. A second channel receives SIM Ready and the reopened channel can read EF_LP. | --verify-reset-write STORAGE |

Before the fix, refreshlost stopped at check 39 despite the correct stored
records. Both guests now check DD/10 status FB, card and file status 07,
PN_SMS cause 0A, reactivation and the exact contact reply. Both returned
zero and each storage comparison matched all 276 records. A transport failure now reports an unavailable card instead of a full directory. A missing reply alone does not establish whether the write committed.

### Transport recovery without a toolkit Reset

After a transport failure in an active session the card layer queues a
recovery callback on the server thread. This lets the failed request finish
before the next activation. A pending proactive Reset with a live route
keeps its E2/E3 handshake. Otherwise the server tries one new activation,
clears PIN2 authorization, cancels remaining phonebook work and reports
the resulting card state. Activation failures cannot schedule themselves.
The toolkit uses the saved sender header only while that session still owns
the route. It sends a new terminal profile after the card becomes usable.

Build transport.mmp, transportpin.mmp or transportabsent.mmp. For each,
generate fresh storage with sms_fixture.py --smsp. Enable CHV1 in the PIN
fixture only. Set gsm-sim.refresh-menu=on and gsm-sim.drop-record-response=1.
For the absent case also set gsm-sim.atr-skip=1 and gsm-sim.atr=none.
No guest selects Reset. Each starts a bulk delete and expects BD/04 status
1C when the response to the first write is lost. Run sms_fixture.py
--verify-interrupted-clear STORAGE after each boot.

All three guests returned zero. Only SMS 1 was erased and the other 19
records matched the original bytes. With a responsive card the guest
received EF ready and a new menu on transaction 2, then read an empty
first slot and the original second message. The PIN case required a fresh
verification before those indications. The silent card reported C1 status
06. The bulk operation never resumes automatically.

### Single SMS record recovery

For a single SMS write, delete or mark-read request, the server can check
the outcome before replying. On transport loss with a known IMSI and no
pending proactive Reset it takes over the queued recovery, activates once
and reads the requested slot directly. Success requires a readable card,
the same IMSI and an exact match of all 176 bytes. A locked or absent
card, a changed identity or a read failure cannot confirm the write.
The server sends the operation result before the new session indications.
It never resends UPDATE RECORD.

Use the transport profiles above with the corresponding single-record
guests. The single.mmp guest expects BD/04 status 01 after dropping the
first reply. singlepin.mmp and singleabsent.mmp expect status 1C despite
the persisted deletion. All three guests returned zero and storage checks
found only slot 1 erased. For singledrop.mmp replace drop-record-response
with gsm-sim.drop-record-command=1. The guest received 1C, read the
original message after recovery and returned zero. All 20 SMS and three
SMSP records remained unchanged.

For BC/03 build [smsdrop.mmp](baseport/drivers/isi/test/smsdrop.mmp)
as `isismsdroptest.exe` with fresh disposable sms_fixture.py --smsp
storage and gsm-sim.drop-record-command=1. The guest tries to replace
the first incoming SMS with a submitted message and expects BD/03
status 1C. Expect `ISI SMS write regression result 0` and compare
all files in the saved card against the original fixture.

With fresh sms_fixture.py --smsp storage, smswrite.mmp also passed with
drop-record-response=12 (first write after clearing 11 occupied slots),
16 (mark slot 5 read after the leap-day check) and 20 (reset slot 8
status to zero). The verifier matched all 20 EF_SMS records after each run.

With the single.mmp card profile and an uninstrumented RM-170 hybrid,
open Messaging > Options > SIM messages. Delete ABCDEFGH (slot 1, third
displayed). Before readback, the UI reported General: System error and
kept the stale entry until the list was reopened. After readback it
automatically listed three messages without the error. Reopening the list
confirmed those three messages. Both runs erased only slot 1.

### Reactivation failures

For refreshfailed and refreshabsent generate a fresh card with
`python3 baseport/drivers/isi/test/sms_fixture.py --refresh-als >build/simcheck-sms.json`.
This adds the auxiliary line (A4 in 3F00/7F40/6F9F) to the single-file
fixture. The guests read it before the first card status query. After
Reset the same request must return 07 or 06 without the cached line.
For refresh use the usual --smsp profile. Enable gsm-sim.refresh-menu=on
and gsm-sim.atr-skip=1 with one additional override from the table.
The first activation is normal.

| Guest | Additional override | Result |
| --- | --- | --- |
| refreshfailed | `-global gsm-sim.atr=3F` | Unsupported inverse convention, rejected (07) |
| refreshfailed | `-global gsm-sim.atr=00` | Malformed initial character, rejected (07) |
| refreshfailed | `-global gsm-sim.atr=3B` | Missing format character, rejected (07) |
| refreshfailed | `-global gsm-sim.atr=3B10` | Partial ATR, rejected (07) |
| refreshfailed | `-global gsm-sim.atr=3B800181` | T=1 unsupported, rejected (07) |
| refreshabsent | `-global gsm-sim.atr=none` | No response, disconnected (06) |
| refreshabsent | `-global gsm-sim.atr-delay-us=1200000` | Disconnected even after waiting past the scheduled byte |
| refresh | `-global gsm-sim.atr-delay-us=850000` | Successful reactivation and new menu |

The [ETSI SIM test vectors](https://www.etsi.org/deliver/etsi_ts/151000_151099/15101001/04.05.00_60/ts_15101001v040500p.pdf#page=2201)
use 3B for direct convention and 3F for inverse convention. The driver supports only direct
convention. It validates TS as soon as the first byte arrives. Previously a lone 3F timed out
waiting for T0. To check the underlying errors, boot the standalone toolkit extension with
the same ATR overrides without atr-skip. The extension logs the card open result before
failing initialization on negative results. Observed 3F → KErrNotSupported (-5),
00 → KErrCorrupt (-20), 3B → KErrTimedOut (-33) and none → KErrNotFound (-1).
The default virtual SIM completed the toolkit test with 0.

Both failure guests check cancellation of the outstanding search,
E3/04 status FB, the security indication and denial of the previous
session's EF_LP. Before the fix a stale empty terminal response was
accepted after activation failed (step 34). The toolkit now keeps a
pending reset acknowledgement only when opening the card succeeded.

### Service provider name

NOKIATSY f81bea52 sends PN_SIM 21. At f81beabc it checks service 2C and
reads ISIMSG field 155 (f81a2fe0, 36 bytes at frame offset 12). The 22
reply contains a zero-terminated 17-unit big-endian UCS-2 buffer followed
by two display flags. Decode the SIM alpha identifier using the phonebook
codec. The client then requests 21/01 at f81beb3e. The virtual profile
has no provider display list. Status 24 completes this optional query
(f81becb4). In S60, E2/01, 21/2C and 21/01 were followed by terminal
response 01 01 00. This checks refresh completion, not the name shown
in standby. The guest checks both flags, the unchanged name, absent
files, and two successive changes in one session.

### CPHS operator name

On SIM Reset RM-170 sent 21/2C, 33/3E and 21/01 in order. Each request
was 12 bytes including the header. NOKIATSY at f81cd284 builds 33/3E.
The handler at f81cd83c reads ISIMSG field 156 only on status 01.
At f81a2ef4 this is 50 bytes at frame offset 12. The client scans for
a zero code unit and otherwise retains the whole name. Mapping this
request to ONS is inferred from this layout and the later Nokia
CMmNetOperatorNameHandler::UiccOperatorReq implementation.

[CPHS 4.2, page 12](https://support.nowsms.com/discus/messages/1/Cphs4_2_generic-69969.pdf#page=12)
specifies DF GSM 6F14 with CHV1 read access and ADM updates. Decode the
unpacked GSM default alphabet, rejecting non-FF data after padding.
Return up to 24 UCS-2 units and zero-fill the 25-unit field. The raw BA/64 read
retains the original bytes. SPN 6F46 and its display flags are separate.

The cphs guest returned 70 before the change. It now checks @A^€£ and
the original 32 bytes including FF padding. The sim, startup and simpin
guests check status 24, 06 and 02 respectively. The refreshmulti guest
uses 26 letters and 228 FF bytes. After each of two refreshes it checks
that 34/3E ends at X followed by a zero unit while the SPN display condition changes.

A second NOKIATSY consumer at 0xf81d0728 searches field 156 for zero
and uses the result as its descriptor length at 0xf81d07b8. A full
unterminated name caused USER 11 in CTelServer. With the long 6F14
fixture and the short RM-170 CBMID, Reset returned to Menu and Info
opened again after the fix.

### RM-170 service provider name

For 21/2C on a ready card the RAP3 size callback at 0x2dbb00 reserves
40 bytes including the transaction and message IDs. The 48-byte frame
contains 17 UCS-2 units at offset 12 and two display flags at 46 and 47.
With an unreadable EF_SPN or a name starting with 00 or FF, the handler
at 0x2dbb3e leaves status 24 and the 36-byte field clear. The separate
21/01 display list query still gets a short response.

The first flag is bit 0 of the display condition. The second is 1 unless
SST service 56 is active, in which case it is bit 1. Running the donor
handler with a simulated file read and condition 01 produced flags 01 01
with the ten-byte SST and 01 00 with C0 in SST byte 14. The virtual SIM
only exposes the ten-byte table.

With cphs_fixture.py --rm170 and GSM off, Virtual SIM > Reset returned
to Menu. NOKIATSY read flags 1 and 1 at 0xf81beadc and 0xf81beaf6.
At 0xf81beb34 its descriptor held ABCDEFGHIJKLMNOP, length 16, followed
by a zero unit. This checks decoding through the TSY. Standby rendering
on a registered network remains unverified.

### RM-170 profile and SIM services

On initialized C: with cphs_fixture.py --rm170 and the virtual SIM, the
launcher displayed Virtual SIM in Offline. Opening it briefly displayed
"SIM services not available". The process changes its name to SIM services
(UID 101F4CE0) and exits normally with reason 0. SatServer requests 40,
8 and 42 completed successfully. Selecting General via Play/Pause (F6)
showed "Unable to change profile" and fell back to Offline after about
ten seconds. DOS object 18 sent PN_MTC 04 at tick 23429 during the switch.
The modem previously rejected both 04 and 0B at startup.

NokiaDSY f81b78b8 dispatches 67 to f81b779e and 6E to f81b7608. Both
handlers accept field 4 values 00 and 06. The running modem acknowledges
POWER_ON and STARTUP_SYNC with 00 unless shutdown is pending. These
handshakes do not change the radio state. The startup guest checks both
replies while RF is inactive and confirms that the network still reports
power off until a separate NORMAL state request.

With both replies implemented, the E50 stayed in General and the original
SATUI opened Virtual SIM, displayed Info, and showed the card's DISPLAY TEXT
after selection. On the final uninstrumented build, dismissing the text with
OK and selecting Info again displayed it a second time without restarting
SATUI. The radio backend remained disabled throughout. This covers
the menu path in the emulator. See the separate REFRESH checks above.

### PN_SIM service queries on RM-170

On a ready GSM card, 13/xx returns 14/xx and status 01 for an available
service, 50 for a known unavailable service or FA for an unknown selector.
RAP3 at 2DC2B0 uses the 55 pairs at 30D970 and the GSM mapping at 30C8F0.
Selector 07 checks service 7. Selector 25 always succeeds on this path,
even with service 38 disabled. The common dispatcher echoes the selector
at 2D6AFC. Menu selection and proactive SIM use 1B and 1D respectively.

Selector 11 adds a 12-byte summary. The packer at 2DC0CC sets the first
pair to 11 binary, omits services 8 and 20, swaps the positions of 23
and 24 and of 25 and 26, and stops after 28. Apart from the first
pair, only active services are set.
Reading EF_SST via BA/64 still returns the original bytes.

The sim and smspmissing guests check the summary with service 12 on
and off. A diagnostic guest compared all 256 selector replies on each
of two synthetic tables against the donor handler running in Unicorn
with 2E80FC returning 3. For FF3FFF0F00003003000C the summary was
FF3FFF0F0000300000000000. For 3C30C00300300300CF30 it was
3F30C00300C00C0000000000.

On RM-170 with GSM off, the same control C: and IMSI, the menu
had no Virtual SIM item with EF_SST FF3FFF0F00000000000C.
Restoring services 27 and 29 together (FF3FFF0F00003003000C)
restored Virtual SIM and Info displayed the card details.

### SIM Toolkit registration

SIMATKTSY f81f58e2 calls f81f94de. It builds PN_SMS 06 using action 01 and one 0D subblock of type 07 with zero parameters.
The observed C3 request came from CTelServer, which also registers all-TPDU routing with transaction 02.
The service identifies the requested route by the subblock. Transaction numbers are echoed without affecting ownership.
The smsp guest checks separate owners, both routes held by one session, selective release, close and a malformed type 07 block.
This covers registration only. Dispatch of incoming SMS to the SIM still requires an incoming message source and a card envelope.

After a PN_SIM service 24 response, SIMATKTSY f81f7f8e sends PN_SMS 25 with 00 55 on available or 01 55 on unavailable.
The branches set or clear a local flag at f8202db6 and f8202dbc. The latter request was observed with transaction C6.
Selector 24 now follows EF_SST service 37 (MO SMS control, byte 10 bits 1 and 2). The default profile returned 01 55 and
the virtual card with final SST byte 0F produced 00 55 from the session owning the toolkit route.
The service accepts a matching configuration from that session with WriteDeviceData. Release or detach clears the setting.
Response 26 and its cause codes are model choices. No corresponding response handler was identified in the E50 SAT dispatcher.
The smsp profile enables service 37. The guest verifies the selector, conflicting configuration, acceptance and release.
The sim guest checks the default inactive service. The ordinary RM-170 build reached standby with service 37 active.
No outgoing radio path consumes the setting yet. No SMS was sent.

### Cell broadcast subscription for SIM data download

RM-170 SIMATKTSY at f81f7c94 sends PN_SMS 0E after reading EF_CBMID. The observed payload
`01 0C 00 02 00 00 10 10 01 02` sets mode 0C with two allowed subjects, 1001 and 1002.
The six-byte header holds action, mode, list type, subject count, language count and range count.
The loop at f81f7d0c writes the high bytes first, then the low bytes. The 80-byte list fits 40 subjects.
Ignore unused FFFF pairs as specified in [GSM 11.11 section 10.3.26](https://www.etsi.org/deliver/etsi_ts/100900_100999/100977/08.14.00_60/ts_100977v081400p.pdf).
The client handles 0F at f81f7c18. ISIMSG f81a421a reads field 33 at frame offset 10 for this response.

The SMS service keeps the subscription separate from all-TPDU routing. Both require NetworkServices
and ReadUserData. A successful reply commits the subject list under the router lock. Release or
session close clears ownership. Set was observed on RM-170. Release, cause 07 for a competing
session and cause 02 for malformed lists are model choices pending comparison with a Nokia modem.
The smsp guest covers split lists, 40 and 41 subjects, ownership, release and disconnect.
Startup covers permission denial. The short CPHS fixture registered two subjects with the stock TSY
and reached standby. Incoming broadcast delivery and SAT envelopes remain open.

## Card services beyond startup

| Area | Baseline | Work required |
| --- | --- | --- |
| Status and lifecycle | C0/C1 card and PIN queries, EF ready indication, 08/11 security state. RM-170 gets one ready indication per subscription on card status or successful PIN verification. Repeated polls, late subscription and channel reuse covered. | Reset during search or allocation, failed reactivation and lost EXT1 and ADN responses covered. Replacement between boots and recovery without a pending toolkit Reset passed in ISI tests. S60 Messaging recovered from a lost reply on a single delete. |
| Identity and files | 1D/1E IMSI, 21/22 provider name, 33/34 operator name, BA/BB whole-file and ranged reads of LP 6F05, ONS 6F14, SST 6F38, SPN 6F46 and CBMID 6F48 under 3F00/7F20. 3B/3C compares the last subscriber. Recent SIMs are tracked across ordinary RM-170 boots. | S60 Contacts after PIN verified for new, unchanged and returning subscribers. SPN length, denied reads and TSY display flags verified. Standby rendering requires network registration. |
| PIN and lock state | PIN1 verification, change, enable/disable, PUK1 recovery, retry count and blocked reporting. PIN state is separate from ability to read protected files. | PIN enablement remains set after successful verification. PIN2 change and PUK2 recovery passed on virtual storage. PIN2-protected FDN changes passed in Contacts. One card operation per valid user action, no automatic retry after uncertain completion. Keep capability checks and clear sensitive buffers. |
| Phonebook | DF TELECOM record reads, capacity, ADN import, individual updates and full ADN deletion, EXT1/EXT2 reads and writes, FDN status, switching and entry updates, own number reads. | Access with b3 set on invalidated EF_ADN passed across restart. Interrupted S60 edit preserved the old contact. Manual retry, delete and new contact passed. |
| SMS and indicators | PN_SMS multi-record parameter reads, writes and missing service in emulation. 2B/2C and 2D/2E read and update CPHS files in emulation. | SMS status changes and empty slots verified on disposable cards. All five BC services verified with missing EF_SMS simulated via GDB. S60 displayed both CPHS indicators after guest writes. |
| SIM Toolkit | S60 opens the virtual SIM menu and displays Info. The guest exercises terminal profile, FETCH, ENVELOPE and terminal response. | Menu presence checked with services 27 and 29 off and on together. Recovery after an EF_SST read failure passed in the ISI guest. |

The virtual card model in the sibling emulator, `qemu/hw/smartcard/gsm-sim.c`, includes DF TELECOM, ADN, FDN, MSISDN, SMS, SMSP, SST and AD. SPN, CBMID and CPHS are optional storage entries. The optional Orange dynamic flags file also enables DF 7F40. The current guest [card code](baseport/drivers/isi/simcard.h) also reads linear EF_SMS, EF_SMSP, EF_ADN, EF_FDN and EF_MSISDN records. Keep file operations serialized across SELECT and the following command.

## Verification matrix

Run the [RM-170 build](README.md) with the same donor and v45 base. Use one reusable writable test image in `build/`. Compare like-for-like first boots and subsequent boots separately. Record reset, ATR result, first file server work, ETel request and completion, startup sound, first usable prompt, complete standby and first Menu response. Time spent waiting for human input is separate. Record actual measured times and the largest synchronous gap.

| Case | Required observations |
| --- | --- |
| No SIM | Disconnected status 06, no PIN prompt, Offline desktop and Menu. No minute-long ALS stall. Preserve the existing startup security response 05 13. |
| Virtual card, PIN disabled | Present, correct identity and files, no false change on repeated boots. No forced Offline fallback. No minute-long Telephone stall. |
| Virtual card, PIN enabled | Prompt before protected access. Invalid input leaves attempts unchanged. Valid user verification enables reads and readiness. Verify the blocked and recovery UI separately on disposable fixtures. |
| Optional services | Missing SPN and ALS, then valid SPN and each supported line. Test truncated frames, unsupported services, absent records, malformed file metadata and a closed client. No panic or stuck IPC. |

Existing guest fixtures to extend and run individually:

- [startup.cpp](baseport/drivers/isi/test/startup.cpp) — no card, expect `ISI startup regression result 0`.
- [sim.cpp](baseport/drivers/isi/test/sim.cpp) — virtual card, expect `ISI SIM regression result 0`.
- [als.cpp](baseport/drivers/isi/test/als.cpp) — virtual card with `cphs_fixture.py --auxiliary`, expect `ISI ALS regression result 0`.
- [cphs.cpp](baseport/drivers/isi/test/cphs.cpp) — virtual card with the CPHS profile above, expect `ISI CPHS regression result 0`.
- [hplmn.cpp](baseport/drivers/isi/test/hplmn.cpp) — virtual card with `--sim-operator 310267`. Check EF_AD and the three-digit MNC response `13 70 62`. The standard SIM fixture checks `00 F1 10` for 001-01.
- [blocked.cpp](baseport/drivers/isi/test/blocked.cpp) — build blocked.mmp or unrecoverable.mmp and generate the matching storage file with `python3 baseport/drivers/isi/test/blocked_fixture.py blocked` or `unrecoverable`. Use the default virtual SIM with that file. Both guests must print `ISI blocked SIM regression result 0` and leave the file byte-identical.
- [pin2.cpp](baseport/drivers/isi/test/pin2.cpp) — generate fresh disposable virtual storage with `python3 baseport/drivers/isi/test/blocked_fixture.py pin2`. Use the same synthetic IMSI as simpin. Build pin2exhausted.mmp with the pin2exhausted profile to check permanent rejection and byte-identical storage. Expect `ISI PIN2 regression result 0` in both runs.
- [pinsettings.cpp](baseport/drivers/isi/test/pinsettings.cpp) — use fresh disposable virtual storage with the PIN1 profile used for simpin and full counters. Expect `ISI PIN settings regression result 0`. Verify PIN1 is enabled with the replacement value and CHV2 is unchanged.
- [recovery.cpp](baseport/drivers/isi/test/recovery.cpp) — generate fresh storage with blocked_fixture.py blocked. Use the disposable virtual SIM only, with the same test IMSI as simpin. Expect `ISI SIM recovery regression result 0` and verify the persisted CHV1 state before reusing the file.
- [simpin.cpp](baseport/drivers/isi/test/simpin.cpp) — use --sim-imsi 001010123456789 --sim-pin1 1234 on a disposable virtual card only. This fixture deliberately submits a wrong PIN. Expect `ISI SIM PIN regression result 0`. Never run it on a physical card.

Add independent expected ISI bytes for each supported state. Exercise the original S60 clients as well as the fixtures. A passing fixture does not establish that the TSY released a pending request.

## Evidence and compatibility

The E50 traces above are the basis for priorities. The following references supply names and comparison implementations. Confirm wire layouts against this donor before treating them as stable.

- [https://github.com/SymbianSource/oss.FCL.sf.os.cellularsrv/blob/master/telephonyserver/etelmultimode/INC/secure/ETELMMCS.H](https://github.com/SymbianSource/oss.FCL.sf.os.cellularsrv/blob/master/telephonyserver/etelmultimode/INC/secure/ETELMMCS.H) — ETel IPC names, including 20026 and 22006.
- [https://git.kernel.org/pub/scm/network/ofono/ofono.git/tree/drivers/isimodem/sim.h?id=00c3cb1](https://git.kernel.org/pub/scm/network/ofono/ofono.git/tree/drivers/isimodem/sim.h?id=00c3cb1) — legacy ISI numbers. See also `read_dyn_flags_req` in the matching `sim.c`.
- [https://github.com/SymbianSource/FCL.sf.incubator.modemadaptation/blob/dbb0929/adaptationlayer/tsy/nokiatsy_dll/src/cmmphonemesshandler.cpp](https://github.com/SymbianSource/FCL.sf.incubator.modemadaptation/blob/dbb0929/adaptationlayer/tsy/nokiatsy_dll/src/cmmphonemesshandler.cpp) — newer UICC ALS handling. The E50 uses the older PN_SIM interface.
- [https://www.etsi.org/deliver/etsi_ts/151000_151099/151011/04.02.00_60/ts_151011v040200p.pdf](https://www.etsi.org/deliver/etsi_ts/151000_151099/151011/04.02.00_60/ts_151011v040200p.pdf) — GSM SIM–ME interface, 3GPP TS 51.011. Use for card behavior, not Nokia IPC numbering.
