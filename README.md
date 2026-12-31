![Vice Rewind](docs/vice-rewind.svg)

Based on [Tenet-VI by Wilnox23](https://github.com/Wilnox23/Tenet-VI). [Credits and licenses](CREDITS.md) · [Build from source](BUILD.md) · [Faster low-health hold](OPTIONS.md)

# Vice Rewind 5.3 Preview

[**Download Windows x64 ZIP**](https://github.com/jon2281/Vice-Rewind/releases/download/v5.3-preview/Vice-Rewind-5.3-Preview-Windows-x64.zip) · [SHA-256](https://github.com/jon2281/Vice-Rewind/releases/download/v5.3-preview/Vice-Rewind-5.3-Preview-SHA256SUMS.txt) · [Release page](https://github.com/jon2281/Vice-Rewind/releases/tag/v5.3-preview) · [Earlier 5.2 Preview](https://github.com/jon2281/Vice-Rewind/releases/tag/v5.2-preview)

**Rewind up to 15 seconds of offline Story Mode.** This update adds native DualSense controls, changes the keyboard shortcut and improves the handoff to your music. Built on [Tenet-VI by Wilnox23](https://github.com/Wilnox23/Tenet-VI).

## Start here

Back up your saves, close the game and use a separate profile. Move any old Rewind or Tenet-VI plug-in outside the active folders. Use a compatible runner with ViceHook 0.31.0 or newer. Copy **plugins/Rewind.asi** into your launcher’s **plugins** folder. Enable it in the profile if needed. Use one rewind plug-in at a time.

| Device | Hold to rewind |
| --- | --- |
| PlayStation 5 DualSense | L1 + R1 together |
| Xbox | LB + RB |
| Keyboard | Backtick (&#96;) |

Drive for 25 seconds, then hold and release. At **Start of rewind**, release when you’re ready. Press both shoulders together to rewind. L1 alone still opens the item wheel.

<picture>
  <source media="(max-width: 680px)" srcset="docs/rewind-drive-mobile.svg">
  <img src="docs/rewind-drive.svg" alt="Three steps to your first drive with Vice Rewind 5.3 Preview">
</picture>

## What we tested

On the development build, one full 15-second rewind and three short holds worked on native DualSense. The player confirmed the item wheel stayed closed and L1 alone still worked. YouTube Music confirmed all four seeks on the same tracks. The packaged plug-in passed 24 offline tests. We checked placement and rollback after extraction on three sample profiles.

## What we’re fixing

Traffic can still stop, disappear or jump, especially on long holds. We’re checking when vehicles unload and whether drivers keep moving after release. Dialogue, completed deaths, story events and criminal history cannot reliably be reversed.

## What we’ll test next

Compare the same busy road at low and high speed, check the first seconds after release, and repeat with Xbox, keyboard and native DualSense. We’ll also check track changes and short music history.

**Optional radio** · Use [Vice Air Radio R5.5 Preview](https://github.com/jon2281/Vice-Air-Radio/releases/tag/r5.5-preview) for Rewind Settings, supported music sync and Nina’s reactions. This ZIP contains one Rewind plug-in. Skip the older 5.2 radio add-on when using R5.5.

[Picture guide and roadmap](https://github.com/jon2281/Vice-Rewind-Source/blob/main/NEXT.md) · [Credits and licenses](https://github.com/jon2281/Vice-Rewind-Source/blob/preview/rewind-5.3/CREDITS.md) · [Original project](https://github.com/Wilnox23/Tenet-VI)

**Preview build** · Tested in offline Story Mode on Vodka Continued 1.1.4 in Legacy mode with VISE 1.2.1. Back up your profile. The game, launcher and loader are separate. The final package still needs a clean-PC test. GitHub’s automatic source archives are for developers.

The optional radio code is maintained in the [matching R5.5 source](https://github.com/jon2281/GTA-6-Custom-Radio-Station/tree/preview/vice-air-r5.5). The Windows package includes the same Rewind source under `Source/Vice-Rewind`.

[Back to the main project](https://github.com/jon2281/Vice-Rewind-Source) · [License](LICENSE)
