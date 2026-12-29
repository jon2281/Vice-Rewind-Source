# Vice Rewind · 5.3.7 test build

<p align="center">
  Built on <a href="https://github.com/Wilnox23/Tenet-VI/tree/v0.8.7"><strong>Tenet-VI v0.8.7</strong></a> by <a href="https://github.com/Wilnox23"><strong>Wilnox23</strong></a> · <a href="https://github.com/jon2281/Vice-Rewind-Source">Source fork and history</a><br>
  <sub>ViceHook · GTA VI NativeDB · Kerosene · VISE · <a href="CREDITS.md">All credits and licenses</a></sub>
</p>

**Source preview · offline Story Mode.** For the packaged version, use [5.2 Preview](https://github.com/jon2281/Vice-Rewind/releases/tag/v5.2-preview). The [release guide](https://github.com/jon2281/Vice-Rewind) and [release source](https://github.com/jon2281/Vice-Rewind-Source) remain available.

## Changes in this branch

### In free roam

Hold **LB + RB** on Xbox, **L1 + R1** on PlayStation or the **backtick key** on a keyboard. Release to resume. This branch checks the recorded seat, gives a detached rider one bounded retry under strict conditions and leaves a confirmed occupant free to get out. The player can still see people make a new decision after release.

The last drive with the earlier 5.3.6 radio returned 41 matching seat checks across six rewinds. The follow-up placement path was exercised in simulation only. All six YouTube Music seeks were confirmed on that drive. These are observations from one session.

### Build and test

Follow the build commands in [BUILD.md](BUILD.md). All 18 rewind tests passed. The [optional radio overlay](bridge/README.md) corresponds to the 5.3.8 preview. Earlier [release tests](docs/testing.md) and the 5.2 installer notes describe the public package.

A rewind cannot restore a completed death, a checkpoint or every line of scripted dialogue. Criminal Profile comparisons remain read-only by default.

## Pairing

The matching companion is [Vice Air 5.3.8](https://github.com/jon2281/GTA-6-Custom-Radio-Station/tree/preview/vice-air-5.3.8). Use only one copy of each plug-in. The optional DJ recordings are separate from the source code.

[Credits and licenses](CREDITS.md) · [Original release guide](https://github.com/jon2281/Vice-Rewind)
