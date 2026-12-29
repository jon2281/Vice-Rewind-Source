# Vice Air R5.4 • Vice Rewind Preview 5.2 bridge

This folder contains the **29 changed or added radio source files** relative to [Vice Air R5.4](https://github.com/jon2281/Vice-Air-Radio/tree/r5.4/src). Players can use the [single preview ZIP](../README.md#install). The optional add-on is in folder 2. The ZIP includes the complete modified radio code, so you can also build from its Source folder.

## Build from the R5.4 base

Use PowerShell from this folder. Install Visual Studio 2022 with x64 C++ tools and the Windows SDK, Git, CMake 3.24+, Rust and Cargo for x86_64-pc-windows-msvc. The VISE SDK must include vise/game_ui.hpp. The tested SDK is VISE-Offline-Luau-0.1.0-windows-x64.

1. Start with a clean checkout of [Custom Radio v2.0.0](https://github.com/kunaiss/GTA-6-Custom-Radio-Station/tree/18b6a8bb56175f7543440a0975bce0203790d281). The original checkout supplies the station logo.
2. Apply the unmodified public R5.4 patch **once**. If you already have a clean R5.4 source tree in Radio, skip the first four commands.
3. Copy the contents of overlay over Radio. Keep the adjacent tenet/src/vice_air.h in place for the round-trip test.
4. Replace <VISE SDK> with the SDK root containing lib/cmake/VISE and build in a new directory.

    git -c core.autocrlf=false clone https://github.com/kunaiss/GTA-6-Custom-Radio-Station.git Radio
    git -C Radio checkout --detach 18b6a8bb56175f7543440a0975bce0203790d281
    git -C Radio apply --check ../base/Custom-Radio-v2.0.0-to-Vice-Air-R5.4.patch.txt
    git -C Radio apply ../base/Custom-Radio-v2.0.0-to-Vice-Air-R5.4.patch.txt
    Copy-Item -Path .\overlay\* -Destination .\Radio -Recurse -Force
    cmake -S Radio -B build -G "Visual Studio 17 2022" -A x64 "-DCMAKE_PREFIX_PATH=<VISE SDK>"
    cmake --build build --config Release --target vice_checks
    ctest --test-dir build -C Release --output-on-failure

The output is **build/modules/Release/gta6-custom-radio.asi**. The bridge keeps the R5.4 plugin identity. It adds scene protection, a Rewind Settings entry on supported VISE builds, music timeline checks and optional reactions. The ordinary radio and this bridge use the same filename. Load only one.

## Verification and credits

The modified ASI has SHA-256 **cbcd6524fd5cfea083eda41285771f6f5e5483addb9a0e3b9957518f8742e15e**. The [base build notes](base/R5.4-BUILD.txt) describe the unmodified radio, including the original ASI hash, credits and licenses. There are 14 offline checks with the bridge. See the [live and simulated test results](../docs/testing.md).

Modified by jon2281 and contributors on 28 December 2026. Based on GTA6-FM by mastersword64, Custom Radio by kunaiss and contributors and the [Tenet-VI](https://github.com/Wilnox23/Tenet-VI/tree/v0.8.7) adaptation of Wilnox23's original project. Radio code is GPL-3.0-or-later. The test publisher is GPL-3.0. Preserve all license and attribution files with redistributed copies.
