# Hardware CI

Hardware CI runs the firmware on real ECUs, for what unit tests can't reach: `EFI_PROD_CODE`-only
paths, the ADC, CAN, timers, flash, and what a change physically does to the outputs. Each rig is an
ECU wired back to itself (a loopback): it fakes its own inputs (trigger, frequency sensors, an analog
input, CAN traffic) from its own outputs, so tests can change the configuration and check the result
on the pins, not just in what the firmware reports.

- Workflow: `.github/workflows/hardware-ci.yaml`, one job per rig, on self-hosted runners
- Scripts: this directory
- Tests: `java_console/autotest`, run against the ECU over its USB serial port. Each rig runs a suite
  class (`com.rusefi.HwCiAtlas`, `com.rusefi.HwCiF4Proteus`, `com.rusefi.HwCiF7Proteus`) listing its
  test classes. Tests for any board are in `com.rusefi.common`, tests for the loopback rig (Proteus and
  Atlas) in `com.rusefi.proteus`, and ones needing what only Atlas has (onboard sensors) in
  `com.rusefi.atlas`. A suite leaves out what its rig isn't wired for, or its chip doesn't do: the CAN
  loop needs jumpers 5-6, and only F7 and H7 rewrite their own bootloader (`BootloaderUpdateTest`).

## What a run does

1. `build_for_hw_ci.sh`: clean build of the board with `-DHARDWARE_CI`.
2. OpenOCD over SWD: erase the flash and write **only the bootloader**, so the chip boots into OpenBLT.
3. Build the autotest jar (`./gradlew :autotest:shadowJar` in `java_tools`).
4. `openblt_update.sh`: install the firmware through OpenBLT, the way users update. This tests the
   update path before any functional test runs.
