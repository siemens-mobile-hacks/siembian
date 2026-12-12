# RM-133 DSP bridge bring-up plan

The first milestone is for the stock TestServerGwc::Init to return successfully and for MmfAudioServer::MmRmServerThread to signal readiness in the same EL71 hybrid boot. Record the next Starter state or the owner of its next wait. White-screen appearance is insufficient evidence.

## Original starting point

On the 32 MiB EL71 hybrid with Mask ROM 0801, the serial log shows Hwa opening the shared Teak driver (0801/e101), registering four base-image objects and resolving all three node definitions. The next request, ELoadImage, returns KErrNotSupported in baseport/drivers/s60hwa/ehwa.cpp. This baseline locates the original failure. Mask 0800 and a physical EL71 still need separate verification.

## Verified on the EL71 32 MiB hybrid, Mask ROM 0801

- Hwa validated the 216552-byte RM-133 DOFF, resolved its four DCD registrations against their definition sections and entered Running after a live Siemens READ_DSP.
- The donor resource describes 55 external registration attempts. The first boot capture recorded 53 one-object registrations reaching Hwa after processor start. Bal opens each component file before registration. The two remaining entries have not been attributed to individual paths.
- A second channel opened by TestServerGwc successfully looked up TESTSERVER_NOKIA in the shared catalog. It mapped a 4096-byte buffer with processor control 0x0400000a, then allocated, created and executed the node and armed its listener.
- Before the ISI fix, TestServerGwc::Init returned zero at 0xf83cbe3c. The first audio request was `00 00 6c 0b 06 00 00 24 00 00 01 00`. It reached NotIdentified. MmRmServerThread timed out with -33 after 4800000 microseconds while waiting for !AudioServer. Property 0x101f8766/0x41 stayed at 201.
- The request path runs through MmRmServer, AudioServerProxy ordinal 43, AudioServer.dll, Lac ordinal 15, Aamm and IscApi. Two clients could open ISC channel 36 and the first one received the other's reply. Aamm retries channels 36 through 42 on KErrAlreadyExists at 0xf82a3cf6. IscApi marks the channel open before issuing the asynchronous control, so the duplicate must fail at logical channel creation.
- In the corrected boot, resource 0x77 kept channel 36. Aamm opened resource 0x0b on 37. The response handler at 0xf82a452a takes the client ID from byte 10 of message 0x01. The service binds it to the ISC session. DosServer later opened types 0x01, 0x0a and 0x03 on channel 24.
- Lac sent two 0x14 requests for device 0x05, parameter 0x0d. The sequence at 0xf82a6fea implies AND (operation 4, mask 0xfff1) followed by OR (operation 3, value 0). The service keeps a shared 16-bit mask and replies with 0x15 after applying a whole request. A negative response (0x16) during startup caused !AudioServer to exit. The mask has no physical output route yet.
- The !AudioServer wait returned zero at 0xf84a8df0. Hwa then allocated EAP_TASK (UUID prefix 6130d910) from the validated base image, created and executed the node and armed its listener. The boot trace contained no EAP payloads.
- In the same boot, MmRmServerThread signalled readiness at 0xf83cb9e0, the creator's wait returned zero at 0xf83cbab2 and MmfAudioServer.exe completed its process rendezvous with zero. EikSrvs, PhoneServer, Startup and SysAp also reported readiness. The kernel property dump showed 0x101f8766/0x41 at 202 and Starter subscribed to it.
- DosServer's later 0x11 request for device 0x06, parameter 0x01 receives a 0x13 failure with the requested pair. Its value is unknown. The trace establishes audio server startup only.

## RM-133 startup without a SIM

The following observations are for the EL71 32 MiB hybrid, Mask ROM 0801, with no SIM and GSM disabled.
They describe the donor protocol consumed by the base port.

