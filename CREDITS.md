# Vice Rewind credits

[Wilnox23](https://github.com/Wilnox23) created [Tenet-VI](https://github.com/Wilnox23/Tenet-VI/tree/v0.8.7). Its rewind engine, entity tracking, poses, sound reversal, visual effects and simulator form the foundation of Vice Rewind. The [source fork](https://github.com/jon2281/Vice-Rewind-Source) preserves the original commit history.

[jon2281](https://github.com/jon2281) modified v0.8.7 for Vice Rewind 5.3 on December 30, 2026. The changes include traffic recovery, dialogue safeguards, native DualSense input and the Vice Air timing signal. See [changes](CHANGES.md), [build instructions](BUILD.md) and [GPL v3](LICENSE).

## Rewind dependencies

| Component | Attribution | License |
| --- | --- | --- |
| [ViceHook](https://github.com/0x000NULL/vicehook) | Ethan Aldrich, SDK and simulator | [MIT](SDK/LICENSE-vicehook) |
| [GTA VI NativeDB](https://github.com/modpapi/scripthook-vi) | ScriptHook VI, adapted into C++ wrappers using the handlers’ 64-bit IDs in [natives.h](SDK/inc/natives.h) | [CC BY 4.0](SDK/LICENSE-nativedb) |
| [Kerosene](https://github.com/ACDevkit/Kerosene) | ACDevkit and contributors. Gamen0ut researched police records. nvianin and arcalone researched clothing. | [MIT](licenses/Kerosene-MIT.txt) |
| [VISE](https://github.com/letilav0/VISE) | letilav0, SDK headers for game status | [MIT](licenses/VISE-MIT.txt) |

Thanks also to the VISE Menu contributors for documenting character temperament.

## Input and optional radio support

The native Sony input reader uses the report layouts described by [kunaiss and the GTA6 Custom Radio contributors](https://github.com/kunaiss/GTA-6-Custom-Radio-Station/blob/v2.0.0/src/ds_pad.cpp). Thanks to the upstream authors for their PlayStation support. Vice Rewind uses a separate read-only implementation for the two shoulders.

[Vice Air Radio](https://github.com/jon2281/GTA-6-Custom-Radio-Station) is a separate companion, built on [GTA6-FM](https://github.com/mastersword64/GTA6-FM) by mastersword64 and [GTA6 Custom Radio](https://github.com/kunaiss/GTA-6-Custom-Radio-Station) by kunaiss and contributors. Install it separately for music synchronization. This archive does not bundle a radio plug-in.

## Vice Rewind 5.3.1 · January 1, 2027

jon2281 adapted the shoulder reader for DualShock 4. Thanks to OkinawaGaijin for reporting the wired L1 + R1 problem. The included source and optional local tester are covered by the project’s GPL v3 license. We checked the controller report formats against the [Linux PlayStation driver](https://github.com/torvalds/linux/blob/master/drivers/hid/hid-playstation.c) and [SDL PS4 support](https://github.com/libsdl-org/SDL/blob/main/src/joystick/hidapi/SDL_hidapi_ps4.c).

## 5.3.2 update

Changes by jon2281, January 2027. Vehicle trail safeguards, a renderer fallback and the shared Windows report utility. Thanks to GTA6forever736 for the aircraft and boat report and OkinawaGaijin for controller feedback. AI tools assisted with code, documentation and diagrams. The example reports contain made-up data.
