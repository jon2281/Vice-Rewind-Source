![Vice Rewind 5.3.2](docs/vice-rewind.svg)

<p align="center">Take back up to 15 seconds of driving and game audio in offline Story Mode. Release to try the turn again.</p>

<p align="center">
  <a href="https://github.com/jon2281/Vice-Rewind/releases/download/v5.3.2/Vice-Rewind-5.3.2-Windows-x64.zip"><strong>Download 5.3.2 for Windows x64</strong></a>
  &nbsp; <a href="https://github.com/jon2281/Vice-Rewind/releases/tag/v5.3.2"><img alt="Vice Rewind ZIP downloads on GitHub, total and latest stable" src="https://raw.githubusercontent.com/jon2281/Vice-Rewind/download-counts/overview.svg" align="absmiddle"></a>
</p>
<p align="center"><a href="#first-rewind">Setup</a> · <a href="NEXT.md">Roadmap</a> · <a href="https://github.com/jon2281/Vice-Rewind/releases/tag/v5.3.2">Release notes</a> · <a href="docs/reporting.md">Report an issue</a> · <a href="https://gta6-mods.fr/en/vice-rewind/">GTA6-Mods.fr</a> · <a href="https://github.com/jon2281/Vice-Rewind/releases">All versions</a> · <a href="https://github.com/jon2281/Vice-Rewind/releases/download/v5.3.2/Vice-Rewind-5.3.2-SHA256SUMS.txt">SHA-256</a> · <a href="CREDITS.md">Credits</a></p>

Based on [Tenet-VI by Wilnox23](https://github.com/Wilnox23/Tenet-VI/tree/v0.8.7). [Credits and licenses](CREDITS.md) · [GPL v3](LICENSE)

**Fixed in 5.3.2** · The rewind effect now skips making copies of aircraft and watercraft. A boat, a Dodo plane and a Buzzard helicopter each stayed single during our Tequila test. Thanks to **GTA6forever736** for reporting the duplication.

## First rewind

1. **Close the game and launcher.** Back up your profile. Use offline Story Mode with **ViceHook 0.31.0 or newer**.
2. **Keep one rewind plug-in.** Move any earlier Rewind or Tenet-VI plug-in outside the active mod folders. Extract the ZIP. Copy **`Rewind.asi`** and **`ViceReport.exe`** from `plugins` into the active launcher’s `plugins` folder. If you have Vice Air R5.5.1, keep its identical reporter. Enable Rewind in your mod profile if needed.
3. **Drive in free roam** for 25 seconds. Hold both shoulder buttons together or use the backtick key. Let go to resume. At **Start of rewind**, the game waits for you to release.

![Hold L1 plus R1 on PS4 or PS5, LB plus RB on Xbox, or backtick on a keyboard](docs/controls-53.svg)

**Rewind starts when you press the controls.** [Faster hold](OPTIONS.md) shortens the wait at low health. Automatic rewind remains in private testing.

<details>
<summary><strong>Controller help and restoring the previous version</strong></summary>

Release both shoulders first. Press them within a quarter second of each other and hold for about a second. Hold L1 by itself to open the item wheel. If nothing happens, try the backtick key with the game in focus and menus closed.

For PS4, both standard DualShock 4 formats passed software checks. A virtual DualShock 4 started two holds in the simulator. OkinawaGaijin, who reported the wired PS4 issue on Tequila, confirmed the fix on their controller. More feedback on Bluetooth is welcome.

To go back, close the game and launcher. Move the new Rewind.asi outside the active folder. Restore your backed-up plug-in. Keep the reporter if Vice Air uses it.

</details>

## Music and DJ Nina

Vice Rewind works on its own. Add [Vice Air Radio R5.5.1](https://github.com/jon2281/Vice-Air-Radio/releases/tag/r5.5.1) for the Rewind Settings pause page, same-song music recovery and Nina’s 12 recorded reactions. Skip the old 5.2 radio add-on. Let a seekable song play for 25 seconds before the first rewind. Track changes, short history and live streams can interrupt music sync.

## Vehicle fix

![One boat, one Mammoth Dodo and one Buzzard in testing](docs/vehicle-fix.svg)

The trail effect used to prepare vehicle copies even before rewind. We disabled those copies for aircraft, watercraft and unknown types and limited retries on the road.

## Report an issue

Open **`plugins\ViceReport.exe`** while the game is running. If Vice Air R5.5.1 is installed, **Pause → Report an issue** opens the same form.

1. Describe the problem. Include your launcher, mod version and what you expected. You can add the last 60 seconds of mod events and one screenshot.
2. Select **Review report**. Check for private info, then choose **Copy ZIP**.
3. Open a Discord DM with **jfox64**, paste with **Ctrl+V** and press **Send**. If needed, send a friend request first.

**No GitHub account needed.** Copying the ZIP keeps it on your PC until you send it. [Picture guide and privacy details](docs/reporting.md).

![Review report, Copy ZIP and where to send the file on Discord](docs/report-discord.png)

**Known limits** · Other traffic can still stop, move or disappear. Rewind cannot undo a completed death. Dialogue, relationships, criminal history and scripted events may stay changed. Keep saving normally.

[Test results and roadmap](NEXT.md) · [Release notes](CHANGES.md) · [Build instructions](BUILD.md) · [Exact release source](https://github.com/jon2281/Vice-Rewind-Source/tree/v5.3.2)

<sub>GitHub counts refresh periodically. Total covers all Vice Rewind Windows releases and previews. Latest counts the current stable ZIP. GTA6-Mods.fr has a separate count.</sub>

---

[Vice Air Radio](https://github.com/jon2281/GTA-6-Custom-Radio-Station) · [Vice Rewind](https://github.com/jon2281/Vice-Rewind-Source) · [Vodka Presence](https://github.com/jon2281/Vodka-Presence)