- NokiaDSY uses ISC channel 24. SIM status (0xc0), IMSI comparison (0x3b), reads 0x2b and 0x2d and the service table read (0x31 on channel 7) report SIM_SERV_SIM_DISCONNECTED (0x06). The separate security query 0x08/0x11 describes a phone with no active code request. NokiaDSY at 0xf82da2d6 consumes both bytes of 0x12. A SIM error in the first byte left SAE at 0x100052f0 = 3. SEC_STARTUP_OK (0x05) with inactive state (0x13) delivered event 0x333 and SAE set 0x101f75b6/0x100052f0 to 1.
- The TSY reads the alternate line service feature in PN_PHONE_INFO sub-block 0x47 before querying the SIM service table. The port has no alternate line. Unknown feature requests return INFO_NOT_SUPPORTED. The network has no SIM and packet data is detached with no contexts. Message layouts follow infoisi.h, net_modemisi.h and gpdsisi.h in the Nokia modem adaptation. The 4-byte NET_MODEM_REG_INFO_COMMON from the newer header caused USER 21 in CTelServer. Returning NET_CAUSE_NO_SIM avoided the panic but the TSY kept requesting registration and radio technology. The S60 3rd Edition layout uses an 8-byte common block and a 24-byte GSM block. The port reports GSM with no serving cell, status 6 without a SIM or 8 with RF inactive.
- CLDSYSelftestServiceLogic at 0xf82d7b36 sends 0x35/0x02 for group 1, 0x35/0x00 for group 2, 0x35/0x02 for group 4, then 0x59/0x42 (CStEpocIsiMsg). ISIMSG ordinal 354 reads byte 10. The original group definitions are unknown. The Siemens port reports the DSP boot result for group 1, runs a live READ_DSP mailbox check for group 2, reads the factory IMEI for group 4 and checks the battery gauge for the EPOC request. The driver reads each result at request time because the ISI extension can start before the DSP extension. A failed check returns 0x0c. Unrecognized groups and messages receive the common ISI rejection.
- Without the EPOC reply the self-test timer selected step 6, delivered result 2 and Startup published 250. With all four replies the trace reached step 5, delivered result 3 at 0xf92e2ef4 and Startup published 211. Startup waits at internal state 5 for 213 from Phone.exe (0xf91287ba).

### Telephone and the standby screen

- Phone.exe constructs an ECom component at 0xf91397c2. The call waits for DRMHelperServer and its connection to RightsServer. The BB5 key storage module calls SecEnv ordinal 17 and requires Nokia's secldd driver. The Siemens port has no BB5 security hardware. With that module installed, RightsServer caught KErrNotFound at 0xf8f28fda, waited two seconds and retried. The waiting client never got its startup signal.
- The hybrid excludes the hardware-specific DrmBB5KeyStorage.dll. The unmodified donor DrmKeyStorage loader at 0xf8f14c58 then selects the donor's DrmStdKeyStorage.dll from ROFS. Both load attempts and a successful lookup were observed. This configuration has no BB5 hardware-backed storage. The boot test does not exercise protected content.
- RightsServer read the factory identity and started DRMNotifier, RoapStorageServer and DRMClockServer. The last requested IMSI via ETel and blocked at 0xf8f344dc. The SIM 0x1d/0x1e reply for service 0x2d reported a disconnected card and ETel returned KErrNotFound. The plug-in loaded, Telephone published 0x101f8789/3 and set 0x101f8766/0x41 to 213. Startup advanced from state 5 to 10.
- LAC sent audio parameter writes for 05/08, 05/05, 04/02, 04/0c and 05/0d with operation 0 for assignment and 3/4 for OR/AND. A failed write (0x16) reached 0xf82a4516 and caused a LAC 0 panic at 0xf82a7bb4. The ISI model stores each parameter separately and commits a batch only after validating every sub-block. It treats 0x19 as releasing a parameter override, based on the calls at 0xf82a6fbc and 0xf82a70ca when LAC clears its cached values. The model restores zero on release. Hardware defaults and the actual audio path are unverified.

### Verified first boot

The observed sequence of 0x101f8766/0x41 was 201, 202, 211, 213, 212, 203.
Startup reached event 15 and the standby process set 0x102071c0/1 to 1.
The city list responded to Down. The right soft key skipped city selection, the navigation key accepted the time and the left soft key accepted the date.
After declining the tutorial, the Offline standby screen displayed the application shortcuts and calendar.
F5 opened Menu, Right moved the selection from Gallery to Camera and F2 returned to standby.
A second boot without GDB reproduced the city, time and date dialogs, the tutorial prompt, standby, Menu and return to standby.
The trace still recorded Faxmodem panic 3, UsbWatcher and usbman exits with -1 and CalendarServerThread exits with -11.
This check covers UI readiness and navigation. Calls, SIM access, packet service, protected content and audible playback remain unverified.

## Processor and EAP contracts

BridgeAPI ordinal 26 reads the processor definition from the type 1 DCD record and submits 0x5c bytes to Hwa.
The captured RM-133 request matches the nine fields after the leading 0400H in section 93FA56D0, followed by seven reversed address pairs.
The TI Bridge processor layout (dbdefs.h and dbdcd.c) identifies the first two fields as family 5500 and type 5510, and the pairs in the file as GPP physical and DSP virtual addresses.
Hwa checks the whole request against the prepared image before checking the live Siemens DSP.
Closing the loader invalidates every node, cancels its listener and discards queued replies. Other managers retain ownership of their own shared buffers.

EapGwc ordinals 8 and 2 build shared commands 0 and 5 at 0xf848db8e and 0xf848dc26.
The RM-133 DSP functions _EAP_init, _EAP_addComponent and _EAP_removeStream use 17 stream slots and a component table with 29 entries.
_EAP_NOKIA_tn_execute at 0x258ee4 sends an inline completion with zero status, the message argument and the opcode.
The ARM endpoint supports one or two exclusive components per stream with the three configuration words set to zero.
It rejects other configurations and unimplemented commands. The exclusivity checks and error codes are port policy.
The tests exercise ownership and release. No stock client playback has been verified.

