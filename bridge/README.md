# Vice Air 5.3.8 · optional radio source

This preview contains 89 updated or additional source and test files relative to Vice Air R5.4. The [standalone source branch](https://github.com/jon2281/GTA-6-Custom-Radio-Station/tree/preview/vice-air-5.3.8) already includes the changes. Choose that checkout or the overlay method below.

## Build from the R5.4 base

Use PowerShell from this folder. Install Visual Studio 2022 with x64 C++ tools and the Windows SDK, Git, CMake 3.24+, Rust and Cargo for x86_64-pc-windows-msvc. The VISE SDK must include vise/game_ui.hpp. The tested SDK is VISE-Offline-Luau-0.1.0-windows-x64.

1. Start with a clean checkout of [Custom Radio v2.0.0](https://github.com/kunaiss/GTA-6-Custom-Radio-Station/tree/18b6a8bb56175f7543440a0975bce0203790d281). The original checkout supplies the station logo.
2. Apply the unmodified public R5.4 patch **once**. If you already have a clean R5.4 source tree in Radio, skip the first four commands. Run the commands from this bridge directory.
3. Copy the contents of overlay over Radio. Keep the adjacent tenet/src/vice_air.h in place for the round-trip test.
4. Replace the VISE SDK placeholder with the SDK root containing lib/cmake/VISE and build in a new directory.

~~~powershell
git -c core.autocrlf=false clone https://github.com/kunaiss/GTA-6-Custom-Radio-Station.git Radio
git -C Radio checkout --detach 18b6a8bb56175f7543440a0975bce0203790d281
git -C Radio apply --check ../base/Custom-Radio-v2.0.0-to-Vice-Air-R5.4.patch.txt
git -C Radio apply ../base/Custom-Radio-v2.0.0-to-Vice-Air-R5.4.patch.txt
Copy-Item -Path .\overlay\* -Destination .\Radio -Recurse -Force
cmake -S Radio -B build -G "Visual Studio 17 2022" -A x64 "-DCMAKE_PREFIX_PATH=<VISE SDK>"
cmake --build build --config Release --target vice_checks --parallel 3
ctest --test-dir build -C Release --output-on-failure
~~~

The output is **build/modules/Release/gta6-custom-radio.asi**. The bridge keeps the R5.4 plugin identity. It adds scene protection, a Rewind Settings entry on supported VISE builds, music timeline checks and optional reactions. The ordinary radio and this bridge use the same filename. Load only one.

## Checks and attribution

The integrated radio passed 24 offline tests. The release ZIP contains an earlier build. See the [preview status](../README.md) and [library licenses](../CREDITS.md). The [R5.4 notes](base/R5.4-BUILD.txt) describe the underlying release.

Modified by jon2281 and contributors on December 29, 2026. Based on GTA6-FM by mastersword64, Custom Radio by kunaiss and contributors and Tenet-VI by Wilnox23. Radio code is GPL-3.0-or-later. Preserve the original source and notices.
