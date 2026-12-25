# USB Mock firmware

Zephyr USB HID keyboard and mouse smoke test for the ESP32-S3 DevKitC. It
registers a boot-keyboard interface and a mouse interface, then sends one `a`
keypress and a small rightward mouse movement after the USB host configures both
interfaces. The key is delivered to the host's currently focused application;
the mouse report does not press any buttons.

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
the USB host to configure both interfaces before sending the test keypress and
mouse movement.

## Host unit tests

The HID report builders are independent of Zephyr and can be tested on the
host. Run the test script from the repository root:

```sh
./tests/run_host_tests.sh
```

The tests check keyboard press/release report bytes and mouse button, movement,
and wheel fields. They need a C11 compiler and do not require an ESP32-S3.
