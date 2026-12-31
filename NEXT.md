# Vice Rewind 5.3 · Testing and roadmap

[Setup](README.md) · [Windows download](https://github.com/jon2281/Vice-Rewind/releases/download/v5.3/Vice-Rewind-5.3-Windows-x64.zip) · [Release notes](https://github.com/jon2281/Vice-Rewind/releases/tag/v5.3) · [Credits](CREDITS.md)

## In 5.3

Hold the two shoulders together on a native DualSense, use Xbox LB + RB or hold the backtick key. A timer shows how much history is left. The new limit message waits for release. Recovery after repeated seeks and traffic restoration have been adjusted.

![Drive, rewind and release](docs/rewind-drive.svg)

## Next private test · Last Chance

**Version 5.3 requires a button press.** [Faster hold](OPTIONS.md) shortens the wait during a low-health warning. You still start the rewind yourself.

We’re testing an optional **Auto rewind** setting for free roam. Pick **Off** (the default), **1%**, **2%** or **3%** under **Pause → Rewind Settings**. If a hit leaves you alive at or below your chosen limit, Last Chance will look for a healthier moment about three seconds back, or up to five seconds back if needed.

We’ll check that it stays out of missions, menus and cutscenes, that it won’t loop after a hit and that manual controls still work. A hit that goes straight to zero can get through. Last Chance cannot undo a completed death.

## What we checked

- **In game** · One 15-second hold and three shorter holds worked on DualSense. L1 alone still opened the item wheel. YouTube Music confirmed four same-song seeks. Two new Nina recordings played clearly.
- **In the ZIP** · 24 offline tests passed. Installation and rollback checks covered a new folder, an upgrade and a setup paired with Vice Air. The original profile, radio and test save were unchanged after rollback.

## Known issues and next tests

| Area | What can happen | What we’ll test next |
| --- | --- | --- |
| Traffic | Nearby vehicles can bounce, stop or disappear. | Compare the same route at two speeds. Watch the right lane and the first seconds after release. |
| Input | Pressing L1 early can open the item wheel. | Repeat short and full holds on DualSense, Xbox and keyboard. |
| Music | A track change or too little history can interrupt a seek. | Repeat holds near a track boundary and after a pause. |
| Story events | A conversation, scripted event or completed death may stay changed. | Check safer boundaries in free roam and scripted scenes. |

**Later research** · More reliable vehicle and pedestrian recovery. Rewind is a short driving history. It cannot restore an entire save, relationship or criminal profile.

## Test setup

The development drive used offline Story Mode with Vodka Continued 1.1.4 Legacy and VISE 1.2.1. We checked the VISE 1.2.2 update offline. A clean-PC test and an in-game 1.2.2 run are still open.