5. `run_hw_ci.sh`: run the rig's suite.
6. On failure, `dump_core_state.sh` halts the ECU over SWD without resetting it and prints where it is
   and why (fault registers, stacked frame, the firmware's fault record in backup SRAM), and saves a RAM
   dump. The job uploads it as the `core-dump-<board>` artifact.

`-DHARDWARE_CI` makes these firmware changes, all for the rig:
- Proteus and Atlas default to the trigger simulator on Ign 11/12 (`board_configuration.cpp`).
- The `HW_CI_RIG` engine preset (`setHwCiRig()`, `config/engines/test_engine.cpp`) sets up the rest of
  the rig: see [Wiring](#wiring).
- Battery voltage is faked at 10 V if it reads under 8 V at boot (`init_sensors.cpp`), for rigs on USB power.
- The idle valve output follows "manual idle position" directly, so tests can use it as a PWM source.
- The main loop reports a stall that overlaps a flash write (`main_loop.cpp`), which tests fail on.

## Rigs

| Rig | Job `build-target` | Runner label | Suite | Wired |
|---|---|---|---|---|
| Atlas (STM32H7) | `atlas` | `hw-ci-atlas` | `HwCiAtlas` | 1-6. Analog loop (0) not yet |
| Proteus (STM32F4) | `proteus_f4` | `hw-ci-proteus` | `HwCiF4Proteus` | 0-4. An older Proteus without the second CAN bus, so no CAN loop |
| Proteus (STM32F7) | `proteus_f7` | `hw-ci-proteus-f7` | `HwCiF7Proteus` | 1-6. Analog loop (0) not yet |

The F4 Discovery suite (`HwCiF4Discovery`) no longer has a CI job and is being retired, but
`run_local.sh` can still run it. Its jumpers are PD1 to PC6 and PD2 to PA5.

Matrix fields in `hardware-ci.yaml`:

| Field | Meaning |
|---|---|
| `build-target`, `folder` | Board to build, as for `misc/jenkins/compile_other_versions/compile.sh` |
| `runs-on` | Runner label: the runner on the machine this rig's ECU and ST-Link are plugged into |
| `test-suite` | Suite class to run |
| `openocd-script` | `.github/workflows/openocd_ci_<rig>.cfg`. Pins the rig's ST-Link by its USB serial (`hla_serial`), so several rigs can share a machine |
| `ecu-serial` | The ECU's USB serial number, which comes from the STM32's unique ID. Firmware and OpenBLT both use it, so it's how the scripts find the ECU in `/dev/serial/by-id` across reboots. They never scan other ports |
| `erase-sectors` | Flash erased before writing the bootloader. On Atlas only bank 1 (`0 0 last`): bank 2 holds the tune. On F7 `0 0 last` is all of it, tune included |
| `pre-flash` | Extra OpenOCD commands before the erase. Atlas and Proteus F7 reset `BOOT_ADD0` to the bootloader: an interrupted bootloader update can leave it pointing at the firmware, which the erase removes, and the chip then faults on every reset |

## Wiring

Proteus and Atlas use the same roles on the same connector names: Atlas is designed to drop in where
a Proteus goes. Tests refer to the roles by TunerStudio pin name, through `com.rusefi.Rig`, so one suite
runs on both.

| # | Role | From | To | Proteus MCU (F4 and F7) | Proteus connector | Atlas MCU |
|---|---|---|---|---|---|---|
| 0 | Analog loop | Ign 10, through 1 kΩ, to Analog Volt 2, with 100 µF from Analog Volt 2 to ground | Analog Volt 2 (TPS1) | G4 -> C1 (`EFI_ADC_11`) | black35-27 -> white35-24 | D6 -> A1 (`EFI_ADC_1`) |
| 1 | Crank trigger | Ign 11 | Digital 1 | G3 -> C6 | black35-26 -> black23-10 | D5 -> G0 |
| 2 | Cam trigger | Ign 12 | Digital 2 | G2 -> E11 | black35-25 -> black23-1 | D4 -> G1 |
| 3 | Frequency loop A | Ign 9 | Digital 3 | G5 -> E12 | black35-28 -> black23-2 | D7 -> E10 |
| 4 | Frequency loop B | Ign 8 | Digital 4 | G6 -> E14 | black35-29 -> black23-3 | G9 -> E11 |
| 5 | CAN H | CAN1 H | CAN2 H | | black23-17 -> black23-22 | |
| 6 | CAN L | CAN1 L | CAN2 L | | black23-16 -> black23-21 | |

On Atlas every role is on a labelled header.

Why this works:
- Ignition outputs are 5 V push-pull, and digital inputs are non-inverting and tolerate ±24 V, so
  ignition output to digital input is a clean loopback with nothing in between.
- The RC filter on the analog loop turns duty cycle into voltage.
- Both boards terminate CAN on the board, so bridging their two buses makes a working two-node bus.
- The inputs' EXTI lines don't collide (Proteus 6/11/12/14, Atlas 0/1/10/11).

**12 V is optional.** On USB power alone the battery reads about 0 V, which the firmware takes as ignition off, so HW CI
firmware fakes 10 V whenever it reads under 8 V at boot. Two things still differ from a rig with 12 V: the 5 V sensor
supply can sag, so an unconnected temperature input may read as a valid cold sensor instead of a failed one (unassign it
if a test needs it missing), and `ProteusAnalogTest.testVbatt` needs the real thing. Only the Proteus F4 rig has 12 V.

Rules for presets and tests:
- **Keep Ign 8-12 free.** Only coils 1 to the cylinder count are initialized, so a preset with 7 or
  fewer cylinders is fine, but one with 8 or more must unassign coils 8-12 before using the loops.
  `HW_CI_RIG` is 4 cylinders and removes the rig's outputs from the coil list.
- `HW_CI_RIG` puts the trigger simulator on Ign 11/12 and the crank input on Digital 1, and uses the
  idle valve on Ign 10 as the analog loop's source, read back as TPS1.

## What the rig can observe

| Means | What | Limits |
|---|---|---|
| Analog loop (0) | Duty of whatever drives Ign 10, as voltage on Analog Volt 2 | No frequency (the RC averages it). About 0.1 s time constant: let it settle before reading |
| Frequency loops (3, 4) | Frequency of a source on Ign 9/Ign 8, read as VSS, aux speed, flex or a Lua frequency input | Needs a sensor configured on the matching digital input |
| Trigger loop (1, 2) | Real crank/cam edges: RPM, sync, trigger error counters, VVT position | |
| CAN loop (5, 6) | Frames sent on one bus received on the other (Lua `txCan`, the ECU's own broadcasts) | With one side disabled the other gets no ACK and sees bus errors: expect it |
| Output channels | Any sensor value, error counters, GPPWM/boost/idle/fan outputs | TunerStudio polling rate: a gap of a few ms is invisible |
| Console text | `pins` (which owner holds each pin), `sensorinfo` (registered sensors), `caninfo` | Pulled with `requestPendingTextMessages()` |

Not reachable on this rig: anything only visible within a few milliseconds, stepper motion, the
electronic throttle's H-bridge, and moving a looped pin from input to output (its ignition output would
fight it).

## Setting up a runner

Each rig needs a Linux machine running a self-hosted GitHub Actions runner with the rig's label
(`hw-ci-<rig>`), with the ECU's USB port and the rig's ST-Link plugged into it. The machine needs:
- `openocd`, `lsusb` and a JDK (the jobs build the firmware and the autotest jar themselves; the ARM
  toolchain comes from the repo).
- Access for the runner's user to the ST-Link and to `/dev/serial/by-id`.

To add a rig:
1. Wire it as in [Wiring](#wiring), and the ST-Link to the ECU's 10-pin Cortex debug header: SWDIO, SWCLK, NRST, 3.3 V
   and ground, the same on every rig.
2. Add `.github/workflows/openocd_ci_<rig>.cfg`, copying an existing one, with the ST-Link's serial in
   `hla_serial`.
3. Add a matrix entry to `hardware-ci.yaml` with the ECU's serial (the 24 hex digits in its
   `/dev/serial/by-id` name) and the runner's label.

## Running locally

`run_local.sh <board>` runs the same steps as CI against an ECU on your desk, with switches to skip
steps while iterating (`--no-build`, `--no-flash`, `--swd` to flash the full image without the OpenBLT
step) and to run single tests (`-- MiscTest#testRejectedCommandsFail`). See the top of the script.
It uses any ST-Link it finds and expects exactly one ECU in `/dev/serial/by-id` unless given
`--ecu-serial`.

On WSL, the ECU re-enumerates on every reset and on every jump to or from OpenBLT, so attach it from
Windows with `usbipd attach --wsl --auto-attach --busid <id>`, or it drops out of WSL at the first
reboot.

On any other Linux machine using USB/IP, a one-off `usbip attach` has the same problem. Keep retrying it in
a terminal for as long as the run lasts:
`sudo sh -c 'while :; do usbip attach --remote=<server> --busid=<id> 2>/dev/null; sleep 1; done'`

## Gotchas

- **A Proteus F7 can't be attached to over SWD after a power cycle** without holding reset ("examination failed").
  Most likely because its firmware sleeps when idle, and OpenOCD only enables debug during sleep once it has connected.
  Its OpenOCD config connects under reset, using the ST-Link's NRST. Don't copy that to Atlas: OpenOCD's H7 support
  can't connect under reset through this ST-Link transport.
- **OpenOCD leaves `DHCSR.C_DEBUGEN` set** after a session, so a fault handler's `BKPT` then halts the
  core instead of resetting it: the ECU looks dead. Clear it with `mww 0xE000EDF0 0xA05F0000` before
  `reset run`.
- **usbipd sometimes loses the ECU** after a reboot, so it isn't even in `usbipd list`. An SWD reset
  doesn't help; replugging it, into another USB port if need be, does. If auto-attach is stuck on
  "Device not found", pressing the ECU's reset button makes it re-enumerate.
- **Releasing a pin makes an edge.** A released pin goes to input with pull-up, so freeing an output
  that is looped to a trigger input fires a trigger event, which restarts "engine moved recently". Do
  all pin changes before stopping the engine.
- **A whole suite runs on one ECU without a reboot between tests**, so pins, sensors and the stimulator
  mode carry over from one test to the next.
- **Starting the stimulator is a configuration change**: with the engine stopped, it applies like a
  burn. Any test that starts the engine also exercises the stopped-burn path.
- **F4 and F7 don't write flash while a hardware trigger is running** (only stopped or self-stimulated
  engines write), so waiting for `FLASH_SUCCESS` after a burn times out there. Running-burn tests on the
  hardware trigger use `burnWithoutWaitingForFlash()`.
- **`Fields.java` comes from whichever board's config was generated last.** A unit test build
  regenerates it for the default board, so regenerate it for the board under test before running
  against an existing firmware build (`run_local.sh --no-build` does this).
- A sudden step in stimulator RPM (3000 to 800) gives one "too many teeth between sync points"
  warning: a stretched gap in the middle of a revolution, not a decoder problem.
