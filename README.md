# USB Mock firmware

Zephyr USB HID keyboard and mouse input generator for the ESP32-S3 DevKitC. It
registers a boot-keyboard interface and a mouse interface, then starts three
independent workers after the USB host configures both interfaces:

- Random horizontal mouse movement at intervals of 15 to 30 seconds. Movement
  is at least 15% of a configurable reference screen width (default 1920
  relative HID counts). Mouse buttons remain released.
- Random non-printing keyboard keys or modifier-only Ctrl/Alt reports at
  intervals of 15 to 30 seconds.
- Alt+Tab sequences at intervals of 15 to 30 seconds, with 1 to 7 Tab presses
  while Alt is held.

The mouse uses relative HID reports. USB HID does not report the host display
resolution or pointer acceleration to the device, so a relative-count distance
cannot guarantee an exact percentage of screen pixels. Set
`CONFIG_USB_MOCK_REFERENCE_SCREEN_WIDTH` to the desired reference width in
relative counts when configuring the application. The default is 1920, making
the minimum movement 288 counts.

Both keyboard workers share a mutex around complete key sequences, so their
reports cannot interleave or leave Alt held during another key press.

## Hardware input enable switch

The random input generators start disabled. Wire the push button between GPIO4
and ground; the firmware enables the internal pull-up and debounces presses.
Each press toggles all three input workers. An LED connected from GPIO12 through
a suitable current-limiting resistor to ground lights while input generation is
enabled. Disabling input sends neutral keyboard and mouse reports so held keys
or movement do not remain active on the host.

## Zephyr workspace

This project uses Zephyr v4.5.1 in `zephyrproject/`, the matching Zephyr SDK
1.0.1 in `.tools/`, and a project-local Python environment in `.venv/`.
Activate the environment before running west commands:

```sh
source .venv/bin/activate
west --version
```

## Build

Run these commands from the Zephyr workspace directory:

```sh
cd zephyrproject
west build -b esp32s3_devkitc/esp32s3/procpu -d build ..
```

If your module variant requires a different board qualifier, check the available
targets with `west boards | grep esp32s3_devkitc`.

## Flash and monitor

Connect the UART connector and native USB connector to the computer. Run these
commands from `zephyrproject/`:

```sh
west flash -d build
west espressif monitor
```

The serial device must be accessible to your user. `west flash` uses the UART
runner. The HID interface uses the native USB connector, and the app waits for
the USB host to configure both interfaces before starting the input workers.

## Host unit tests

The HID report builders are independent of Zephyr and can be tested on the
host. Run the test script from the repository root:

```sh
./tests/run_host_tests.sh
```

The tests check keyboard press/release report bytes and mouse button, movement,
and wheel fields. They need a C11 compiler and do not require an ESP32-S3.
