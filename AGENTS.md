# Simba engineering rules

Follow the parent AGENTS.md and CODE_STYLE.md.

## Build and test storage

- Always build from the main Simba checkout. Never create a separate build directory, checkout,
  worktree or source copy for an experiment, run, board or variant. Do not use `mktemp -d` for builds.
- Default all build and test outputs to `build/`. Use another directory only when explicitly
  configured. Audio tests and native playback builds share `build/audio/` by default.
  Set `SIMBA_AUDIO_TEST_DIR` to override that directory. Keep prerequisites in the main build.
- Reuse the same output paths and filenames every time. Keep one copy of each generated artifact.
  Run experiments sequentially and record comparison results before overwriting outputs. Never create
  per-experiment subdirectories or archived copies. Clean up scratch files and preserve user-owned inputs.

## Driver boundaries

- Isolate low-level (LL) drivers from high-level (HL) services. Services
  use a narrow public driver interface. They must not access registers,
  interrupts, DMA or private driver state directly. Drivers must not depend
  on service headers, client identities, service protocols or policy.
  Keep each layer independently testable.
- For SIM, the LL driver handles activation, ATR and transport. The card
  layer owns APDUs, file selection and card state. The HL service maps
  card operations and results to ISI requests, replies and indications.
  Keep Nokia message IDs and ETel semantics out of the card and LL layers.
- Keep dependencies pointing from consumers to service interfaces. A shared
  driver owns its hardware mechanism. The consumer owns protocol, sequencing,
  policy, timeouts and recovery. The board variant owns physical wiring,
  pin multiplexing and the mapping of logical resources to hardware.
- Use one driver implementation for all instances of the same peripheral.
  Describe differences with instance data and board capabilities. USART0
  and USART1 share one EUART PDD, including configuration, FIFO handling,
  interrupts, flow control and signal reporting. Keep debug-port ownership
  and pin routing explicit. Never infer the client from a port number.
- USART and PMIC must work independently of Bluetooth and other consumers.
  Opening, closing or configuring a serial port must never power, reset or
  initialize an attached device. PMIC exposes supplies and control outputs.
  Neither driver may contain Bluetooth policy, callbacks or dependencies.
- For Bluetooth, HCI uses ECOMM for transport and a separate board control
  interface for power and reset. Only the board implementation knows the
  supply, output, clock and physical wiring. Keep controller commands,
  firmware loading and recovery in the controller driver.
- Prefer existing Symbian interfaces, asynchronous requests and native
  events. Report changes such as CTS through the serial signal interface.
  Avoid polling, sleeps in shared drivers and client-specific hooks.
  Define small typed interfaces where the platform lacks one. Keep
  ownership, cancellation, failure cleanup and release explicit.

## Review and verification

- Trace dependencies through callers, headers, linked libraries, MMP files
  and ROM composition. Moving client code into a board file linked into
  a shared driver still violates the boundary.
- Check whether a different client can use the same peripheral without
  triggering the original client's side effects. Add focused regression
  coverage for isolation and for each affected instance. For serial changes,
  exercise USART0 independently and USART1 with and without Bluetooth.

## Tests

- Test Simba code: the contract of a driver, a service or a kernel change.
  Never test the hardware or QEMU. A test that could be written without
  Symbian belongs in the emulator's `bsp`. If a failure turns out to be a
  hardware or emulator problem, reproduce it there first.
- Tests run only inside Symbian, on a phone or in QEMU. No host builds of
  target code, no gdb scripts, no Unicorn or other instruction emulation.
- Low-level tests cover our drivers, services and kernel changes. Each test
  is an `.exe`. One test image contains all of them and a runner that
  starts them in turn and prints TAP to USART0. Never build an image per
  test or per variant.
- The same image starts from RAM through preloader89 and from NOR. A phone
  only runs it from RAM. Starting it from NOR is checked in QEMU.
- A test that needs an outside partner prints a `HOST-CMD` line and the
  runner in `tests/host` performs it.
- The test infrastructure is Simba's own. Never import anything from the
  emulator's `bsp`. Only the built emulator is run, through `tools/run.sh`.
- High-level tests need the donor's binaries. They run inside the full
  image with the same runner and output.
- End-to-end tests drive the firmware from outside: keys, USART, USB, sound.
  Wait for a condition, never for a fixed time.
- A failed check prints what was expected and what was received. No bare
  step codes.
- Name the regression a test catches. Do not keep experiments as tests.
- Mark tests that enter wrong PINs, erase data or inject faults as QEMU only.

## Bug tracking

- Record each discovered bug in `.memory/bugs/` in a separate Markdown file.
  Update the existing entry if the bug is already known. Include reproduction
  steps, expected and observed behavior, evidence and current status. Keep
  hypotheses separate from confirmed findings. Record the fix and verification
  when resolved.
