# RM-133 DSP Bridge on the Siemens EL71

The guest ARM driver Hwa implements the OMAP DSP Bridge interface consumed by the unmodified RM-133 Bal and Gwc libraries. Hwa owns the Nokia processor, node, stream and notification state. The shared PMB8876 kernel driver owns the physical DSP, its Siemens Mask/User ROM, command pipes and shared memory for both audio and GSM. Board-specific output routing belongs to the Siemens board and PASIC drivers.

## Evidence and operation mapping

| RM-133 operation | Proposed EL71 behavior | Evidence and remaining verification |
|---|---|---|
| Processor load (0x04000002) | Read and validate the supplied DOFF header, target, section bounds and registration data. Bind recognized definitions to ARM services for the channel. Publish the prepared state after successful validation. | Live hybrid reaches this call after four registrations and three node lookups. The executable sections target TI C55x. |
| Processor start (0x04000003) | Validate the processor attributes, require a prepared image and check current Siemens runtime availability before exposing the running processor. Keep boot/reset under the shared DSP owner's control. | The original PDD changes its processor state here. The EL71 kernel can issue READ_DSP independently of Nokia. Cached silicon identity alone cannot establish runtime liveness. |
| TestServer NodeExecute (0x08000007) | Create an ARM diagnostic endpoint with the requested streams, buffer ownership and message queue. Complete execution when it can accept work. Arm the listener (0x08000005) separately. Implement cancel and teardown, including a close while a request is pending. | RM-133 MmRmServer checks the execution result. The C55x node issues a stream buffer and waits. No diagnostic message has been observed as a prerequisite to this initialization. |
| TestServer version service 2 | Generate the verified 0x81 response layout from the identity defined for this compatibility service. Resolve what the RM-133 client requires before selecting the advertised identity. | Donor returns its own build string 19060. The Teak mask/subsystem values describe different properties. |
| Raw PCM playback | Decode the RM-133 stream format and buffer lifetime, configure the board route, submit PCM through the existing Siemens audio commands, and report consumed frames or errors. | EL71 BSP contains a concrete reference below. Trace the actual RM-133 messages, buffer format and end-of-stream ordering before assigning Nokia control numbers. |
| EAP routing, volume and codecs | Map confirmed Nokia operations individually to board routing and stock DSP capabilities. Record units, supported formats and error propagation per operation. | qembian supplies useful N95 and RM-132 leads. The observed message values and acknowledgements from those profiles need independent RM-133 confirmation. |

The four base-image definitions are three nodes (6130D910 EAP_TASK, 898FCE1D TESTSERVER_NOKIA, 66C49975 SYNCCLOCK_TI) and one processor (93FA56D0). They were identified from the .dcd_register and per-UUID sections of the RM-133 baseimage.dof. The 55 later registrations in MmRmDSPInitData.rsc describe a catalog, not 55 simultaneously required codecs. Unknown definitions may be catalogued; attempts to execute an unsupported service must return the actual error.

### Siemens PCM reference

The EL71 BSP sequence starts DCONF_PCMA (45) on pipe 2 with four words, 0280 D6DB 0280 0400. The board uses one 640-word mono block at D:D6DB. The MCU publishes a filled block with communication bit 8 and waits for the DSP to clear that bit before refilling. The AFE profile is 8 kHz and the I2S profile is 44.1 kHz. A successful command submission and a consumed block are separate events. The existing base port's KSharedWords = 0x600 staging limit does not cover the PCM block at offset 0x6DB. Verify the full physical mapping and reserve disjoint transport, audio and GSM regions before exposing buffers.

The board configuration uses Siemens-specific commands and completion conventions. DConfJTab (43) does not preserve the usual negated command value. The EL71 audio profile also uses USER_14 (50), which the extracted 0800 vector rejects and the 0801 vector routes to an implementation. The BSP mask list alone is insufficient to qualify that profile on 0800. Port clock and DSP setup under the shared owner's arbitration; a standalone audio test can issue IDLE and reset job tables while a live GSM client may own work.

