# Build Vice Rewind 5.3.2

Use Windows x64 with Visual Studio 2022, the Desktop development with C++ workload, a Windows SDK, CMake 3.21 or newer and Python 3.10 or newer for the scene smoke test. From the project root in PowerShell, run

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 "-DVISE_STATUS_INCLUDE=$PWD/vendor/vise/include"
cmake --build build --config Release --parallel 4
ctest --test-dir build -C Release --output-on-failure
```

The plug-in is `build/Release/Rewind.asi`. Install this file alongside `ViceReport.exe` from the shared reporter project. Keep the simulator's stand-in ViceHook DLL and the separate RewindLab test tool in the build directory.

## Build inputs

- `SDK/` supplies the ViceHook headers, required link-time import library and offline simulator from Tenet-VI v0.8.7.
- `vendor/vise/include/` supplies the two headers used by this build from the VISE 1.2.2 SDK. The build flag above enables free-roam detection. Without it, the build falls back to the regular controller hold and skips Criminal Profile comparisons unless an equivalent VISE include folder is configured through the environment.
- The VISE host supplies mission status at runtime. If that API is unavailable, the controls use the regular hold. The toggle in the pause menu and the protected-scene signal come from the matching Vice Air integration.

The 25 offline checks include simulator cases. They cannot reproduce frame times, speech continuity or real media-player timing. Keep gameplay testing in a separate offline Story Mode profile and back up saves before testing.


See [credits](CREDITS.md).

## Standalone Sony input check

The optional tester runs outside the game. Build it from this source folder after configuring CMake.

~~~powershell
cmake --build build --config Release --target sony_check
.\build\Release\sony_check.exe --self-test
~~~

- With a DualShock 4 visible in Windows, run `.\build\Release\sony_check.exe --ds4`. This mode ignores DualSense input. A virtual DS4 will also count, so record which one you used.
- With a DualSense, run `.\build\Release\sony_check.exe --ps5-as-ps4`. The tester translates the two shoulder buttons into both wired PS4 report formats locally. No virtual controller is installed. This checks conversion and hold logic only.
- Release both buttons. Press and release L1 by itself, then hold L1 and R1 together twice for half a second each. Release both between holds. The check times out after two minutes.
- The tester never opens the game, changes input mappings, writes to a controller, or records device IDs. Confirm the actual controls separately in the game.


## Shared reporter

See [ViceReport](Source/ViceReport/README.md) for its separate build and offline tests. It only needs to run when you want to report an issue.
