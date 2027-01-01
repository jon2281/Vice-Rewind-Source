# Vice Rewind 5.3.1 · DualShock 4 support

**Rewind up to 15 seconds of offline Story Mode.** Vice Rewind now reads L1 + R1 on both standard DualShock 4 revisions. Thanks to OkinawaGaijin for reporting the problem in 5.3. It reads the PS4 shoulder buttons separately from the triggers. A second controller cannot supply half of a press. Built on [Tenet-VI by Wilnox23](https://github.com/Wilnox23/Tenet-VI).

## Start here

Back up your saves, close the game and launcher, then use a separate offline profile with ViceHook 0.31.0 or newer. Move any old Rewind or Tenet-VI plug-in outside the active folders. Copy **plugins/Rewind.asi** into your launcher’s **plugins** folder. Enable it in the profile if needed. Use one rewind plug-in at a time.

| Device | Hold to rewind |
| --- | --- |
| PlayStation 4 DualShock 4 | L1 + R1 together |
| PlayStation 5 DualSense | L1 + R1 together |
| Xbox | LB + RB |
| Keyboard | Backtick (&#96;) |

Drive for 25 seconds. Release both buttons first, then press them within a quarter second of each other and hold for about a second. At **Start of rewind**, release when you’re ready. Press both shoulders together to rewind. L1 alone still opens the item wheel.

## Controller checks

We reproduced the missing input in 5.3. The fix passed checks for both wired DualShock 4 report formats. A USB DualSense presented to Windows as a **virtual DualShock 4 v2** started and stopped two rewinds in the ViceHook simulator. The test excluded native PS5 input. L1 alone left rewind idle.

The release build passed 24 project tests and 37 controller scenarios, including Bluetooth report samples, disconnects, buttons held at reconnect, the phone and pause menu. **A physical DualShock 4 in Tequila still needs confirmation.**

## Previous 5.3 gameplay checks

One full 15-second rewind and three short holds worked on native DualSense. The player confirmed the item wheel stayed closed and L1 alone still worked. YouTube Music confirmed all four seeks on the same tracks.

## What we’re fixing

Traffic can still stop, disappear or jump, especially on long holds. We’re checking when vehicles unload and whether drivers keep moving after release. Dialogue, completed deaths, story events and criminal history cannot reliably be reversed.

## What we’ll test next

Compare the same busy road at low and high speed, check the first seconds after release, and repeat with Xbox, keyboard and native DualSense. We’ll also check track changes and short music history.

**Optional radio** · Use [Vice Air Radio R5.5](https://github.com/jon2281/GTA-6-Custom-Radio-Station) for Rewind Settings, supported music sync and Nina’s reactions. This ZIP contains one Rewind plug-in. Skip the older 5.2 radio add-on when using R5.5.

[Source fork and credits](https://github.com/jon2281/Vice-Rewind-Source) · [Original project](https://github.com/Wilnox23/Tenet-VI)
