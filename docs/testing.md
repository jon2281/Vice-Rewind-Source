# Preview 5.2 • What we tested

[Back to the guide](../README.md) · [Changes from Tenet-VI](../CHANGES.md)

## In the game

In one offline test drive with the optional R5.4 add-on, Spotify reported the requested positions after three rewinds. Reverse audio reported no missing frames and one Nina reaction played to the end. No traffic spawn failed during those three rewinds. A short run cannot establish general crash or frame-rate performance.

| Time rewound | Player confirmation |
| --- | --- |
| 4.301 s | 329 ms |
| 2.778 s | 156 ms |
| 3.535 s | 219 ms |

There were several seconds between rewinds. No conversation was active during these three checks. An earlier YouTube Music test on 5.1 included a track ending during a long hold. The new song continued without a jump to the old position.

## Offline checks

- 16 rewind tests, 14 radio tests and 19 additional simulated scenarios covered controls, scenes, player changes, nearby speakers and profile comparisons.
- A clean folder test installed and removed the packaged plug-ins and optional voice folders. The test kept the existing settings and recovered the original radio file.
- In a simulated player, starting the next rewind before the first history update at about 650 ms could skip the second seek. Waiting a second worked in that test. No duplicate seek was observed.
- Two simulated false confirmations are still possible in this build. A player can report an unchanged timestamp after ignoring a short seek. Two recordings with the same title and artist can also have different lengths. We are testing stricter checks separately.

## What we’re working on

1. Preserve confirmed song history across quicker repeat presses and check the player timestamp and song length before confirming.
2. Test a short rewind during a nearby conversation. The same speaker returning cannot prove the same spoken line resumed.
3. Compare fast-driving frame times and missing drivers in dense traffic. Keep death, respawn and checkpoint transitions isolated.

## Help test

In free roam, play one track for 20 seconds. Hold **LB + RB** or **Page Down** for three seconds. Release, then rewind one second as soon as the music returns. Repeat with a one-second gap. Did the song move back both times?

[Report the result](https://github.com/jon2281/Vice-Rewind/issues/new) with your build number, player, time between presses and what you heard. Leave out personal paths, listening history, saves and unedited logs.
