# Vice Rewind credits

This branch includes additional preview changes by jon2281, December 29, 2026. [Preview details](README.md)

[Wilnox23](https://github.com/Wilnox23) created [Tenet-VI](https://github.com/Wilnox23/Tenet-VI/tree/v0.8.7). Its rewind engine, entity tracking, poses, sound reversal, visual effects and simulator form the foundation of Vice Rewind. The [source fork](https://github.com/jon2281/Vice-Rewind-Source) preserves the original commit history.

[jon2281](https://github.com/jon2281) modified v0.8.7 for Vice Rewind Preview 5.2 on December 28, 2026. The changes include traffic recovery, dialogue safeguards, controls and the Vice Air timing signal. See [changes](CHANGES.md), [build instructions](BUILD.md) and [GPL v3](LICENSE).

## Rewind dependencies

| Component | Attribution | License |
| --- | --- | --- |
| [ViceHook](https://github.com/0x000NULL/vicehook) | Ethan Aldrich, SDK and simulator | [MIT](SDK/LICENSE-vicehook) |
| [GTA VI NativeDB](https://github.com/modpapi/scripthook-vi) | ScriptHook VI, adapted into C++ wrappers using the handlers’ 64-bit IDs in [natives.h](SDK/inc/natives.h) | [CC BY 4.0](SDK/LICENSE-nativedb) |
| [Kerosene](https://github.com/ACDevkit/Kerosene) | ACDevkit and contributors. Gamen0ut researched police records. nvianin and arcalone researched clothing. | [MIT](licenses/Kerosene-MIT.txt) |
| [VISE](https://github.com/letilav0/VISE) | letilav0, SDK headers for game status | [MIT](licenses/VISE-MIT.txt) |

Thanks also to the VISE Menu contributors for documenting character temperament.

## Optional Vice Air bridge

[mastersword64](https://github.com/mastersword64/GTA6-FM) created GTA6-FM. [kunaiss and the Custom Radio contributors](https://github.com/kunaiss/GTA-6-Custom-Radio-Station/tree/v2.0.0) built the PC port and the radio code Vice Air builds on. The released Vice Air R5.4 changes by [jon2281](https://github.com/jon2281) are dated December 27, 2026.

Thank you to gcardoso93 for radio metadata and playback fixes, Switchbladd for the native settings and controls, JaredWogan for threaded audio support, and Mbappinho for media session handling. See the [original acknowledgments](https://github.com/kunaiss/GTA-6-Custom-Radio-Station/blob/v2.0.0/README.md#credits) and [contributors](https://github.com/kunaiss/GTA-6-Custom-Radio-Station/graphs/contributors). The phone draws inspiration from [FruityMusic by hadobedo](https://github.com/hadobedo/FruityMusic). Thanks to vise-trailer and Palmshift for the handset approach and [MathGus](https://github.com/kunaiss/GTA-6-Custom-Radio-Station/pull/80) for the Linux host concept.

| Component | Author and use | License |
| --- | --- | --- |
| [VISE](https://github.com/letilav0/VISE) | letilav0, game interface and SDK | [MIT](bridge/LICENSE-VISE.txt) |
| [ViceHook](https://github.com/0x000NULL/vicehook) | Ethan Aldrich, SDK and radio interface helpers | [MIT](bridge/LICENSE-ViceHook.txt) |
| [phone-kit](https://github.com/dazacode/phone-kit) | dazacode, adapted handset and input handling | [MIT](licenses/phone-kit-MIT.txt) |
| [MinHook](https://github.com/TsudaKageyu/minhook) and HDE | Tsuda Kageyu and Vyacheslav Patkov | [BSD notices](bridge/LICENSE-MinHook.txt) |
| [dr_mp3, dr_flac, dr_wav](https://github.com/mackron/dr_libs) and [stb_vorbis](https://github.com/nothings/stb) | David Reid and Sean Barrett, audio decoding. The MP3 code also includes [minimp3](https://github.com/lieff/minimp3). | [Decoder notices](licenses/Audio-decoders.txt) |
| [windows-sys and windows-link](https://github.com/microsoft/windows-rs) | Microsoft, Windows bindings for the radio’s Rust interface | [MIT](bridge/LICENSE-Windows-RS.txt) |
| Radio native UI | Custom Radio contributors, menu rendering | [GPL](bridge/LICENSE-NativeUI.txt) |

See the [bridge source](bridge/README.md), its [GPL terms](bridge/LICENSE) and the [radio credits](https://github.com/jon2281/Vice-Air-Radio/blob/main/CREDITS.md). The standalone rewind plug-in works without the radio.

Nina is an original fictional AI presenter. The finished recordings were created with Sound and local Qwen3-TTS. The software licenses cover code. Separate terms apply to recordings, games and streaming services. No endorsement by Rockstar Games, Take-Two Interactive or the upstream authors is implied.
