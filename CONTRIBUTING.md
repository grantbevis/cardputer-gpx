# Contributing to Cardputer ADV GPX Logger

## Build and verify

Run from the project root in a Bash shell with Python 3.9+, a C++17 compiler and `xmllint` from libxml2. CI uses Python 3.12. Install PlatformIO in a Python virtual environment.

```sh
python3 -m venv .venv
source .venv/bin/activate
python -m pip install platformio==6.1.19
pio test -e native
samples=$(mktemp -d)
.pio/build/native/program --sample "$samples/track.gpx" "$samples/waypoints.gpx"
xmllint --noout "$samples/track.gpx" "$samples/waypoints.gpx"
pio run -e m5cardputer-adv
tools/package.sh
(cd dist && sha256sum -c SHA256SUMS)
```

The [native tests](test/test_gpx.cpp) exercise GPX formatting, storage recovery, timing and controls. Follow up with the [hardware checklist](docs/testing.md) for device behaviour.

[Packaging](scripts/package.py) uses PlatformIO’s flash settings and offsets to merge the bootloader, partition table, boot_app0 and application. It checks the image header and size, then writes `dist/cardputer-gpx-logger-merged.bin` and `dist/SHA256SUMS`.

## Hardware development

Follow the [Launcher install steps](README.md#install-with-launcher) to preserve Launcher. **A full USB upload replaces Launcher** and may reset stored preferences. To restore Launcher, use the [Launcher Flasher](https://bmorcelli.github.io/Launcher/) or M5Burner.

For direct development over USB-C, run `pio device list` to identify the port, then use the following commands. If upload cannot connect, hold G0 while powering on to enter download mode.

```sh
pio run -e m5cardputer-adv -t upload
pio device monitor -b 115200
```

The log includes the firmware version, state changes and coordinates. Redact real positions before sharing logs.

## Architecture

- [Main loop](src/main.cpp) reads GPS data, handles keyboard input, logs points and refreshes the display. GPS RX uses GPIO15 and TX uses GPIO13 at 115200 baud.
- [Logging policy](src/logger_policy.h) handles saved intervals, UTC freshness and keyboard activity. [Control lock](src/control_lock.h) tracks physical key presses and releases.
- [GPX formatting](src/gpx.h) builds UTC filenames, escapes names and formats GPX 1.1 tracks and waypoints. A 3D fix is required for track points. A waypoint accepts a 2D or 3D fix during recording.
- [Storage](src/gpx_store.h) handles publication and recovery for both kinds of file.

New files are staged before publication. For each subsequent point or waypoint, the logger saves a checksummed copy of the updated tail in `/gpx/.gpx-logger/`, syncs it, then overwrites the old closing tags and syncs the GPX. The write size stays bounded as the track grows. The recovery record is removed once the update succeeds.

The GPS UART configuration comes from the [reference firmware](https://github.com/DevinWatson/Cardputer-Adv-GPS-Info/blob/main/src/Cardputer_GPS_Info.ino). The SD and LoRa pin assignments come from the [Cardputer ADV pin map](https://docs.m5stack.com/en/core/Cardputer-Adv#pinmap) and [Cap LoRa-1262 pin map](https://docs.m5stack.com/en/cap/Cap_LoRa-1262#pinmap).

The SD bus uses SPI2 (FSPI) because the pinned M5GFX driver configures the display on SPI3 (HSPI). [M5GFX display driver](https://github.com/m5stack/M5GFX/blob/0.2.27/src/M5GFX.cpp#L2422) · [Arduino ESP32-S3 SPI mapping](https://github.com/espressif/arduino-esp32/blob/2.0.16/cores/esp32/esp32-hal-spi.c#L113)

## Regenerate the previews

With Python 3.9+ and a C++17 compiler, run the following from the repository root. The first command installs the pinned dependencies and can be skipped after a firmware build.

```sh
pio pkg install -e m5cardputer-adv
python3 tools/screenshots/generate.py
```

The [desktop renderer](tools/screenshots/render.cpp) runs [the firmware drawing code](src/display_ui.h) with sample data. It writes [240 × 135 originals](docs/images/native/) and [4× PNGs](docs/images/) with sharp pixel edges. Rounded corners can differ slightly from the physical LCD. CI runs `python3 tools/screenshots/generate.py --check` to flag stale previews.

## Release workflow

[CI](.github/workflows/ci.yml) runs on pull requests and pushes to `main`. It tests the code, checks sample XML and screenshots, and uploads the merged image and checksum as the `cardputer-gpx-logger` artifact.

1. Install the CI artifact through Launcher and complete the [hardware checklist](docs/testing.md). Record the tested commit and results.
2. Tag that commit with a new version such as `v1.2.3` and push the tag only when ready to publish.
3. The [release workflow](.github/workflows/release.yml) runs native tests, embeds the tag as `FW_VERSION`, packages the image and verifies its checksum. A successful `v*` tag push publishes the binary and `SHA256SUMS` automatically with generated release notes.
