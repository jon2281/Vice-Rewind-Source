# Vice Rewind 5.3.1 · Testing and roadmap

[Setup](README.md) · [Windows download](https://github.com/jon2281/Vice-Rewind/releases/download/v5.3.1/Vice-Rewind-5.3.1-Windows-x64.zip) · [Release notes](https://github.com/jon2281/Vice-Rewind/releases/tag/v5.3.1) · [Credits](CREDITS.md)

## In 5.3.1

Hold the two shoulders together on a DualShock 4 or DualSense, use Xbox LB + RB or hold the backtick key. A timer shows how much history is left. The new limit message waits for release. Recovery after repeated seeks and traffic restoration have been adjusted.

![Drive, rewind and release](docs/rewind-drive.svg)

## Next private test · Last Chance

**Version 5.3.1 requires a button press.** [Faster hold](OPTIONS.md) shortens the wait during a low-health warning. You still start the rewind yourself.

We’re testing an optional **Auto rewind** setting for free roam. Pick **Off** (the default), **1%**, **2%** or **3%** under **Pause → Rewind Settings**. If a hit leaves you alive at or below your chosen limit, Last Chance will look for a healthier moment about three seconds back, or up to five seconds back if needed.

The simulated checks covered missions, menus, cutscenes, repeated hits and manual control. In-game testing is still ahead. A hit that goes straight to zero can get through. Last Chance cannot undo a completed death.

## Controller checks in 5.3.1

We reproduced the missing input in 5.3. The fix passed checks for both wired DualShock 4 report formats. A USB DualSense presented to Windows as a **virtual DualShock 4 v2** started and stopped two rewinds in the ViceHook simulator. The test excluded native PS5 input. L1 alone left rewind idle.

The release build passed 24 project tests and 37 controller scenarios, including Bluetooth report samples, disconnects, buttons held at reconnect, the phone and pause menu. **A physical DualShock 4 in Tequila still needs confirmation.**

## Earlier checks in 5.3

- **In game** · One 15-second hold and three shorter holds worked on DualSense. L1 alone still opened the item wheel. YouTube Music confirmed four same-song seeks. Two new Nina recordings played clearly.
- **In the ZIP** · 24 offline tests passed. Installation and rollback checks covered a new folder, an upgrade and a setup paired with Vice Air. The original profile, radio and test save were unchanged after rollback.

## Known issues and next tests

| Area | What can happen | What we’ll test next |
| --- | --- | --- |
| Traffic | Nearby vehicles can bounce, stop or disappear. | Compare the same route at two speeds. Watch the right lane and the first seconds after release. |
| Input | Pressing L1 early can open the item wheel. | Try a physical USB DualShock 4 in Tequila, then check Bluetooth, DualSense, Xbox and keyboard. |
| Music | A track change or too little history can interrupt a seek. | Repeat holds near a track boundary and after a pause. |
| Story events | A conversation, scripted event or completed death may stay changed. | Check safer boundaries in free roam and scripted scenes. |

**Later research** · More reliable vehicle and pedestrian recovery. Rewind is a short driving history. It cannot restore an entire save, relationship or criminal profile.

## Test setup

For 5.3 we drove in offline Story Mode with Vodka Continued 1.1.4 Legacy and VISE 1.2.1. The release passed offline checks with VISE 1.2.2. A clean Windows install and more in-game checks are still open.

**VISE 1.2.5** · A separate Vice Air build passed offline checks for both pause menus. We still need an in-game check. The [menu guide](https://github.com/jon2281/GTA-6-Custom-Radio-Station/blob/vice-air/docs/pause-row.md) covers the public radio. Manual rewind works independently of the optional radio menu.
