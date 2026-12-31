# Vice Rewind · 5.3 Preview

[Current 5.2 download](README.md) · [Vice Air Radio](https://github.com/jon2281/GTA-6-Custom-Radio-Station) · [Credits](CREDITS.md)

**In testing** · A native PS5 button pair, a new keyboard shortcut and better traffic recovery. Vice Rewind builds on [Tenet-VI by Wilnox23](https://github.com/Wilnox23/Tenet-VI). Use only one rewind plug-in in offline Story Mode.

<picture>
  <source media="(max-width: 680px)" srcset="docs/rewind-drive-mobile.svg">
  <img src="docs/rewind-drive.svg" alt="Drive in free roam, hold both shoulders, then release to drive again.">
</picture>

## Controls

| Device | Public 5.2 Preview | New 5.3 Preview |
| --- | --- | --- |
| Xbox | LB + RB | LB + RB |
| Native DualSense | No dedicated reader | L1 + R1 together |
| Keyboard | Page Down | Backtick (&#96;) |

Press the shoulders together within a quarter second and hold. To browse the item wheel, hold L1 first. At **Start of rewind** the plug-in waits for release. Available time depends on recent play, up to 15 seconds.

## What passed

- The native PS5 test completed one 15-second hold and three short ones. The wheel stayed closed on the pair and L1 alone still opened it.
- With Vice Air, YouTube Music confirmed all four same-track seeks in 141–359 ms. A track change or too little song history can skip the seek.
- Both projects were tested together on Vodka Continued 1.1.4 in Legacy mode with VISE 1.2.1. The Rewind ZIP works separately and leaves your radio files alone.

## What we’re fixing

We keep recreated cars out of view until we check their position, then check the driver’s seat again when you release the buttons. Some cars can still stop, bounce or go missing. In one full hold, 14 original vehicles in the 120 m check were absent at release. That number includes off-screen traffic and replacements can have different IDs.

**Using Vice Air?** Pair this preview with [R5.5](https://github.com/jon2281/GTA-6-Custom-Radio-Station/blob/vice-air/NEXT.md). The older 5.2 radio add-on is for R5.4. Rewind also works on its own.

## Roadmap

- **Traffic** · Track vehicles that unload while you hold rewind. Compare slow drives and fast passes and check movement just after letting go.
- **Controls** · Repeat the long hold with Xbox and keyboard. Check DualSense reconnects, single-button use and wheel navigation.
- **Music** · Test short loops, track changes and interruptions. Keep the new song in place when history belongs to another track.

Rewind works best in free roam. Completed deaths, story flags, interrupted dialogue, relationships and criminal history cannot reliably be rolled back. Back up important saves before testing.
