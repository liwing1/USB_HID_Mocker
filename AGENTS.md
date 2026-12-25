# Agent guide

This file is the project handoff for coding agents and contributors. Read it
before changing code. Keep it current when the build, test, hardware, or project
workflow changes.

## Project purpose and current state

- Target: ESP32-S3 DevKitC using the board's native USB OTG port for USB device
  traffic and its UART connector for flashing and serial logs.
- Firmware framework: Zephyr v4.5.1.
- Current application: a composite USB HID keyboard and mouse input generator.
- After host configuration, three Zephyr threads send random relative mouse
  movement, non-printing keyboard keys/modifiers, and Alt+Tab sequences.
  Keyboard reports are serialized with a mutex. Mouse buttons are not pressed.
- Random input starts disabled. A debounced GPIO4 button press toggles all
  workers, while an active-high LED on GPIO12 indicates the enabled state.
- Disabling input sends neutral keyboard and mouse reports to release any
  in-flight key or movement state.
- Mouse movement uses a configurable reference width because relative HID
  reports cannot discover host resolution or pointer acceleration.
- USB descriptors and Zephyr HID callbacks live in `src/main.c`; pure HID report
  byte construction lives in `src/hid_reports.h`.
- Host unit tests are in `tests/host/test_hid_reports.c` and run with
  `tests/run_host_tests.sh`.
- GitHub remote: <https://github.com/liwing1/USB_HID_Mocker> (branch `main`).

The local Zephyr checkout, SDK, and Python environment are ignored by Git. A
fresh machine needs those dependencies installed before it can build firmware.
Pull requests targeting `main` run `.github/workflows/ci.yml` on a GitHub-hosted
Ubuntu runner. The workflow runs the host tests and builds the ESP32-S3 image.

## Project layout

```text
app.overlay                  Devicetree HID keyboard/mouse nodes and USB OTG
prj.conf                     Zephyr configuration
CMakeLists.txt               Firmware application build definition
src/main.c                   USB setup, HID callbacks, input worker threads
src/hid_reports.h            Hardware-independent report builders
tests/host/                  Host-side unit tests
tests/run_host_tests.sh      Native C11 test runner
README.md                    User setup, build, flash, and test notes
AGENTS.md                    This contributor and agent guide
.github/workflows/ci.yml     Pull request host tests and firmware build
```

## Local setup and commands

The existing development machine has a project-local environment and Zephyr
workspace. From the repository root:

```sh
source .venv/bin/activate
west --version
```

Run host tests from the repository root:

```sh
./tests/run_host_tests.sh
```

Build the firmware from `zephyrproject/`:

```sh
west build -b esp32s3_devkitc/esp32s3/procpu -d build ..
```

Flash through the UART connection and monitor logs from `zephyrproject/`:

```sh
west flash -d build
west espressif monitor
```

The serial device may need to be passed explicitly to the runner when automatic
detection does not select the UART connector. Check the local `west flash
--help` output for the installed runner's supported option. HID enumeration
uses the native USB connection, not the UART flashing connection.

## Feature development workflow

Use a behavior-first, test-first loop for changes that contain testable logic.
Do not make a separate test-only phase a prerequisite for ordinary features;
tests and implementation should be part of the same change.

1. **Inspect the current design and tests.** Find the code path, report format,
   existing test coverage, and any Zephyr API or devicetree dependency before
   editing. Avoid duplicating an existing test.
2. **Write observable acceptance criteria.** Spell out inputs, expected outputs,
   state transitions, boundary conditions, and failure behavior. Keep the
   criteria externally checkable. For example: “A move `(5, -2)` encodes those
   signed X/Y deltas; button state remains released.”
3. **Add or adjust a focused test first.** Put logic that can be tested without
   the USB stack in `src/hid_reports.h` or an appropriate hardware-independent
   module. Add coverage in `tests/host/test_hid_reports.c`. Run the host suite
   and confirm the new test fails for the missing behavior when practical.
4. **Implement the smallest coherent change.** Keep USB and Zephyr integration
   in the adapter/application layer. Don’t mock the whole Zephyr USB stack to
   test a few bytes of application logic.
5. **Run focused checks, then broader checks.** At minimum, run
   `./tests/run_host_tests.sh` after changing host-testable logic. For firmware
   changes, also run the ESP32-S3 `west build` command above. Address failures
   and report exactly what was run and what passed or failed.
6. **Review the diff.** Check report sizes and offsets against descriptors,
   signed-value encoding, buffer bounds, formatting, and unintended changes.
   Confirm generated files, build output, local SDK, and virtual environment
   have not entered Git.
7. **Commit only when requested.** Keep tests and their implementation
   together. Use a concise commit subject that describes the behavior.

### What belongs in each test layer

- **Host unit tests:** report encoding, input-to-report mapping, bounds,
  button/key state, and deterministic state transitions. These should be quick
  and need only a C11 compiler.
- **Firmware build checks:** Zephyr API use, Kconfig, devicetree, linker, and
  target-specific compile integration. A successful build does not establish
  that the host enumerates the USB device.
- **Hardware checks:** USB enumeration, host-visible keyboard/mouse interfaces,
  and actual report delivery. These need the ESP32-S3 connected over native USB;
  use UART logs to observe firmware state. The current smoke test types into
  the host's focused application and moves its cursor slightly, so make sure
  the host is in a suitable state before running it.

When a change only affects hardware interaction, add tests for the application
decisions that can be isolated, then describe the remaining board check. Do not
claim host enumeration or report delivery based only on compilation or a
firmware log that says it attempted a send.

## Test conventions

- Prefer tests that assert exact report bytes and meaningful behavior rather
  than implementation details.
- Include normal cases, zero/release cases, and relevant negative or boundary
  values. For signed mouse deltas, check positive and negative byte encodings.
- Keep tests deterministic: no USB device, timing assumption, network, or
  external service should be required by `tests/run_host_tests.sh`.
- The current host suite is a small standalone C11 executable. It is not a
  Zephyr `ztest` suite and does not exercise kernel scheduling or USB driver
  behavior. If the project grows, evaluate introducing Zephyr `ztest`/Twister
  for tests that need Zephyr facilities; retain lightweight native unit tests
  where they remain the simplest fit.
- If code changes alter report layout, update the descriptor-compatible
  implementation and tests together, and verify the firmware still builds.

## Change and handoff expectations

Before finishing a task, summarize the files changed, behavior added, commands
run, and test/build outcomes. Call out any hardware check that remains undone.
Do not state a check passed unless it was run and its result was observed. Do
not add credentials, machine-specific absolute paths, SDK binaries, build
outputs, or the local Zephyr checkout to the repository.
