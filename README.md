![Vice Rewind 5.3.1](docs/vice-rewind.svg)

<p align="center">Take back up to 15 seconds of driving and game audio in offline Story Mode. Release to try the turn again.</p>

<p align="center">
  <a href="https://github.com/jon2281/Vice-Rewind/releases/download/v5.3.1/Vice-Rewind-5.3.1-Windows-x64.zip"><strong>Download 5.3.1 for Windows x64</strong></a>
  &nbsp; <a href="https://github.com/jon2281/Vice-Rewind/releases/tag/v5.3.1"><img alt="Downloads of the 5.3.1 Windows ZIP" src="https://raw.githubusercontent.com/jon2281/Vice-Rewind/download-counts/windows.svg" align="absmiddle"></a>
</p>
<p align="center"><a href="#first-rewind">Setup</a> · <a href="NEXT.md">Roadmap</a> · <a href="https://github.com/jon2281/Vice-Rewind/releases/tag/v5.3.1">Release notes</a> · <a href="https://gta6-mods.fr/en/vice-rewind/">GTA6-Mods.fr</a> · <a href="https://github.com/jon2281/Vice-Rewind/releases">All versions</a> · <a href="https://github.com/jon2281/Vice-Rewind/releases/download/v5.3.1/Vice-Rewind-5.3.1-SHA256SUMS.txt">SHA-256</a> · <a href="CREDITS.md">Credits</a></p>

Based on [Tenet-VI by Wilnox23](https://github.com/Wilnox23/Tenet-VI/tree/v0.8.7). [Credits and licenses](CREDITS.md) · [GPL v3](LICENSE)

**New in 5.3.1** · Vice Rewind now reads **L1 + R1** on both standard DualShock 4 revisions. Thanks to OkinawaGaijin for reporting the missed input. Two holds worked with a virtual PS4 controller in the ViceHook simulator. We’re still looking for confirmation with a wired DualShock 4 in Tequila.

## First rewind

1. Back up your profile. Close GTA and the launcher. Use offline Story Mode with **ViceHook 0.31.0 or newer**.
2. Move any earlier Rewind or Tenet-VI plug-in outside active mod folders. Keep your settings and saves. Extract the ZIP and copy only **`plugins\Rewind.asi`** into the launcher’s **`plugins`** folder. Enable it in your mod profile if required.
3. Start in free roam. Drive for 25 seconds. Hold the controls below for a few seconds and let go.

![DualShock 4 or DualSense L1 plus R1, Xbox LB plus RB, keyboard backtick](docs/controls-53.svg)

| Device | Hold to rewind |
| --- | --- |
| PS4 DualShock 4 | **L1 + R1** together |
| PS5 DualSense | **L1 + R1** together |
| Xbox | **LB + RB** together |
| Keyboard | **Backtick (&#96;)**, formerly Page Down |

Release both shoulders first. Press them within a quarter second of each other and hold for about a second. L1 on its own still opens the item wheel. At **Start of rewind**, the mod waits until you let go.

**If nothing happens**, try backtick with the game in focus and the phone and menus closed. If the key works, tell us your launcher, controller and connection in [a report](https://github.com/jon2281/Vice-Rewind/issues). You can test without installing a remapper.

## Music and DJ Nina

Vice Rewind works on its own. Add [Vice Air Radio R5.5](https://github.com/jon2281/Vice-Air-Radio/releases/tag/r5.5) for the Rewind Settings pause page, same-song music recovery and Nina’s 12 recorded reactions. Skip the old 5.2 radio add-on. Let a seekable song play for 25 seconds before the first rewind. Track changes, short history and live streams can interrupt music sync.

## What can stay changed

**Keep saving normally.** Rewind restores parts of the world. Cars can bounce, stop or disappear. Dialogue, completed deaths, criminal history, relationships and scripted events can stay changed. Start in free roam.

<details>
<summary><strong>Faster rewind at low health and how to go back</strong></summary>

**Will it rewind automatically at low health?** In 5.3.1 you still press the buttons. [Faster hold](OPTIONS.md) shortens the wait from 0.3 to 0.1 seconds during a free-roam warning. [Last Chance](NEXT.md#next-private-test--last-chance) is a private experiment.

To roll back, close GTA and the launcher, move the new **Rewind.asi** out of the active folder and restore your backed-up copy. Leave your radio and saves in place.

</details>

[Build from source](BUILD.md) · [What changed](CHANGES.md) · [Report a problem](https://github.com/jon2281/Vice-Rewind/issues)

---

[Vice Air Radio](https://github.com/jon2281/GTA-6-Custom-Radio-Station) · [Vice Rewind](https://github.com/jon2281/Vice-Rewind-Source) · [Vodka Presence](https://github.com/jon2281/Vodka-Presence)
