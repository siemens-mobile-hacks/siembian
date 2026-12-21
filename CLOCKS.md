# PMB8876 clock tree for Simba

Scope: SG2 E71 and EL71, Siemens v45. The evidence sections below
describe the original research snapshot, including the pre-migration
Simba code. See [the kernel API](#kernel-clock-api) for current behaviour.

## Implementation status

The SG2 ASSP manages requests for camera, sensor XCLK, DIF transfers,
MMC commands, I2C transactions, serial ports, SIM, DSP, DMA channels
and the Bluetooth 32 kHz output. USB, USIF and SSC have profiles for
clock requests. This does not add drivers for those peripherals.

The first release gates CLKOUT2, CLK48M, CLK32 and their managed phases
on last release. It preserves inherited P1, P4 and CLK32 holds. The DSP
extension retains its clock for the resident DSP runtime. Audio and L1
still use SetClockActive for independent standby constraints.

| Retained input | Why the boot hold remains |
|---|---|
| FPI1 | Early console, break IRQ, UART configuration outside Start/Stop |
| AHB_PER | DIF panel PIO and controller setup outside transfer lifetimes |
| MMCI | PL180 setup, reset and power paths outside command lifetime. USIF shares this mux |
| DMA | Controller setup and unconditional DMAC_EN_CHAN read in idle |

FPI2, STM, FSYS and EBU stay under platform control. Do not remove
holds until the remaining access paths and wake sources have been
validated on the handsets. The IRQ split API and PRM adapter remain
optional design work. No consumer requires them for the current paths.

### Reproduce the checks

From the main checkout with the SG2 build environment prepared:

```sh
g++ -std=c++17 -Wall -Wextra -Werror -Ibaseport/pmb8876/inc -Ithird_party/pmb887x-dev/lib -Ithird_party/pmb887x-dev/lib/gen tools/test-clocks.cpp -o build/test-clocks
build/test-clocks
g++ -std=c++17 -Wall -Wextra -Werror tools/test-governor.cpp -o build/test-governor
build/test-governor
SIMBA_BASE_FULLFLASH=../clean-fullflashes/E71v45.bin tools/test-camera.sh
grep '^CLK ' build/camera.serial
```

The host test runs the production manager and CPU selectors against
register fixtures. The E71 TextShell diagnostic extension snapshots
a temporary CAMIF and XCLK request before the camera test starts.
It checks release as well as derived rates. The capture test then
uses the real driver lifecycle. Neither test measures the physical pin.
Read the **physical clock graph**, **firmware requests**, **board nets** and
**idle constraints** as four separate views. A requested rate code is not
a measurement. A disabled module interface need not imply a stopped engine.

## Evidence and how to repeat the checks

- **F** — Ghidra MCP, programs `/Siemens/EL71v45` and `/Siemens/E71v45`.
  Names are analysis labels. Cross-checked the tables independently in
  `../clean-fullflashes/{EL71,E71}v45.bin` as little-endian words at VA minus
  `0xA0000000`. Use the addresses below even when the program has no labels.
  The two local images have the ordinary ARM BIC at A054E788 / A0548540
  respectively. A previously documented patched EL71 is not a stock reference.
- **B** — `../pmb887x-emu/bsp/`, HEAD 911eaba plus local changes.
  `lib/data/modules/CGU.cfg` defines fields, `lib/data/pmb8876.cfg` lists module
  inputs and buses, `lib/cpu.c` is the frequency calculator. Each test path
  below is relative to `unit/`. Assertions describe expected observations.
  No fresh handset run is implied. Compare measurements against independent
  timebases, not just against the calculator.
- **Q** — `../pmb887x-emu/qemu/hw/arm/pmb887x/`, QEMU HEAD 0831352cbc
  plus local changes. See `cgu.c` (parent selection), `mod.c` (local CLC),
  `board/cpu_module.c` (default wiring), `board.c` (extra inputs and events),
  `board/timings/{memory,bus}.c` (access timing). Model behaviour is secondary
  evidence. The BSP and QEMU trees were dirty when inspected.
- **S** — Simba 453527c. Paths below under `baseport/pmb8876/` unless stated.
  Local research notes in `.memory/`: `dvfs-firmware.md`, `cpu-governor.md`,
  `rtc-power-sleep-firmware.md`, `bugs/el71-sccu-ref-startup.md`.
  The implementation supersedes older notes about a 3 ms tick or fixed SCCU reference.
- **D** — PDF page numbers below are 1-based. The PMB8876 brief is a block
  overview. The related PMB7870 v1.00 pp.136–142 and PMB7880 v1.00 pp.61–66
  illustrate PLL and phase sequencing only. Their fields, phase limits and
  output frequencies must not be transplanted into PMB8876.

## Physical graph

Selected normal paths and alternate inputs. A mux has exactly one selected
parent. Edges with shared sources do not imply shared ownership of divisors.

```mermaid
flowchart LR
  XO["26 MHz F26M"] --> CORE["PLL core 104"]
  XO --> PLL["PLL output mux"]
  CORE --> PLL
  CORE --> PH["P1..P4 active dividers"]
  PLL --> PH
  XO & PLL & PH --> AHB
  AHB --> ARM["CPU /1..4"]
  XO & PLL & PH & AHB --> EBU
  XO & PLL --> SYS["FSYS"] --> TPU
  XO & PLL --> FPI2 --> STM
  FPI2 --> WDT
  FPI2 --> REF["SCU RMC / SCCU calibration"]
  XT["X1000 32768 Hz"] --> RTC
  XT --> STBY["SCCU standby"]
  XT --> OUT32["CLK32 to board"]
  XO & XT & PLL --> FPI1
  XO & XT & PLL --> PER["AHB_PER"]
  PER --> CIF
  PLL --> DMA
  XO & PLL --> MS
  PH --> P1["P1"]
  XO & PLL & P1 --> DSP
  PH --> P4["P4"]
  P4 & XO & XT --> MMC["MMCI / USIF"]
  P4 & XO --> USB["CLK48M"]
  P4 --> CAM["CLKOUT2"] --> SENSOR["Sensor"]
  SENSOR -->|PCLK| CIF
```

All CGU offsets below are relative to **0xF4500000**. Rates are in Hz.
Let X = 26,000,000 in normal operation, R = 32,768 and D(n) = 2^n.
Compute with a wide numerator. Retain ratios until the last integer division
when deriving timing. Match the truncation at each output when comparing Q.

| Register | Bits | Meaning and evidence |
|---|---|---|
| OSC +A0 | 0, 8, 21:16, 27:24 | Power, PLL_BYPASS_N, N, M. Locked core C = X × (N+1)/(M+1). Selected output P = bit8 ? C : X. Q returns zero for an unpowered/unlocked core. B cgu/pll.c, cgu/ahb.c |
| OSC +A0 | i, 8+i for i=1..4 | Phase power and BYPASS_N. Bypass selects **P**. An active phase uses **C**, even with the PLL output bypassed. |
| CON0 +A4 | byte i−1 for Pi | K1 = bits 6:3, K2 = 2:0. Pi = C × 12/(6K1+K2). B/Q reject K1=0 or K2>5 by returning 0. No permission to program arbitrary ratios follows. |
| CON1 +A8 | 1:0, 5:4 | FPI1 selects 0 X, 1 R, 2 P/(2D), 3 off. Only 2 uses the divider. B cgu/fpi1.c |
| CON1 | 17:16 | FSYS selects 0 X, 2 P/2, 3 off. Q treats 1 as X. Leave undocumented 1 alone. B cgu/fsys.c |
| CON1 | 22:20 | AHB selects 0 X, 1 off, 2 P, 3..6 P1..P4. Do not select 7. |
| CON1 | 24, 25, 29:28 | FPI2 = bit25 ? P/(2D) : (bit24 ? 0 : X). Bit25 wins. B cgu/fpi2.c |
| CON2 +AC | 2:0, 29:28 | DSP selects 0 X, 2 P, 3 P1, 7 off. MS selects 0 X, 2 P, 1/3 off. Separate inputs. |
| CON2 | 6:4, 9:8, 12 | EBU same mux as AHB plus 7 = AHB. ARM = AHB/(bit12 ? field[9:8]+1 : 1). B ebu/clock.c, cgu/cpu.c |
| CON2 | 13, 24 | AFC32K_EN and external CLK32K_EN are separate. Do not gate RTC with either. |
| CON2 | 15:14 | CLK48M selects 0 X, 2 P4, 3 off. Q also yields 0 for 1, the Simba bootstrap setting. Divide via CON3[25:24]. |
| CON2 | 16, 18:17, 20, 22:21 | CLKOUT0 and 1 enable and divide respectively. B says X/D. F reports rate code 10 at /1. Unresolved. |
| STAT +B0 | 13, 9 | PLL LOCK and DSP active indication. Q also exposes standby at bit 0. No frequency inference from DSP activity. |
| CON3 +B4 | 1:0, 5:4 | AHB_PER same formula as FPI1. Independent selection. B dif-v2/clock.c, i2c-v2/clock.c |
| CON3 | 9:8, 13:12 | MMCI selects 0 X, 1 R, 2 P4, 3 off. Divide all enabled sources by D. Shared with USIF. |
| CON3 | 16, 21:20 | CLKOUT2 = enabled ? P4/D : 0. |
| CON3 | 25:24, 28 | CLK48M divides by D. DMA = bit28 ? 0 : P. CON3 is specific to this generation. |
| SRC +CC | SRE, SRR, CLRR, SETR | CGU IRQ 65. B cgu/pll.c tests lock and software requests. Q models lock after 10 µs on power-up or N/M change. Poll LOCK with recovery, never use that delay as a hardware specification. |

**Normal PLL profile** (F and S). N=3, M=0, CON0=0x1120080B.
P1 (1,3) = 416/3 MHz, P2 (1,0) = 208 MHz, P3 (4,0) = 52 MHz,
P4 (2,1) = 96 MHz. These are potential rates. A phase with BYPASS_N=0
passes P, not its programmed rate. There is no P3 user in the v45 domain table.
Q substitutes R for X in standby, marks PLL unlocked and drives the clock
updates from SCCU CLK_CPU_EN. This is a model of a transition, not an
extra selectable normal PLL input.

## Stock domain and client tables (F)

Ghidra entry points, EL71 then E71: initialize A054E2E0 / A0548098,
apply A054E458 / A0548210, gate A04D6678 / A04D02B0, CPU vote
A04D6740 / A04D0378, set level A04D6AF0 / A04D0728. E71 uses PLL_*
labels for the same CGU registers. EL71 A04D6434 initializes the manager,
A04D65C0 unfreezes CPU voting, A04D6628 allocates clients.

Domain bases A0820220 / A08178B0. Stride 16, words always-on,
initial request (low byte), pointer to states, state count. A state
is a pair of words (rate code, apply address). The columns below are
in state order, **including repeated CPU entries**. Addresses are hex.
Both images agree on every initial request, always-on flag and rate code.

| Index | Domain | Always | Request → applied | Codes | EL71 apply | E71 apply |
|---|---|---|---|---|---|---|
| 0 | DSP + MS | 0 | 0 → skip | 1 15 | A054E644 A054E660 | A05483FC A0548418 |
| 1 | CPU | 0 | 4 → 4 | 10 10 10 10 13 17 | A054E734 A054E734 A054E734 A054E734 A054E7C0 A054E810 | A05484EC A05484EC A05484EC A05484EC A0548578 A05485C8 |
| 2 | CLK48M | 0 | 0 → 0 | 1 9 | A054E854 A054E86C | A054860C A0548624 |
| 3 | MMCI / USIF | 0 | 0 → 0 | 1 12 | A054E944 A054E960 | A05486FC A0548718 |
| 4 | AHB_PER | 0 | 3 → 1 | 1 10 | A054E984 A054E99C | A054873C A0548754 |
| 5 | FPI1 | 0 | 3 → 1 | 1 10 | A054E9B4 A054E9CC | A054876C A0548784 |
| 6 | FPI2 (STM) | 1 | 3 → 0 | 8 | A054E9E4 | A054879C |
| 7 | FSYS | 1 | 3 → 0 | 10 | A054E9F8 | A05487B0 |
| 8 | CLKOUT0 | 0 | 0 → 0 | 1 10 | A054EA10 A054EA24 | A05487C8 A05487DC |
| 9 | CLKOUT1 | 0 | 0 → 0 | 1 10 | A054EA3C A054EA50 | A05487F4 A0548808 |
| 10 | CLKOUT2 | 0 | 0 → 0 | 1 5 7 9 12 | A054E8A0 A054E8B8 A054E8D8 A054E8FC A054E920 | A0548658 A0548670 A0548690 A05486B4 A05486D8 |
| 11 | CLK32K | 0 | 0 → 0 | 1 2 | A054EA68 A054EAA0 | A0548820 A0548858 |
| 12 | DMA | 0 | 0 → 0 | 1 13 | A054EAC8 A054EAB4 | A0548880 A054886C |

Codes used here: 1 off, 2 nominal 32 kHz, 5/7/8/9/10/12/13/15/17
mean 12/24/26/48/52/96/104/139/208 MHz. Codes are distinct from
state indices. A requested index above the domain limit is clamped.
Initial request 3 on FPI2 and FSYS therefore selects their sole ON
state at index zero. Applied bytes live at 000802CC + index.

Client bases A0809FD4 / A080347C, stride 28. Seven words per record:
ID, name pointer, type, mask, main, auxiliary, CPU request. Resolved
names and all six non-pointer fields agree across both images.
Zero means absent in unused fields, but DSP domain 0 is real.

| ID hex | Name | Type | Mask hex | Main | Aux | CPU |
|---|---|---|---|---|---|---|
| 10000 | CPU | 3 | 00000000 | 0 | 0 | 0 |
| 10001 | DSP | 4 | 00000001 | 0 | 0 | 0 |
| 10010 | USIM | 1 | 00100000 | 5 | 0 | 4 |
| 10011 | SSC0 | 1 | 00200000 | 5 | 0 | 4 |
| 10012 | USART0 | 1 | 00400000 | 5 | 0 | 4 |
| 10013 | USART1 | 1 | 00800000 | 5 | 0 | 4 |
| 10014 | USB | 0 | 01000000 | 5 | 2 | 4 |
| 10008 | CAMIF | 1 | 00001000 | 4 | 0 | 5 |
| 10009 | DIF | 1 | 00002000 | 4 | 0 | 4 |
| 1000a | MMICIF | 0 | 00004000 | 4 | 11 | 4 |
| 1000c | MMC | 0 | 00010000 | 4 | 3 | 4 |
| 1000e | USIF | 0 | 00040000 | 4 | 3 | 4 |
| 1000d | FIRDA | 0 | 00020000 | 4 | 2 | 4 |
| 1000f | I2C | 4 | 00080000 | 4 | 0 | 0 |
| 10003 | CLKOUT0 | 4 | 00000010 | 8 | 0 | 0 |
| 10004 | CLKOUT1 | 4 | 00000020 | 9 | 0 | 0 |
| 10005 | CLKOUT2 | 4 | 00000040 | 10 | 0 | 0 |
| 10006 | CLK32K | 4 | 00000080 | 11 | 0 | 0 |
| 10007 | FM | 4 | 00000100 | 11 | 0 | 0 |
| 10002 | DMA | 4 | 00000004 | 12 | 0 | 0 |
| 100001 | MAM | 3 | 00000000 | 0 | 0 | 0 |
| 100002 | Stream | 3 | 00000000 | 0 | 0 | 0 |

- Type 0 holds main and auxiliary domains plus a CPU floor, type 1
  holds main plus CPU, type 4 only main, type 3 votes for CPU. Type 2
  supports two domains without a CPU vote but has no table entry here.
  CAMIF asks for 208 MHz, DIF for 104. I2C has no CPU floor.
- Ordinary clients set or clear bits. Mask sets are not nested reference
  counts. Forward a nonzero state only on a recorded off→on transition
  and switch off on last release unless always-on. The bookkeeping byte
  is updated even if the hardware call was skipped. It is not authoritative
  readback. E71 A0601C44 drops the sensor clock request before reselecting it.
- CPU uses the highest occupied vote bucket. 0..3 select 52, 4 selects
  104, 5 selects 208 MHz. Ordinary level 6 restores the previous nonzero
  request. Special clients use 5 for 6 in E71 A04D0378. Deferred votes
  accumulate during boot freeze. No supply adjustment appears in the
  reviewed clock-switch code. Separate any future voltage policy.
- EL71 has 32 slots at A8D95240, stride 20, and 13 domain records at
  A8D954C0, stride 44. Active mask A8D956FC, E71 A8D95700.
  Keep client masks separate from PLL/phase ownership and idle masks.
- PLL core users at 000802C4 include 0x1000 at initialization and 1
  for DSP. P4 users at 000802C8 are 0x8 CLK48M, 0x100 CLKOUT2,
  0x200 MMCI. Acquire before selecting, release after disconnecting.
  EL71 A054EB38 sets OSC bits 0x1010 and waits on STM. A054E944
  specifically disables MMCI and releases 0x200 despite its more general
  Ghidra label. USB A054E86C selects P4 then /2, MMC A054E960 P4 /1.
  P1 and P2 use masks 0x202 and 0x404. The firmware's roughly 1 µs
  wait for a phase is distinct from PLL lock detection.

## Firmware clock API and call sites

The `clk_*` family is indexed here by behaviour. In the two Ghidra
projects the entry points have analysis names beginning with `clock_`.
EL71 symbol CLK_CALLBACKS at A08202F4 starts with the DSP state pairs
(1, A054E644) and (15, A054E660). Follow the state pointer in each
domain record. The callbacks program hardware, they are not subscriber
notifications. The public operations live above this table.

| Operation | EL71 / E71 v45 | Observed contract |
|---|---|---|
| Register, allocate under IRQ exclusion | A04D6628 / A04D0260, A04D6E58 / A04D0A90 | Find definition by ID, take first empty slot. No clock acquired yet. |
| Validate handle | A04D69D0 / A04D0608 | 0xA55A0000 + slot. EL71 empty slot fails, out-of-range takes the pickoff path. |
| Set level, dispatch | A04D6AF0 / A04D0728, A04D694C / A04D0584 | Synchronous dispatch under IRQ exclusion. Success means the request was handled. It does not guarantee a frequency transition. |
| Type 0, type 1 | A04D68D8 / A04D0510, A04D6884 / A04D04BC | On raises the definition's CPU vote first, then main, then auxiliary if present. Off drops auxiliary, then main, then CPU vote. |
| Type 4, common gate | A04D6730 / A04D0368, A04D6678 / A04D02B0 | Wrapper takes main domain from definition. Common gate uses the fixed mask for that client. |
| Release handle | A04D6A20 / A04D0658 | EL71 dispatches zero, clears definition and ORs the slot mask into the CPU free pool. Set and free treat handle 1 as successful no-op. |
| Active mask OR, clear, read | A04D6BA8 / A04D07E0, A04D6BCC / A04D0804, A04D6C5C / A04D0894 | Independent idle bookkeeping. These calls alone never switch CGU. |
| Current, nominal rate by ID | A04D6BF8 / A04D0830, A04D6C34 / A04D086C | Main domain table lookup by applied index or min(3,last). Neither reads hardware. Invalid ID gives code 0. |
| End CPU freeze | A04D65C0 / A04D01F8 | Apply the pending CPU level. Direct calls at A04D7F70 / A04D1BA8. |

EL71 slots hold mask +0, definition +4, current CPU level +8, previous
+9 and seven copied name bytes from +10. New levels start at 0 and 3.
Only CPU-only type 3 allocates a fresh vote bit. The allocator at
A04D65F4 scans bits 0..29. Initialization excludes type 0/1 fixed masks.
Allocation can return −1. No generation check protects a reused slot.
Freeing a peripheral can put its fixed mask into the CPU pool. Keep the
two namespaces separate in Simba even when a peripheral is closed.

**Three interpretations of level 6.** A pure ordinary CPU client restores
the saved level (initially 3). The previous field is updated from the old
nonzero level on each vote. A special CPU client requests 5. A peripheral
passes 6 to its domain, which clamps to the highest available state when
applied. Its CPU floor, if any, comes from the definition. Thus 6 can
mean 96 MHz on CLKOUT2 or simply on for a binary gate. Never expose a
universal numeric level to drivers.

**Why keep independent state.** With A and B on one domain, A off
clears the last-request byte while B keeps hardware on. C on can now
reapply the domain. Two handles of the same peripheral also share one
bit, so either can clear it. A nonzero change by the sole CLKOUT2 user
can instead leave the old divider in place. Preserve the observed
ordering, avoid reproducing these bookkeeping side effects.

### Driver evidence

- Camera registration at A06030E0 and A06030F4 / A06014B0 and A06014C4
  stores CLKOUT2 (0x10005) at +0x40 and CAMIF (0x10008) at +0x44.
  E71 A0601A08 requests CAMIF level 5, A0601BC8 releases it.
  A05144A8 calls A0604E00 returning 1, passed to A0601C44 at A05144B4.
  The latter drops XCLK, asserts supply and requests that level (12 MHz).
  A0602A8C and A0602A98 both request 1. A0602DD0 and A060300C request
  3 (48 MHz). A0603118 passes (0,0) before CAMIF teardown. These paths
  do not prove which streaming mode a particular fitted sensor needs.
- I2C allocates 0x1000F at A04F9714 / A04F3F6C and requests the nominal
  code at A04F9724 / A04F3F7C. The current-code check at A04F94B8 /
  A04F3D10 lets EL71 skip work for code 0 or 1. The shared bus may
  already be running for another consumer. Its rate cannot prove ownership.
- EL71 direct active-mask writes include 0x04000000 at A00A34DC,
  0x08000000 at A01B2ED0, 0x02000000 at A054D56C, 0x100 at A04D737C
  and 0x40000000 at A04D7F14. Some have no client table row. Bit 0x100
  also occurs in the FM row. Keep sleep reasons distinct from gate users.

## Consumers and local clocks

B module metadata in address order. Q attaches the named input to the
module where supported. The bus is the register access path. A dash means
no entry in the metadata, not necessarily a device without a clock.

| Module | Base | Input | Bus |
|---|---|---|---|
| EBU | 0xF0000000 | FSYS | - |
| USART0 | 0xF1000000 | FPI1 | FPI1 |
| SSC | 0xF1100000 | FPI1 | FPI1 |
| SIM | 0xF1300000 | FPI1 | FPI1 |
| USART1 | 0xF1800000 | FPI1 | FPI1 |
| USB | 0xF2200000 | CLK48M | FPI1 |
| VIC | 0xF2800000 | - | AHB |
| DMAC | 0xF3000000 | DMA | ML-AHB |
| CAPCOM0 | 0xF4000000 | FPI2 | FPI2 |
| CAPCOM1 | 0xF4100000 | FPI2 | FPI2 |
| GPIO | 0xF4300000 | FPI2 | FPI2 |
| SCU | 0xF4400000 | WDT | FPI2 |
| CGU | 0xF4500000 | - | FPI2 |
| SCCU | 0xF4600000 | FPI2 | FPI2 |
| RTC | 0xF4700000 | RTC | FPI2 |
| GPTU0 | 0xF4900000 | FPI2 | FPI2 |
| GPTU1 | 0xF4A00000 | FPI2 | FPI2 |
| STM | 0xF4B00000 | FPI2 | FPI2 |
| ADC | 0xF4C00000 | FPI2 | FPI2 |
| KEYPAD | 0xF4D00000 | - | FPI2 |
| DSP | 0xF6000000 | DSP | FPI3 |
| GPRSCU | 0xF6200000 | FSYS | FPI3 |
| AFC | 0xF6300000 | FSYS | FPI3 |
| TPU | 0xF6400000 | FSYS | FPI3 |
| CIF | 0xF7000000 | AHB_PER | AHB_PER |
| DIF | 0xF7100000 | AHB_PER | AHB_PER |
| FCDP | 0xF7200000 | - | AHB_PER |
| MMCI | 0xF7300000 | MMCI | AHB_PER |
| MCI | 0xF7301000 | - | AHB_PER |
| IRDA | 0xF7400000 | - | AHB_PER |
| USIF | 0xF7500000 | MMCI | AHB_PER |
| I2C | 0xF7600000 | AHB_PER | AHB_PER |
| MMICIF | 0xF8000000 | FSYS | AHB_PER |

Q uses FSYS for FPI3 timing and has no separate variable AHB or ML-AHB
input in the bus timing table. External memory timing follows the **EBU**
output, distinct from the module's FSYS entry. Board wiring also carries
MS to DSP, RTC to SCCU, FPI2_PLL_SELECTED to STM RMC2_ENABLE and the
CPU rate to the CPU callback. Neither a bus name nor a firmware vote alone
determines a leaf's frequency.

### Module access and sleep requests

Q `mod.c` normally divides by CLC.RMC if nonzero and DISR clear.
During a module sleep request, EDIS=0 allows the effective rate to stop.
Read back DISS independently. Many modules reset to 0x3, while RTC,
DSP and USB can start enabled. Preserve unrelated CLC fields.

B `mod/clc.c` distinguishes the following accesses outside CLC itself.

| Block | DISR set with RMC=1 | RMC=0 |
|---|---|---|
| Ordinary module | Writes ignored | Writes ignored |
| USB | Full access | Inaccessible |
| SCU | Full, EDIS forced | Read-only |
| EBU | Full | Full |
| CIF | Full even with DISS | Inaccessible even with DISS clear |
| MMCI embedded PL180 | Gated reads zero | Gated reads zero |

KEYPAD has no normal CLC. Q can abort on inaccessible USB, CIF or
MMICIF extra windows. Never probe arbitrary registers as a gate test.

B `mod/sleep-request.c` and `mod/sleep-modules.c` cover PMB8876.
REQ in SCU_SLEEP_REQ **and** WFI with EDIS clear pause GPTU/CAPCOM
and in-flight USART1, SSC, SIM, ADC, USIF, MCI, DIF and I2C. Work
resumes on wake. Either trigger alone is insufficient. EDIS set keeps
the tested transfers running. Counter cases mark RTC and TPU stopped,
DSP and STM continuing for the sleep request. SCCU standby is a separate
path with RTC retained and STM stopped. Do not copy PMB8875 expectations.

### Timing contracts and focused probes

Paths in the first column are B test sources. Rates below distinguish
module inputs from protocol rates and external clock pins.

| Probe | Contract or check |
|---|---|
| `stm/clock.c`, `cgu/fpi2.c` | STM = FPI2 / (RMC + (PLL selected ? RMC2 : 0)). For both fields 26, PLL path 52 MHz and XO 26 MHz both yield 1 MHz. Equal input rates can still produce different STM rates on a parent change. |
| `scu/wdt-clock.c` | Q WDT input = floor(FPI2 / 16384). Account for the WDTIS period factor of 64 when set, 1 when clear. PASIC watchdog is separate. |
| `sccu/calibration.c`, `sccu/clock.c` | Reference follows FPI2 / SCU_CLC.RMC. 52/4 MHz valid, 52/2 gives REFERR. Standby ticks independent of FSYS and SCU RMC. Check REFPOS=128, fine >16 and 16 frames about 73846 µs. Do not hardcode the old emulator workaround in S notes. |
| `rtc/clock.c` | T14 at R/8 with reload 0xF000 gives 1 Hz. |
| `tpu/baseband-clock.c` | Q tpu.c uses module rate × K/L /6. FSYS 52 MHz, RMC=1, K=1, L=4 give 10000 counts per 60000/13 µs TDMA frame. See S specific/pmb8876_priv.h. |
| `adc/timing.c` | Q adc.c applies K/L (L=0 passthrough), then control divider. S uses RMC=1 and EDIS. |
| `usart/clock.c` | S uart.cpp assumes FPI1 52 MHz and RMC=1. Maximum baud is input /16. Protect the console across changes. |
| `sim/clock.c` | Card clock FPI1/RMC/4, 3.25 MHz at 52 MHz and RMC=4. ETU uses 4 × BRF card clock cycles. |
| `i2c-v2/clock.c` | Q i2c_v2.c SCL = (AHB_PER/RMC) × INC/(2DEC + 3INC). S 52 MHz, 4, 4, 61 gives about 388060 Hz. Sensor and PASIC share the controller. |
| `dif-v2/clock.c`, `cif/clock.c` | Test AHB_PER 52 MHz RMC=1 and slower rates. Check partial bypass cases at 13 MHz. Capture PCLK is an external input. |
| `usif/clock.c` | Test a 12 ms pause on the shared MMCI mux. Keep both consumers in the ownership set. |
| `mmci/clock.c` | Q mmci.c MCLK = MMCI input / RMC for 4 or 5, /8 for tested 1,2,3,6,7,8,12. PL180 register gap 3 MCLK + 2 PCLK. Q mci.c card clock = MCLK in bypass, else MCLK / (2 × (CLKDIV+1)). |
| `dmac/clock.c`, `usb/clock.c` | Exercise DMA and CLK48M gates independently of their register buses. USB also owns FPI1 in F. |
| `dsp/lle/clock-domains.c` | DISR or RMC=0 hides shared RAM, COM remains accessible and core and Timer2 run. RMC 2,16,255 do not scale the core. Switching DSP source off stops core and Timer2. RAM and COM can remain accessible and a non-idle core still reports busy. |
| `dsp/lle/i2s-clock-select.c`, `dsp/lle/modulator-clock.c`, `dsp/lle/timer-clock.c` | Treat audio, modulator and timer paths separately. S dsp.cpp enables P1 via 0x202 and selects DSP=P1, MS=P. |

## Boot, CPU transitions and suspend

S `bootstrap/pmb8876_init.cpp` cycles PLL power with N=3 M=0,
waits for LOCK, then enables PLL_BYPASS_N. Other OSC bits can be inherited.
CON1=02220002, CON2=10004127, CON3=00000002 (hex). This gives AHB,
ARM and EBU 104 MHz, FPI1/FPI2/FSYS/AHB_PER 52 MHz, MMCI 26 MHz,
DMA 104 MHz, MS and DSP off. CPU_DIV=1 is ignored until enabled.
`../siemens/bootstrap/sg2_init.cpp` sets STM_CLC=0x1A1A00.
`specific/clock.cpp` programs CON0 and clears CON1 mask 0x33000000,
switching FPI2 to X. Then SCU RMC=2 gives the 13 MHz calibration
reference. Preserve STM monotonicity and watchdog coverage across this step.

### Ordered CPU profile changes

F addresses in domain 1 above. S `specific/clock.cpp` performs these
steps in order. CON2 path mask 0x1370. All three profiles retain EBU at
104 MHz. Change the path as one operation, never as independent leaf votes.

| ARM / AHB MHz | Sequence |
|---|---|
| 52 / 104 | CON2 path 0x1120 → async on → AHB=P → clear OSC 0x404 → SDCMSEL on |
| 104 / 104 | AHB=P → async off → CON2 path 0x70 → clear OSC 0x404 → SDCMSEL off |
| 208 / 208 | Set OSC 0x404 if needed, allow ~1 µs → CON2 path 0x120 (division disabled) → async on → AHB=P2 → SDCMSEL off |

Async changes use SCU_EBUCLC2 request value 1 in [3:0] and wait for READY field [7:4].
SDCMSEL changes request SCU_EBUCLC1 value 1 in [3:0], wait for READY field [7:4],
modify EBU_CON bit 26 and clear the request. Preserve the existing
NanoWait handling for short waits and STM timing for longer waits.
The 26 MHz helper in F is outside the normal client profiles.

### Idle depth is a separate decision

S `inc/pmb8876_assp.h`, `specific/{idle.cpp,sleep.h,sleep.cia}`.
SetClockActive changes a bit in ActiveClocks. It neither programs
CGU nor counts repeated acquisitions. EClockL1 occupies bit 30.
F plain WFI mask 0x1004 represents DMA and CAMIF. S checks the actual
DMAC_EN_CHAN register and EClockCamif.

1. With DMA active or CAMIF held, use WFI without disturbing SDRAM.
2. While calibration is incomplete, or with a blocker in 0x7FFFF175,
   active USART0 or pending IRQ priority, use light sleep. Enter SDRAM
   self-refresh, use X for AHB and /4 for ARM (6.5 MHz), retain PLL
   peripheral paths, then restore before touching SDRAM.
3. For deeper sleep limit the request to min(idle−1, watchdog budget,
   541) TDMA frames, at least 8. Honour TPU alignment and wake margin.
   Q connects TPU SLPSTART to SCCU and CLK_CPU_EN back to CGU.
   Inspect RTC, keypad, external and ICU wake inputs in Q board.c.
4. S copies the critical routine to internal SRAM (F EL71 0x1530).
   Keep code, literals and required translations resident. No NOR,
   SDRAM, logging or resource callbacks while memory is unavailable.
   Save CON1/2, OSC and SRC, mask the lock IRQ, switch FSYS to X,
   request UCSLP and only clear PLL/phase enables after CPUCLK drops.
   WFI, request UCWUP, wait for CPUCLK, power PLL, wait LOCK, restore
   BYPASS_N then OSC. Handle pending wake and frame IRQs, check GSMCLK
   on timer stop, restore paths, exit self-refresh and restore SRC.
   Preserve the CPUCLK timeout path which skips PLL shutdown.
5. Account elapsed frames once through NTimerQ::Advance, watchdog and
   governor bookkeeping. Test early wake and pending IRQ races with
   B `sccu/{standby,tpu,wakeup}.c`. Do not time standby using STM.

## Board nets and pad ownership

D files in `~/Documents/DIY/Siemens/schematic/` named
`EL71 - TD_Repair_EL71 Diagram Set_R1.0.pdf` and
`E71 - TD_Repair_E71 Diagram Set_R1.0.pdf`. See both indexes on p.2.
Cross-check B `lib/data/board/siemens-{el71,e71}.toml` and
S `../siemens/specific/`. A pad's alternate function does not establish
that the board routes a clock there.

| Sheet | EL71 / E71 PDF pages | Connections and implications |
|---|---|---|
| Frequency plan, RF and PMIC | 5,20,9 / 6,26,10 | BB_SIN26M reaches F26M. BT_SIN26M goes to BRF6150 XTALP_FAST_CLK_IN, PM_SIN26M to SHAPER_IN. VCXOEN_UC and BT_VCXOEN are separate controls. RF_CLK is a distinct net. Gating a CGU leaf does not arbitrate this external reference. |
| CPU | 6 / 7 | X1000 32.768 kHz at F32K. CLK32/DSPIN0 pin 61 F3 ALT1 exports the slow clock. CLKOUT0 pin 58 H1 is wired for MMC_VCC_EN. Never route a diagnostic clock to it on these boards. |
| Memory | 8 / 9 | Follow BFCLKO → CLK → BFCLKI and SDRAM SDCLKO/SDCLKI feedback. See E71 note 5. Retain the EBU handshakes. |
| SIM | 12 / 13 | Trace SIM clock separately from the FPI1 bus and the card supply. |
| Camera | 18 / 23 | Pin 89 E9 CLKOUT2 → CAM_CLKOUT (sensor XCLK). Pin 86 C9 CIF_PCLK ← CAM_PCLK. CIF_PD pin 113 controls supply. T_OUT9/11 as I2C_2_DAT/CLK (ALT1/3) carry control traffic. E71 CPU sheet shows R1040 33 Ω, R1037 100 Ω and C1038 22 pF in this area, EL71 R1038 33 Ω. Verify the net at the probe point. |
| Card | 21 / 24 | MMCI_CLK pin 106 is the clock to measure. GPIO58 in board_mci.cpp switches power. |
| Bluetooth and FM | 23 / 25,15 | CLK32 supplies Bluetooth and E71 FM FREQIN. btpower.cpp saves and restores the gate and pad. A second owner needs shared lifetime handling. |

B E71 connects the sensor XCLK to CGU:CLKOUT2. Q `cgu.c` does not
provide corresponding rate outputs for CLKOUT0/1 and declaring gpio_clk32
does not generate edges. Verify physical pin behaviour on hardware.

## Pre-migration findings and hardware checks

- **Sensor XCLK before migration.** S `../siemens/specific/board_camera.cpp` and B
  `cif/camera-board.c` set CLKOUT2 /8. S programs the P4 ratio but
  does not explicitly acquire P4 here. P4 bypass passes 104 MHz and
  gives 13 MHz. Active P4 gives 12 MHz. Unpowered P4 with bypass
  disabled gives zero in Q. Capture OSC, CON0, CON3 and pin 89 before
  start, during streaming and after stop, including warm boot. Confirm
  the required rate for the fitted sensor. F supports multiple rates.
- **SD identification before migration.** S `specific/mci.cpp` assumes 26000 kHz,
  RMC=1 and CLKDIV=32 at 400 kHz. B predicts 26 MHz/8/66 ≈ 49.24 kHz
  instead of 393.94 kHz. Check the PL180 data timer against RTC and
  the actual pin separately. One millisecond would give only about 49
  cycles. Confirm the power-up clock count before relying on this delay.
  F uses 96 MHz upstream. Changing the mux also affects USIF.
- **Unknowns.** Verify CLKOUT0/1 parent at a safe monitor pad, P3
  availability, permitted phase ratios, phase stability times, external
  oscillator retention, AFC32K, unassigned metadata inputs and the exact
  sleep behaviour of each active leaf. Do not treat unused selectors as
  supported settings. No new physical measurements were made here.

### Measurement map and acceptance order

B `gpio/monitor.c` CGU signal IDs, hex. EN and F32KON are levels.
Avoid MON3 on T_OUT11 during camera I2C. Use an independent capture
device or RTC reference. Avoid USB logging during PLL and P4 tests.

| IDs | Signals in order |
|---|---|
| 0801..0807 | CLK_IN_1, 32K, PLL, P1, P2, P3, P4 |
| 0808..080E | DSP, CON, EN_ARM, EN_AHB, EBU, 48M, FPI1 |
| 0810..0814 | FPI3, EN_FPI3, FPI2, AFC, MS |
| 0815..0819 | CLKOUT0, CLKOUT1, CLK32KOUT, F32KON, MMCI |
| 081A..081E | 6M5_TRIG, AHB_PER, 104M, CLKOUT2, EN_CERB |

1. Capture both boards after bootstrap, clock init, idle and wake.
   Record OSC, CON0..3, STAT, SRC, relevant CLCs, pin muxes and external
   rates with board and boot path. Compare programmed, enabled and measured
   rates. Run the corresponding focused B cases on hardware first.
2. Exercise all six directed CPU transitions under memory traffic. Check
   EBU 104 MHz, STM 1 MHz, SCCU calibration, TPU frame length, watchdog
   servicing and stable serial baud. Verify no parent loss at a transition.
3. Hold camera with USB then release each first. Repeat with MMCI and
   USIF, and BT plus FM on E71. Test repeated acquire, failed startup,
   conflicting rate requests, last release and pad restoration. Verify
   no change to unrelated CGU fields or the remaining consumer's rate.
4. Exercise WFI, REQ with both EDIS states, light sleep and SCCU standby
   separately. Check early wake, timeout, pending IRQ, frame accounting,
   restored clocks and running transfers. Compare Q against hardware
   evidence only for paths Q models.

## Kernel clock API

Exports 44..54 in kapmb8876.def. Scope is
PMB8876 kernel drivers, including the Siemens variant. The public unit
is Hz. Keep physical node IDs, request IDs and the existing TPmb8876Clock
idle bits in separate types. Keep pmb8876_clock.h usable by bootstrap
code. Put the kernel interface in inc/pmb8876_clock_client.h and its
implementation in kapmb8876. Append new eabi/kapmb8876.def ordinals
without disturbing existing exports. Use the existing Symbian C++ dialect.

### Consumer contract

One non-copyable handle per independent owner, stored in the driver.
Open binds a named function to local handle storage. No heap, callbacks or
string lookup on a transition. A request can cover several hardware
clocks. The ASSP owns shared CGU fields and CPU sequencing. The variant
owns board mapping, pin muxes and supplies. Drivers own local CLC and
protocol timing. Never infer a board function from a clock or UART ID.

```cpp
enum TPmb8876ClockId {
    EClkCamif, EClkOut2, EClkDif, EClkMmc, EClkUsif, EClkUsb,
    EClk32K, EClkDsp, EClkDma, EClkI2c, EClkSim, EClkSsc,
    EClkUsart0, EClkUsart1, EClkCpu
};

class TClockRate {
public:
    static TClockRate Default();
    static TClockRate Exact(TUint aHz);
    static TClockRate Range(TUint aMinHz, TUint aPreferredHz, TUint aMaxHz);
    static TClockRate AtLeast(TUint aHz);
};

class RPmb8876Clock {
public:
    RPmb8876Clock();
    TInt Open(TPmb8876ClockId aId);
    TInt RoundRate(const TClockRate& aRate, TUint& aHz) const;
    TInt Enable(const TClockRate& aRate = TClockRate::Default());
    TInt SetRate(const TClockRate& aRate);
    TInt Rate(TUint& aHz) const;
    TBool IsEnabled() const;
    void Disable();
    void Close();
};
```

Signatures omit storage, copy restrictions and import annotations.
TClockRate stores the constraint and preference by value. Default means
the defined operating profile, never a magic 0 Hz or the last user's
rate. Require explicit Hz for CLKOUT2 and AtLeast for CPU votes.
Only expose IDs with a validated implementation on the target.

| Function | What Rate returns while enabled | Dependencies and policy |
|---|---|---|
| Camif | AHB_PER 52 MHz | 208 MHz CPU floor, WFI only while held |
| Out2 | XCLK 12/24/48/96 MHz | P4 at 96 MHz, output divider. No implicit CAMIF or pad changes |
| Mmc, Usif | Selected MMCI input before CLC | AHB_PER, shared MMCI mux, 104 MHz floor. Preserve measured boot configuration until the new profile is validated |
| Usb | CLK48M 48 MHz | FPI1, P4 /2, 104 MHz floor |
| Dif | AHB_PER 52 MHz | 104 MHz floor, at most light sleep until EndFrameTransfer |
| I2c | AHB_PER 52 MHz | No CPU floor. SCL stays local |
| Usart0/1, Sim, Ssc | FPI1 52 MHz | 104 MHz floor, local baud/divider settings stay local |
| Dsp | DSP core input, nominal 138666666 Hz | P1 and MS. Driver confirms DSP idle before release |
| Dma | DMA input 104 MHz | Aggregate controller users. Keep the active channel sleep check |
| 32K | Exported 32768 Hz | Shared by board users. RTC retention independent |
| Cpu | Actual selected 52/104/208 MHz | Minimum vote only. The governor may exceed it |

**Ownership.** Closed → open/inactive → enabled. Enable combines
preparation and activation. Identical repeat requests succeed without
nesting. A repeated Enable on CLKOUT2 keeps the committed rate if
it fits the range, even if a peer has since released its request.
Use SetRate to select a different frequency.
Disable releases this owner's request, Close also returns the handle to its unbound state.
Both are idempotent. Drain device activity, cancel pending DFCs and
synchronize IRQs before releasing the owning object. No numeric handles or reusable slot IDs escape to callers.

**Rates.** RoundRate previews the result under current constraints without
reserving it. Enable and SetRate revalidate at commit. A fixed gate accepts
only a compatible request. For a tunable output choose the closest legal
rate to the preference inside the inclusive range, lower on ties. Use the
existing rate if another owner pins it and it satisfies the request.
Pin the selected output and its source for every enabled peripheral.
A sole owner can SetRate at a safe device boundary. Shared requests must
leave peers' rate and source intact. No implicit parent retuning across
active siblings. CPU votes combine by maximum and do not pin frequency.
Rate reads the committed input Hz, rounded down for fractional rates.
IsEnabled refers to this handle. Query the physical graph separately for
actual gate state, source, divider and effective rate during sleep.

**Errors.** KErrNotReady for inactive Rate or SetRate, KErrArgument for
malformed ranges, KErrNotSupported for impossible hardware settings,
KErrInUse for live conflicts or a second Open and KErrTimedOut for
a missing PLL lock or failed phase start. An unexpected fixed parent
returns KErrNotReady. A failed phase start restores OSC and rolls back
the CPU floor. Existing EBU transitions still rely on READY. No software
recovery from loss of the system PLL or a wedged memory bus is provided.

### Physical tree diagnostics

Provide an ASSP debug snapshot for the full graph, including clocks with
no public request ID. Use a caller-supplied array of TClockNodeInfo.

```cpp
TInt Pmb8876Assp::ClockSnapshot(TClockNodeInfo* aNodes, TInt& aCount);
```

On input aCount is capacity. On return it is the required node count.
Return KErrOverflow for insufficient space without a partial snapshot.
Each row has a stable node ID, selected parent ID, multiplier and divisor,
configured and effective Hz, user count and boot hold flag. Index zero
represents no selected source. User counts cover managed requests,
including auxiliary bus use and CPU floor requests. Each managed
child holds its selected parent once. Local CLC rows mirror the
module owner. Counts exclude untracked boot users. A bypassed phase reports the bypass rate. CLKOUT0/1 use the
BSP interpretation. Capture runs under IRQ exclusion, decoding afterwards.
Only mapped CLC registers are sampled. No sensor pad state or unmapped
peripheral registers are inferred.
A snapshot reports derived rates, not oscilloscope measurements.

### Call sites

The CIF driver holds its request from before first register access until
after Stop and Close. The board controls XCLK independently. Keep the
existing 10 ms power and 30 ms clock settling steps in camera.cpp.
Example for a board handle opened as EClkOut2 before power-up.

```cpp
TInt TCameraBoard::StartClock() {
    TInt r = iXclk.Enable(TClockRate::Exact(12000000));
    if (r != KErrNone)
        return r;
    GPIO_PIN(GPIO_CLKOUT2) = GPIO_OS_ALT0 | GPIO_PS_ALT;
    return KErrNone;
}
```

This excerpt covers XCLK only. Preserve CIF data and sync pin setup.
Use 12 MHz for the verified firmware probe request. Select the stream
rate only after sensor validation. The EPowering DFC must check the
return value before entering EClocking. On failure use Finish and
PowerOff. Disconnect the pad before releasing the clock. Do not restore
a saved shared CON3 value. Keep the current WFI-only protection during
power-up and teardown even when the CIF handle has not opened yet. Keep the two idle
constraints independently owned during the overlap.

A fixed client and a temporary CPU floor use the same lifetime protocol.
The following handles have already been opened as EClkI2c and EClkCpu.

```cpp
TInt r = iBusClock.Enable();
if (r != KErrNone)
    return r;
TUint inputHz;
r = iBusClock.Rate(inputHz);
if (r == KErrNone)
    r = ConfigureController(inputHz);
if (r != KErrNone)
    iBusClock.Disable();
return r;
```

Release the bus after the last transfer, including cancellation and
timeout. ConfigureController represents driver-local divider selection.

```cpp
TInt r = iBoost.Enable(TClockRate::AtLeast(104000000));
if (r != KErrNone)
    return r;
r = RunWork();
iBoost.Disable();
return r;
```

### Context and optional extensions

Normal mutations run in thread or dedicated driver DFC context with
interrupts enabled and no fast mutex. No waiting from ISR, idle, tick
or a DFC that must itself complete the wait. Keep a single serialized
commit path. Publish a transition hold before dropping protection for
a wait. Tick must still respect pending floors and idle must reject
incompatible sleep. Interrupt exclusion covers only bounded register
and state updates. Never call consumer code while holding manager locks.

Add the following split operations only for a proven interrupt user.
They share the same handle. Ordinary drivers keep the combined API.

```cpp
TInt Prepare(const TClockRate& aRate = TClockRate::Default());
TInt EnablePrepared();
void DisablePrepared();
void Unprepare();
```

Prepare reserves rate, parents, CPU floor and sleep constraints in
thread context. Only EnablePrepared and DisablePrepared are IRQ-safe.
They change a bounded leaf gate and its aggregate enable count, with
no PLL wait, rate change or allocation. Return KErrNotSupported from
Prepare when the leaf cannot do this safely. DisablePrepared retains
the reservation. Unprepare releases it after IRQ drain. Never mix split
and combined operations on a live reservation. Close drains either mode
after the caller has synchronized the device.

Use a separate RPmb8876IdleConstraint with SetMaxDepth and Clear
for sleep-only owners. Clear it before destroying its storage. Depths are WFI only, light and standby.
Take the shallowest allowed depth across active requests, hardware
checks and explicit blockers. Clear removes only this owner's limit.
PRM can later submit requests from threads without joining the low-level
switch path.

### Linux and Siemens comparison

| Need | Linux CCF | Siemens v45 | Simba proposal |
|---|---|---|---|
| Lifetime | clk_get/put, balanced enables | Allocated slot, set level, free | Open/Close and idempotent per-owner demand |
| Fast gate | prepare/enable split | IRQ-masked synchronous dispatch | Combined default, split only for validated IRQ leaves |
| Rates | round, set, range, exclusive control | Domain-specific level and rate codes | Exact, range, preview, stable active rate and source |
| Several clocks | Bulk helpers | Main, auxiliary and CPU vote | One named request with ordered rollback |
| Parent and changes | Explicit parent API and notifiers | Fixed callbacks | ASSP selects known paths, active peers protected. No public reparenting or notifier chain initially |
| Sleep | Platform integration | Active mask plus sleep code | Per-owner depth limit and device constraints |

The first release targets PMB8876 use cases. Arbitrary bulk lists,
runtime topology registration and change notifications are outside
that scope. Add them only when a consumer needs them. For comparison see
[https://docs.kernel.org/driver-api/clk.html](https://docs.kernel.org/driver-api/clk.html)
and [https://github.com/torvalds/linux/blob/master/include/linux/clk.h](https://github.com/torvalds/linux/blob/master/include/linux/clk.h).

## Implementation stages and acceptance checklist

### 1. Read-only tree and boot adoption

Build a read-only decoder and fixtures for the boot and runtime snapshots
above. Keep source, configured Hz, effective Hz, gate and local divider.
Report the requested state, committed state and observed registers
separately. Account for boot users explicitly. Keep FPI1, AHB_PER and DMA
available until every existing user, including early debug, is accounted
for. Protect FPI2, STM, FSYS, TPU and memory paths. Never replay the
firmware initial table over a live Simba boot.

**Exit check.** Decode OSC and PLL paths, phase bypass, all three CPU
profiles, STM parent changes and disabled gates from independent fixtures.
No new CGU writes. Expose a debug dump of node, parent, configured Hz,
effective Hz, divider, boot holds, live owners and fault holds. Mark
unknown hardware state explicitly. Keep diagnostics off the tick path.

### 2. Request model and arbitration without MMIO

- Use fixed request storage owned by each driver instance. Start inactive.
  Support set, change and clear. Setting the same value twice is idempotent.
  Distinct owners remain independent even for the same function. Closing
  releases outstanding requests. A peripheral never borrows a CPU vote ID.
- Use explicit on/off for fixed gates, supported Hz for outputs and minimum
  CPU profiles for performance requests. Validate combinations before any
  writes. Reject conflicting exact rates without changing an existing user.
  Derive demand from live owners. Hold P4 once per active child domain.

**Exit check.** Run the ownership and conflict cases below against a host
model. Check both release orders and handle reuse. Verify RoundRate has no
side effects and commit rechecks a conflicting request made after preview.

### 3. Shared CGU sequencing and rollback

- Compute max(load target, all CPU minima) and raise it synchronously
  before enabling main then auxiliary. Acquire each required parent before
  connecting its child. On release quiesce hardware, disconnect auxiliary
  then main, release unused parents and remove the floor last. Unwind
  failed steps in reverse, retaining pre-existing owners. Publish only
  committed state. Serialize with tick and idle. Keep lengthy device waits
  outside the IRQ-masked section.

**Exit check.** With a recording register backend inject a timeout at
each fallible step. Verify the order of writes, prior requests, unrelated
fields, held siblings and fault holds. Keep unconverted users pinned.
Use a simulated CPU vote sink until the next stage.

### 4. Governor, tick and idle integration

- Factor the existing ordered selectors in specific/clock.cpp into one
  transition path shared with Pmb8876ClockTick. Recheck floors under the
  same exclusion before committing. specific/governor.h assumes a single
  rate per 96 ms window. Reset the partial window and burst accounting
  after an asynchronous profile change and rebase elapsed and idle time
  together. Keep the unconstrained load target separate from CpuLevel.
  Collect votes during early boot, reconcile before handing control to
  the governor. Retain the SRAM sleep path.
- Keep SetClockActive for independent idle constraints during migration.
  Combine explicit blockers and derived client constraints at idle entry.
  Retain DMAC_EN_CHAN and USART0 checks. A standalone blocker must not
  power hardware. Clearing it must not cancel another owner's requirement.

**Exit check.** Verify all six CPU transitions, a floor arriving between
sample and commit, window reset, pending boot votes, wake accounting and
separate sleep blockers. Preserve the existing CPU frequency query ABI.

### 5. Camera as the first end-to-end consumer

Move CAMIF ownership from a board-only active bit to
the CIF open lifetime with AHB_PER and 208 MHz minimum. Keep XCLK
separate and owned by the board. Replace the saved CON3 bits with
an exact request. For a permitted rate change mute CLKOUT2 while
the sensor is quiescent, retain P4, update the divider and reconnect.
Confirm the sensor mode on hardware before choosing a streaming rate.
Propagate startup errors through the camera state machine and undo
the pad, supply and both requests on every exit.

**Exit check.** Probe, stream, cancel during both delays, fail I2C,
time out capture and reopen. Check CAMIF and XCLK release independently,
no leaked CPU floor, pad restoration and P4 continuity for a second user.
Measure pin 89 and verify captured frames on E71 and EL71.

### 6. Shared sources and remaining consumers

1. Add MMCI/USIF and CLK48M to the same P4 ownership rules. Resolve
   MCLK and card timing first. Derive local divisors from the committed
   parent. Keep CLK32 shared by its actual board consumers.
2. Migrate DSP/MS, DMA, DIF, I2C, SIM, serial and remaining consumers.
   Verify the last release of each bus with the console, IRQs and any
   in-flight DMA accounted for. Record eligibility for stage 7.

**Exit check.** Validate each migrated peripheral separately before
marking its boot hold eligible for removal. Include both release orders for
MMCI/USIF and BT/FM, stable console baud and active DMA. Check error
paths and suspend/resume for each migrated driver.

### 7. Enable unused-clock gating per domain

Audit remaining direct CGU writes and SetClockActive sites. Keep early
bootstrap, ordered CPU transitions and SRAM suspend as explicit owners.
Permit last-release gating of inherited shared buses only after the domain passes the checks above.
Compare idle dumps before and after each change. Retain every unverified
boot hold with its reason. Defer IRQ split operations until a driver
requires them and proves the leaf gate can meet the context contract.

**Exit check.** Repeated open/close and suspend cycles return to the
expected owner set, clocks and sleep depth on both boards. Check no
pending transfer or wake source is lost. No global disable-unused sweep.

### Cross-stage regression gates

Use host tests for request traces and the focused hardware probes above.
Require A on, B on, A off, C on to leave B uninterrupted. Cover duplicate
set, close while active, a failed auxiliary enable, an incompatible rate,
a sole-owner rate change, and two P4 children released in either order.
Exercise CAMIF plus DIF at low load (208 → 104 on CAMIF release), a tick
during a floor change, a mid-window rate change, early boot and wake.
Verify that a sleep-only bit never writes CGU and that releasing a gate
never removes an independent sleep blocker.

The Symbian Power Resource Manager can expose selected policies to
thread clients. Under `symbian/oss.FCL.sf.os.kernelhwsrv/kernel/eka/`,
see `include/drivers/resourceman.h`, PRM_ENABLE_EXTENDED_VERSION and
`include/drivers/resource_extend.h` DStaticPowerResourceD dependency
translation via TranslateDependentState. The platform supplies rates,
dependencies and register sequencing. See `drivers/resourceman/resourceman.cpp`
ChangeResourceState preconditions (thread context, interrupts enabled,
kernel unlocked, no fast mutex). Keep tick ISR, early boot and idle
independent of PRM calls and allocation.
