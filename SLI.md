# Notification light (SLI)

## Nokia E50, RM-170 v07.36

S60 owns notification policy. The stock starter launches `ledcontroller.exe`.
It reserves HWRM target `0x10` and calls LightOnL at `0xF879C2B4`.
It calls LightOffL at `0xF879C024` before releasing the target.

In `SALightsService.dll`, `0xF820F9AE` selects the matching entries from the
target table. The last entry on the E50 is `{0x10, 1}`. The encoder at
`0xF820EDA0` maps that slot to bit 7 of the PN_LIGHTS mask. The helper at
`0xF820F1B6` supplies the extra byte for on and off.

The following requests reached Simba's ISI server on resource `0x3A`.
Bytes start at the message ID, after the transaction ID.

| Operation | Request | Reply |
| --- | --- | --- |
| On | `05 80 01 01 FF FF 00` | `06 00 00` |
| Off | `05 80 02 01 FF FF 00` | `06 00 00` |

For the end-to-end check, GDB called the controller's existing on and off
routines at `0xF879C26A` and `0xF879C00C` after construction at `0xF879C004`.
The regular HWRM and ISI paths ran on both emulated boards. This exercises
the output path independently of missed-call and message detection.

## Siemens firmware v45

| Board | Selection | Steady output | Stock patterns |
| --- | --- | --- | --- |
| EL71 | `0xA0521E20`, HWID `0x28` selects type 1 | GPIO17 (LIGHT_PWM3), low for off and high for on | CSS drives LIGHT_PWM3 |
| E71 | `0xA051BBD8`, HWID `0x2D` with PASIC ID `0x86` selects family 4, type 2 | PASIC LIGHT_CONTROL register `0x14`, bits 1..0 | PASIC registers `0x15..0x19` |

EL71 configures GPIO resource `0x58` at `0xA0522134`. Modes 0 and 1 at
`0xA0521F04` write the output level. Modes 2 and 3 switch to resource
`0x57` for PWM. USART1 TX uses IRDA_TX on this board.

E71 dispatches type 2 through `0xA051BE44` to `0xA04F5CB0`. Modes 0 and 1
select low bits 0 and 1 and clear all five pattern bytes. Modes 2 and 3
select low bits 3 and write `01 00 00 00 00` or `00 01 00 01 00`.
The firmware also contains a type 1 path for older PASIC families.
Simba targets the D1601AA board and leaves GPIO17 to USART1.

## Simba

The board selects the output. PN_LIGHTS mode 4 can request arbitrary
on/off intervals in units of 100 ms. Simba uses the steady output modes
with a separate nanokernel timer per light so display and keypad requests
cannot change the SLI period. The default is 500 ms per phase.
The stock Siemens preset patterns are not used for these intervals.

After building the SG2 base port, run the focused TextShell regression
from the repository root with the corresponding v45 fullflash.

```sh
BOARD=siemens-el71 SIMBA_BASE_FULLFLASH=/path/to/EL71v45.bin python3 tools/test-lights.py
BOARD=siemens-e71 SIMBA_BASE_FULLFLASH=/path/to/E71v45.bin python3 tools/test-lights.py
```

The test checks ISI replies, GPIO and PASIC writes, independent SLI and
keypad timing, display intensity, a truncated request and cancellation.
It measures guest register transitions. Physical light output and brightness
require a phone.