## Focused regression

Build baseport/drivers/s60hwa/test/catalog.mmp for the Siemens SG2 variant. In a TextShell test ROM, install its executable as the shell, include ehwa.ldd and ehwaomap.pdd, and package the donor baseimage.dof as data at Z:\resource\plugins\baseimage.dof. The test reads the image directly from ROM.

The guest regression reported zero. It covers cross-channel lookup, malformed and truncated DOFF, retry with the real image, start before load, shared-buffer mapping and release, and TestServer execution. It also checks diagnostic mask update/read data, notification before and after a queued reply, cancellation, close with a pending listener, and rejection of the old node handle after reopen. It rejects oversized buffer, node and message descriptors, all-zero processor data and a mismatch in the last mapping. It checks EAP component conflicts, release, invalid requests and inline replies, then closes the loader with listeners on two managers. A separate GDB run forced the runtime readiness check to see a zero ready flag. Start returned KErrNotReady (-18) and the processor stayed out of Running. The diagnostic messages were sent by the test. The stock boot exercised node startup and subscription.

The [ISI audio regression](hybrid.md#focused-textshell-regressions) also returned zero. It checks exact frames, duplicate channel rejection, client ownership across close and reopen, discarding a requeued reply on the same handle, cancellation of both pending requests on asynchronous close, shared mask readback and rollback when the second block of a write fails.

## Implementation and acceptance

| Order | Request from RM-133 | Work and observable result |
|---|---|---|
| 1 | Load processor image, 0x04000002 | In Hwa, validate the supplied TI DOFF target, section bounds and catalog references. Associate the definitions with their ARM-side services and publish Prepared only after validation. Run the stock baseimage.dof and a truncated fixture. A failed load must leave the channel retryable. |
| 2 | Start processor, 0x04000003 | Check Prepared and decode the donor's 0x5c-byte attributes. Use a live READ_DSP through the shared PMB8876 driver before publishing Running. Exercise start before load, DSP failure and detach. Trace the next request in the hybrid. |
| 3 | Register and resolve external definitions | Follow MmRmDSPInitData.rsc through the existing catalog. Compare the observed registrations with the 55 entries in the resource and verify the UUID, type and path used for TestServer. A catalog entry describes availability for lookup. Execution requires an implemented endpoint. |
| 4 | Allocate and create TESTSERVER_NOKIA, then NodeExecute, 0x08000007 | Follow stock Bal's handle allocation, create completion and stream setup for UUID 898FCE1D. Establish the ARM-side diagnostic queue and buffer ownership before completing NodeExecute. Verify that TestServerGwc::Init returns its execution result and propagates setup failures. |
| 5 | Arm listener, 0x08000005, cancel, 0x08000006, and close | Deliver queued messages to the correct listener. Exercise a pending receive followed by cancel or channel close. Check one completion per request and successful reopen without stale handles or buffers. |
| 6 | Boot through the stock client | Capture processor start, node readiness, MmRmServer rendezvous and Starter's subsequent state or wait in one serial log. Record the first diagnostic or audio message actually sent, with its client, ID, payload, expected reply and completion order. If boot stalls, identify the outstanding request or rendezvous owner in the kernel dump. |

Use the TextShell catalog regression for the driver cases and the real RM-133 hybrid for client ordering. Hwa owns the Nokia-facing handles and protocol. The shared PMB8876 kernel driver owns Siemens command pipes, DSP memory and runtime lifecycle for audio and GSM. Use the existing Siemens Mask/User ROM pair for each version.

## TestServer messages to match against the boot trace

The RM-133 C55x dispatcher identifies the following services. Implement a service when its caller and reply contract are identified. The observed boot reached the modem audio request without sending a TestServer diagnostic message.

| Request | Donor operation | Evidence needed for the bridge |
|---|---|---|
| 0x02 | Software version | Reply 0x81 carries the donor build string 19060, packed high byte first. Check how the client consumes that identity. |
| 0x0d | Route message | Identify the destination and buffer ownership. |
| 0xd1 / 0xd3 | Read / update trace mask | Implemented in Hwa with four 16-bit words per mask group and replies 0x01d2 and 0x01d4. The guest regression checks both operations. |
| 0xd8 | Memory statistics | Reply 0xd9. Resolve counter fields and units. |
| 0xda | Load generator | Recover arguments and completion conditions if requested. |
| 0xdc | Memory allocation | Recover size, handle lifetime and failure reply if requested. |

## Following milestone

Trace the remaining EAP commands and the raw PCM clients during playback. Select one observed playback request and map it to the stock Siemens PCM command. Verify sample format, rate, block consumption and cancellation, and preserve concurrent GSM ownership of the DSP. Qualify the route on 0800 and 0801 separately. The [bridge research notes](teak-testserver.md) contain the EL71 command sequence and known differences between masks.
