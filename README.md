# Cardputer ADV GPX Logger

> Disclaimer: This is vibe coded 🤖

Record GPS tracks and waypoints to a microSD card with the M5Stack Cardputer ADV and the Cap LoRa-1262 GPS adapter. The firmware writes GPX 1.1 files under `/gpx/` and uses GPS UTC for file names and timestamps. Track points require a fresh 3D fix, and the next point after a fix loss starts a new segment.

<p align="center">
  <img src="docs/images/recording.png" width="480" alt="Recording Pine Ridge with a 3D fix, 124 track points and three waypoints">
</p>

## Install with Launcher

1. Download `cardputer-gpx-logger-merged.bin` and `SHA256SUMS` from the project's GitHub Releases page. To verify the download, run `sha256sum -c SHA256SUMS` in the folder containing both files.
2. Copy the binary to a FAT32 microSD card or upload it through the Launcher WebUI. Select the binary in Launcher and choose **Install**. This keeps Launcher installed.
3. With the GPS adapter and card fitted, start the logger somewhere with a clear view of the sky. A cold GPS start can take several minutes.

## Record a track

Wait for UTC on the dashboard and press **Enter**. Check for **REC** and a **3D FIX**. The point counter increases as positions are saved. Press **w** to mark a location and **2** to stop. Check the filename and point count before powering down.

The default interval is 10 seconds. Older 1 or 2 second preferences migrate to 5 seconds. Recording requires a GPS date and time received within the last two seconds. A gap in GPS time starts a new segment when recording resumes.

The logger creates `/gpx/` automatically. A track named `Pine Ridge` might produce `2026-06-14_0912Z-pine-ridge.gpx`. The first waypoint creates a separate `-wpt.gpx` file with the same base name. A second recording with the same name in the same minute gets a suffix such as `_2`.

## Screen previews

These previews use the firmware layout, the M5GFX bitmap font and simulated GPS data.

| Searching for satellites | Naming a track |
| :---: | :---: |
| ![Waiting for a GPS fix](docs/images/searching.png) | ![Editing the name Pine Ridge](docs/images/editing.png) |
| **Locked while recording** | **Recording stopped** |
| ![Two of three unlock taps completed](docs/images/locked.png) | ![Stopped with 160 points and the saved filename](docs/images/stopped.png) |

## Keyboard controls

| Key | Action |
| --- | --- |
| Enter or `1` | Start a recording once GPS UTC and the SD card are available |
| `2` | Stop and display the file name and point count |
| `i` | Cycle through 5, 10, 30 and 60 seconds. The choice survives reboot. |
| `w` | Save a waypoint to the active session’s `-wpt.gpx` file |
| `n` | Edit the next track’s name while stopped. Enter saves, Del deletes and Esc (Fn + backtick) cancels. |
| `l` | Lock the dashboard controls. Tap any one key three times to unlock. |
| `d` | Toggle screen dimming |

## Display and recording indicator

The Dracula dashboard shows live coordinates, GPS fix, UTC, satellites, interval and session counts. The screen goes black after 60 seconds without a keypress. GPS and logging continue. Press and release any key to wake, then press the command you want. Errors wake the screen.

While locked, recording continues and the footer shows unlock progress. The first tap counts even when the screen is asleep. Switching keys starts a new sequence at 1/3. Holding a key counts once. A chord or screen timeout resets progress. Unlock taps never run commands. In the name editor, `l` types a letter.

The Stamp-S3A LED flashes green for 80 ms after a track point is saved. Waypoints and failed writes do not trigger it. The LED shares power with the backlight on GPIO38, so a brief glow is possible even with the LCD blank.

## After a power interruption

After an unexpected power loss, remount the card in the logger before importing files. A GPX may be incomplete until the logger finishes the interrupted update. Keep the hidden directory with the tracks. If cleanup fails after a save, recording stops with an alert. The next mount can repeat the update without duplicating the point. Recovery also understands older backup files. FAT corruption and physical card failures can still cause data loss.

## Development

See the [contributor guide](CONTRIBUTING.md) for builds, USB flashing, screenshots and releases. Use the [hardware checklist](docs/testing.md) to verify a build on the Cardputer ADV.

## License

This project is free software. You can redistribute it and modify it under the terms of the [GNU General Public License](LICENSE.md) as published by the Free Software Foundation, either version 3 or, at your option, any later version (`GPL-3.0-or-later`).

This software is provided without warranty. See [LICENSE.md](LICENSE.md) for details.
