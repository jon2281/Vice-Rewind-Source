# Vice Rewind 5.3.2

**Fixed a cause of repeated boats, planes and helicopters.** Rewind could prepare extra copies of the current vehicle for a trail effect, even before you pressed rewind. It now skips aircraft, watercraft and unknown types. Thank you to **GTA6forever736** for reporting this.

- Limited how often a missing road vehicle copy can be requested. The basic effect is used when the trail renderer is unavailable.
- Added the protected-scene hint to native PlayStation input. Hold L1 + R1 on PS4 or PS5, LB + RB on Xbox, or the backtick key on a keyboard.
- Manual rewind still covers up to 15 seconds. The experimental automatic low-health mode stays in private testing.

## Reporting

Open **`plugins\ViceReport.exe`** while the game is running. If Vice Air R5.5.1 is installed, **Pause → Report an issue** opens the same form.

Choose your mod, describe what happened and review the report. You can include up to 60 seconds of mod events and choose an existing screenshot. **Copy ZIP** lets you paste the file into a chat without a GitHub account. You decide when to send it. [See the form and privacy details](https://github.com/jon2281/Vice-Rewind-Source/blob/main/docs/reporting.md).

**How we checked it.** In Tequila 1.1.0 Native, one boat, a Mammoth Dodo and a Buzzard stayed single through separate checks. The player confirmed each visually and the log showed the effect being skipped. The release build passed 25 tests including 574 trail checks and 48 renderer checks. The reporter passed 251 offline checks. The in-game checks used a test build. The renderer fallback was tested offline.

**Known limits** · Other traffic can still stop, move or disappear. A rewind may leave dialogue, completed deaths, relationships, criminal history and scripted events unchanged. Keep saving normally.

[Release files](https://github.com/jon2281/Vice-Rewind/releases/tag/v5.3.2) · [Matching source](https://github.com/jon2281/Vice-Rewind-Source/tree/v5.3.2) · [Earlier releases](https://github.com/jon2281/Vice-Rewind/releases)
