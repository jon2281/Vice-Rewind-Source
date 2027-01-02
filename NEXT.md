# Vice Rewind 5.3.2 · Testing and roadmap

[Setup](README.md) · [Windows download](https://github.com/jon2281/Vice-Rewind/releases/download/v5.3.2/Vice-Rewind-5.3.2-Windows-x64.zip) · [Release notes](https://github.com/jon2281/Vice-Rewind/releases/tag/v5.3.2) · [Credits](CREDITS.md)

## In 5.3.2

**Fixed a cause of repeated boats, planes and helicopters.** Rewind could prepare extra copies of the current vehicle for a trail effect, even before you pressed rewind. It now skips aircraft, watercraft and unknown types. Thank you to **GTA6forever736** for reporting this.

- Limited how often a missing road vehicle copy can be requested. The basic effect is used when the trail renderer is unavailable.
- Added the protected-scene hint to native PlayStation input. Hold L1 + R1 on PS4 or PS5, LB + RB on Xbox, or the backtick key on a keyboard.
- Manual rewind still covers up to 15 seconds. The experimental automatic low-health mode stays in private testing.

![First steps](docs/vehicle-fix.svg)

## What we checked

**How we checked it.** In Tequila 1.1.0 Native, one boat, a Mammoth Dodo and a Buzzard stayed single through separate checks. The player confirmed each visually and the log showed the effect being skipped. The release build passed 25 tests including 574 trail checks and 48 renderer checks. The reporter passed 251 offline checks. The in-game checks used a test build. The renderer fallback was tested offline.

The vehicle test session also included a full 15-second DualSense rewind and three shorter holds. During the first hold eight original traffic vehicles were unavailable at release. That count does not tell us which were visible. The fix targets unwanted copies of the current vehicle.

## Known issues and next tests

| Area | What can happen | What we’ll test next |
| --- | --- | --- |
| Traffic | Nearby vehicles can bounce, stop or disappear. | Compare the same route at two speeds. Watch the right lane and the first seconds after release. |
| Input | Pressing L1 early can open the item wheel. | Repeat the wired test on a second DualShock 4, then check Bluetooth, DualSense, Xbox and keyboard. |
| Music | A track change or too little history can interrupt a seek. | Repeat holds near a track boundary and after a pause. |
| Story events | A conversation, scripted event or completed death may stay changed. | Check safer boundaries in free roam and scripted scenes. |

**Later research** · More reliable vehicle and pedestrian recovery. Rewind is a short driving history. It cannot restore an entire save, relationship or criminal profile.

## Next private test · Last Chance

**Version 5.3.2 requires a button press.** [Faster hold](OPTIONS.md) shortens the wait during a low-health warning. You still start the rewind yourself.

We’re testing an optional **Auto rewind** setting for free roam. In the private build the choices are **Off** (the default), **1%**, **2%** or **3%** under **Pause → Rewind Settings**. If a hit leaves you alive at or below your chosen limit, Last Chance will look for a healthier moment about three seconds back, or up to five seconds back if needed.

The simulated checks covered missions, menus, cutscenes, repeated hits and manual control. In-game testing is still ahead. A hit that goes straight to zero can get through. Last Chance cannot undo a completed death.

## What still needs a player check

- OkinawaGaijin confirmed that the PS4 fix worked after reporting the issue with a wired controller on Tequila. Our own test used a virtual DualShock 4. Another model and a Bluetooth test would help.
- More boat and aircraft models, switching vehicles and reloading a save.
- A first install on a second PC and a report with the menu closed.

[How reporting works](docs/reporting.md) · [Supported radio menus](https://github.com/jon2281/GTA-6-Custom-Radio-Station/blob/vice-air/docs/pause-row.md)