Local evidence in pmb887x-emu: bsp/unit/dsp/audio/board/siemens/{el71.c,commands.c,commands.h}, bsp/unit/dsp/audio/pcm.c, bsp/unit/dsp/audio/afe-playback/test.c, bsp/rom/dsp/el71/README.md. RM-133 disassembly and hybrid observations are recorded in .memory/debugging-techniques.md. For generic node and notification semantics see the [TI DSP/BIOS messaging design, pp. 139–140](https://software-dl.ti.com/dsps/dsps_public_sw/sdo_sb/targetcontent/DSPLink/1_65_02_09/exports/dsplink_1_65_02_09/dsplink/doc/design/LNK_031_DES.pdf#page=139). Nokia control numbers come from the donor.

## Delivery order

1. Implement prepared/running state in Hwa. Test the real image, malformed and truncated DOFF, start before load, runtime failure and detach. Trace what the original client sends after processor start.
2. Implement the TestServer endpoint and listener. Capture TestServerGwc::Init, MmRmServer rendezvous and the next Starter state in a single hybrid boot. Record the first real post-start message, including its payload and owner; prioritize the service requested there.
3. Bring up one confirmed raw PCM stream end to end using the stock EL71 firmware. Compare samples, rate, consumed length, cancel and end-of-stream against the focused board test. Verify audio/GSM resource sharing and qualify each mask and output route separately.
4. Extend the mapping with EAP and encoded formats as their RM-133 messages and Siemens capabilities are verified.

## Historical USER_0 experiment

The earlier two-word probe was an isolated experiment. The production bridge uses the stock Siemens command interface. The observations are retained below for reference.

## Placement and command research

Addresses below are DSP word addresses. In the pmb887x-emu checkout, bsp/rom/dsp/el71/{0800,0801}/map.tsv records each load, and the adjacent firmware.txt files show the startup code. The common dispatch table occupies P:1FC0..1FFF. USER_0 is command 64, at P:1FFA..1FFB. Its original branch words are 4180 2894 on mask 0800 and 4180 28D7 on 0801.

On 0801 the contiguous program load ends at P:1A58. The startup instructions at P:002D..0039 compute 0329 + 1730 = 1A59 and fill through 1FBF with the word from D:776F. Thus a handler placed in that gap by PLOAD before BRANCH would be overwritten. Later at P:0062 the startup also writes a program vector word. On 0800 the contiguous load ends at P:0647; execution calls into Mask ROM during initialization. The load map alone gives no lifetime guarantee for the remaining RAM on either mask.

The Infineon PMB 7870 Firmware Manual, rev. 1.01, sections 3.3.30 and 3.3.31 describes WRITE_PROG and READ_PROG. EL71 evidence for the parameter order and result convention is in bsp/unit/dsp/hle/runtime-transport.c and bsp/unit/dsp/lle/commands.c. Its runtime-transport fixture at P:0F80 is inside the stock 0801 program and cannot serve as a placement precedent. The isolated test in bsp/unit/dsp/lle/commands-0801.asm replaces startup and exercises a handler using the parameter pointer in r0.

## Experiment on stock 0801 User ROM

A disposable TextShell image ran the stock 14742-byte User ROM and used pipe 0 after its normal READ_DSP probe. It first read both original vector words and invoked command 64 with A55A in the first parameter. It then used WRITE_PROG to install a two-word handler directly in that slot:

    mov r0 [r0]      // 1800
    ret always       // 4580

The effective parameter address on pipe 0 was D:D006. The observed word change demonstrates execution. The original slot and its command rejection were checked again before the final READ_DSP.

| Observation | Result |
|---|---|
| READ_PROG before installation | 4180 28D7 |
| Original command 64 | status 0000, parameter A55A |
| WRITE_PROG then READ_PROG | status FFDE then FFDD, words 1800 4580 |
| Command 64 with the handler | status FFC0, parameter D006 |
| Restore then READ_PROG | words 4180 28D7 |
| Original command 64 after restoration | status 0000, parameter A55A |
| READ_DSP after restoration | success, mailbox value 0200 |

This experiment exercises command dispatch and return on an emulated 0801. It allocates no external program area and establishes neither a resident node nor compatibility under GSM or audio traffic. Hardware and mask 0800 need separate runs.
