# Vice Rewind 5.3.2

Vice Rewind is a fork of [Tenet-VI by Wilnox23](https://github.com/Wilnox23/Tenet-VI). See [the guide](README.md), [what changed](CHANGES.md), [building and testing](BUILD.md) and [credits](CREDITS.md).

Copy `Rewind.asi` and the shared `ViceReport.exe` from the ZIP’s `plugins` folder. The SDK, test simulator and source stay outside your game. Rewind stores up to 15 seconds of recent play. Start with free roam. Its history covers selected parts of the world, so a rewind may leave events, dialogue or vehicles changed. Save normally.

## Does 5.3.2 rewind automatically?

**No. You start every rewind.** The optional setting changes the controller hold time. The rewind speed and 15-second history stay the same.

| During a free-roam warning | How to start |
| --- | --- |
| Standard | Hold **L1 + R1** on DualShock 4 or DualSense or **LB + RB** on Xbox for 0.3 seconds. |
| Faster hold | Hold both shoulders for 0.1 seconds. |
| Keyboard | Hold **backtick (&#96;)**. It starts immediately with either setting. |

Keep holding to go farther back. Release to resume. You must still be alive. The low-health warning can last two seconds after a big hit. Gradual damage may never trigger it. You can always try a normal manual hold before you die.

[Last Chance](NEXT.md#next-private-test--last-chance) is an optional automatic rewind experiment in a private test build. No setting in the 5.3.2 download enables it.

## Faster hold when injured

1. Close the game. In the launcher’s active `plugins` directory, look for `Rewind-settings.ini`. Back up any existing copy.
2. If the file is missing, copy [the example](options/Rewind-settings.ini.example) to that folder and remove the final `.example` suffix. If you already have one, keep your other options and change only the low-health switch under `[Rewind]`.
3. Set `QuickInjuryRewind=1` to enable it, or set it to `0` for the standard hold. Keep `RestoreCriminalProfile=0`. This keeps profile checks read-only.

## Music

The optional Vice Air R5.5.1 supplies the pause menu integration and supported music recovery. For a simple test choose a seekable song with at least 25 seconds already played. Hold both shoulders briefly and release. When crossing a song change or a protected scene, the radio can skip the seek. Live streams have no guaranteed seek history.
