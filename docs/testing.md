# Cardputer ADV hardware acceptance checklist

Use the [CI artifact](../CONTRIBUTING.md#release-workflow) for the commit being tested. Record the commit, Launcher version, card type, adapter and results. Mark each item passed, failed or untested. Use a spare FAT32 card with backed-up contents for power interruption tests.

## Installation and startup

- [ ] Install the merged image through [Launcher](../README.md#install-with-launcher). Confirm the dashboard loads and Launcher remains available after a power cycle.
- [ ] Boot without a card. Press Enter and check for an SD error without a crash. Power down, insert the card and retry.
- [ ] Start before GPS UTC is available. Confirm recording is refused. With the Cap LoRa-1262 connected and a clear view of the sky, wait for UTC and a 3D fix. Confirm Enter starts recording and the logger creates `/gpx/` and `/gpx/.gpx-logger/`.

## Tracks and waypoints

- [ ] At start, capture `date -u` on a computer. Match the filename to that UTC minute and the metadata time to the reference within one recording interval. Account for the filename’s minute precision at minute boundaries.
- [ ] Change the interval during recording with `i`. Cycle through 5, 10, 30 and 60 seconds. With a stable fix, compare successive GPX times against each selection. Reboot and check the last selection persists.
- [ ] Block GPS reception until the fix drops, then restore it. Check there are no points in the gap and the next point starts a new `<trkseg>` in the same file.
- [ ] If using controlled GPS input, pause RMC sentences for over two seconds while GGA and GSA continue. Check that UTC clears, points pause and waypoints are refused. Restore RMC and check for a fresh timestamp in a new segment.
- [ ] Save three waypoints with `w`. Verify the separate `-wpt.gpx` contains `WPT001`, `WPT002` and `WPT003`.
- [ ] Stop with `2`. Compare the displayed filename and point count with the card. Copy both files to a computer and run the checks below using their actual names.

```sh
xmllint --noout track.gpx waypoints.gpx
xmllint --xpath 'count(//*[local-name()="trkpt"])' track.gpx
```

## Names and collisions

- [ ] Enter `Sample Track & Name` with `n`. The filename should match `YYYY-MM-DD_HHMMZ-sample-track-name.gpx`. Check the raw XML for `Sample Track &amp; Name` and run `xmllint --noout` on the file.
- [ ] Record twice in the same UTC minute with the same unused name. Check the second filename ends in `_2.gpx` and the first file is intact.
- [ ] Use a 32-character name such as `0123456789abcdef0123456789abcdef`. Confirm the track and waypoint files open on a computer.

## Controls and power

- [ ] Check the [screen previews](../README.md#screen-previews) against the display. Try dimming, editing, saving and cancelling. Confirm a green flash follows each saved point.
- [ ] Lock with `l`. Hold a key and verify it counts only once. Switch keys to restart progress at 1/3. Tap that same key twice more to unlock. Try `2` as the unlock key and verify recording continues.
- [ ] Let the screen go dark for 60 seconds, including a trial with a key held. Verify logging continues. When unlocked, the first wake tap must not run a command. When locked, it should count toward unlocking.
- [ ] Cut power mid-recording on the spare card. Reboot **with the card in the logger** to allow recovery. Stop and power down before moving the card to a computer. Run `xmllint --noout` on the recovered files and check the final points for duplicates or unexpected loss. Record any SD alert and keep the hidden recovery directory for diagnosis.
