# Vice Rewind 5.3 Preview

Vice Rewind is a fork of [Tenet-VI by Wilnox23](https://github.com/Wilnox23/Tenet-VI). See [the guide](README.md), [what changed](CHANGES.md), [building and testing](BUILD.md) and [credits](CREDITS.md).

Use the single `plugins/Rewind.asi` from the archive. The SDK, test simulator and source stay outside your game. Rewind stores up to 15 seconds of recent play. Start with free roam. Its history covers selected parts of the world, so a rewind may leave events, dialogue or vehicles changed. Save normally.

## Faster hold when injured

This setting is optional. It applies while your character is still alive and the free-roam low-health warning is active. The controller hold drops from 0.3 seconds to 0.1 seconds. It cannot undo a completed death.

1. Close the game. In the launcher’s active `plugins` directory, look for `Rewind-settings.ini`. Back up any existing copy.
2. If the file is missing, copy [the example](options/Rewind-settings.ini.example) to that folder and remove the final `.example` suffix. If you already have one, keep your other options and change only the low-health switch under `[Rewind]`.
3. Set `QuickInjuryRewind=1` to enable it, or set it to `0` for the standard hold. Keep `RestoreCriminalProfile=0`. This keeps profile checks read-only.

## Music

The optional Vice Air R5.5 Preview supplies the pause menu integration and supported music recovery. For a simple test choose a seekable song with at least 20 seconds already played. Hold both shoulders briefly and release. When crossing a song change or a protected scene, the radio can skip the seek. Live streams have no guaranteed seek history.
