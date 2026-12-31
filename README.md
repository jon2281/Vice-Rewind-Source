![Vice Rewind • Preview 5.2 • Take back the last 15 seconds](docs/vice-rewind.svg)

<p align="center">
  Built on <a href="https://github.com/Wilnox23/Tenet-VI/tree/v0.8.7"><strong>Tenet-VI v0.8.7</strong></a> by <a href="https://github.com/Wilnox23"><strong>Wilnox23</strong></a> · <a href="https://github.com/jon2281/Vice-Rewind-Source/commits/main/">Commit history</a><br>
  <sub>ViceHook · GTA VI NativeDB · Kerosene · VISE · <a href="CREDITS.md">All credits and licenses</a></sub>
</p>

<p align="center">Missed a turn? Rewind the drive and the game audio, then let go and try it again.</p>
<p align="center">
  <a href="https://github.com/jon2281/Vice-Rewind/releases/download/v5.2-preview/Vice-Rewind-5.2-Preview-Windows-x64.zip"><strong>Download Vice Rewind 5.2 Preview · Windows x64</strong></a>
  &nbsp; <img align="absmiddle" alt="Windows ZIP downloads" src="https://raw.githubusercontent.com/jon2281/Vice-Rewind/download-counts/windows.svg">
</p>
<p align="center"><a href="#install">Install</a> · <a href="#music-and-dj-nina">Music and DJ Nina</a> · <a href="NEXT.md">5.3 Preview</a> · <a href="NEXT.md#roadmap">Roadmap</a> · <a href="https://github.com/jon2281/Vice-Rewind/releases/tag/v5.2-preview">Release notes and checksum</a></p>

[**Try 5.3 Preview**](https://github.com/jon2281/Vice-Rewind/releases/tag/v5.3-preview) · Native PS5 input, backtick on keyboard and updated music recovery. [Setup and known issues](https://github.com/jon2281/Vice-Rewind-Source/blob/main/NEXT.md)

**Offline Story Mode only.** Use one rewind plug-in at a time. Vice Rewind replaces Tenet-VI in this profile.

![Hold LB and RB together or hold Page Down. Wait at the oldest point. Release to resume.](docs/controls.svg)

## Install

Tested with **Vodka Continued 1.1.2** and VISE on Windows x64. You need a working, compatible setup with the [ViceHook](https://github.com/0x000NULL/vicehook/releases) APIs. Upstream targets game build 1.0.2.1 and ViceHook 0.31.0 or newer. The game and loader are separate.

**Using the radio add-on?** The 5.2 package uses VISE 1.1.0 for separate pause menu entries. See [newer VISE support](NEXT.md).

Back up your saves, close the game and launcher, then extract the ZIP. Use a separate profile for this preview.

| What you want | What to copy |
| --- | --- |
| **Rewind in free roam** | From **1 - Rewind**, copy `plugins/Rewind.asi` into the launcher’s `plugins` folder. Move any existing copy of Tenet-VI or Rewind outside the loader folders first. |
| **Also use Vice Air R5.4** | Do step 1, then back up your existing `gta6-custom-radio.asi` outside the launcher. Replace it with the one from **2 - Vice Air R5.4 (optional)**. Keep your radio data folder. |

Enable the plug-ins in your active profile. **For your first drive**, let the game record 20 seconds in free roam. Hold **LB + RB** together or hold **Page Down**. Release when you’re ready to drive again. At **Start of rewind**, the timer waits for you to release.

## Music and DJ Nina

<details>
<summary><strong>Set up music sync, Nina’s reactions and Rewind Settings</strong></summary>

Already use [Vice Air Radio R5.4](https://github.com/jon2281/GTA-6-Custom-Radio-Station)? The optional add-on connects rewind to the radio. It also supplies **Pause → Rewind Settings**, the playable mission switch and a signal that clears rewind history during detected protected scenes. Without it, stick to free roam.

- **Same song.** With Vice Air playing through game audio, the add-on asks a supported player to return to the earlier point in that song. If the song changes during rewind, the new one keeps playing. Give the music a full second to return before rewinding again.
- **Nina’s reactions.** Install DJ Nina through Vice Air R5.4 Setup first. Copy the three folders in **Optional DJ Nina** into `plugins/gta6-custom-radio/dj-r4`. Back up matching folders first. The pack adds 68 recordings, including 12 rewind reactions. With Nina enabled, a line can play after a confirmed jump when there’s room for a break. No AI generator needs to run.
- **Quick hold.** An optional setting changes the controller hold from 0.3 to 0.1 seconds during a low-health warning in confirmed free roam. See the example in folder 1. Keep Criminal Profile comparison read-only.

</details>

## What to expect

This preview covers up to 15 seconds of recent gameplay. It cannot reverse a completed death, restore a checkpoint or replay every NPC line. Some background activity can continue. Traffic and damaged objects may return imperfectly.

Three Spotify rewinds reached their requested positions during 5.2 testing. A rapid second rewind can miss the music jump. A stale media timestamp or two tracks sharing a title and artist can also give a misleading confirmation. [Test results and next steps](docs/testing.md)

**To remove**, close the game. Remove the plug-in and any optional voice folders you added, then restore your backed-up files. The R5.4 installer can replace the optional radio add-on during an update.

[Changes from Tenet-VI](CHANGES.md) · [Build and test](BUILD.md) · [Radio add-on source](bridge/README.md) · [Credits](CREDITS.md) · [GPL v3](LICENSE) · [Report an issue](https://github.com/jon2281/Vice-Rewind/issues/new)

## 5.3 Preview

[See the traffic changes and music recovery checks](NEXT.md) · [Roadmap](NEXT.md#roadmap)

Hold **Page Down** with 5.2. The [5.3 Preview](https://github.com/jon2281/Vice-Rewind/releases/tag/v5.3-preview) uses the **backtick** key. Pair 5.3 with Vice Air R5.5 for music recovery.

<a name="working-with-this-fork"></a>


<details>
<summary><strong>Build from source and follow upstream changes</strong></summary>

This branch contains [Preview 5.2](https://github.com/jon2281/Vice-Rewind/releases/tag/v5.2-preview) and preserves Wilnox23’s Tenet-VI history. See the [build guide](BUILD.md) for Vice Rewind. The [French guide](README.fr.md) and original changelogs describe Tenet-VI.

The [5.3 release source](https://github.com/jon2281/Vice-Rewind-Source/tree/preview/rewind-5.3) matches the new prerelease. The [5.3.7 source preview](https://github.com/jon2281/Vice-Rewind-Source/tree/preview/rewind-5.3.7) is an earlier development snapshot. We also [offered the rewind limit prompt to Tenet-VI](https://github.com/Wilnox23/Tenet-VI/pull/2). For the Windows package, use the 5.2 Preview download above.

</details>

---

**More by jon2281** · [Vice Air Radio](https://github.com/jon2281/GTA-6-Custom-Radio-Station) for music and the phone player · [Vodka Presence](https://github.com/jon2281/Vodka-Presence) for spoiler-free Discord activity
