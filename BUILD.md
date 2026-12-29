# Build Vice Rewind Preview 5.2

Use Windows x64 with Visual Studio 2022, the Desktop development with C++ workload, a Windows SDK, CMake 3.21 or newer and Python 3.10 or newer for the scene smoke test. From the project root in PowerShell, run

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 "-DVISE_STATUS_INCLUDE=$PWD/vendor/vise/include"
cmake --build build --config Release --parallel 4
ctest --test-dir build -C Release --output-on-failure
```

The plug-in is `build/Release/Rewind.asi`. Only this file belongs in the game's plug-in directory. Keep the simulator's stand-in ViceHook DLL and the separate RewindLab test tool in the build directory.

## Build inputs

- `SDK/` supplies the ViceHook headers, required link-time import library and offline simulator from Tenet-VI v0.8.7.
- `vendor/vise/include/` supplies the two headers used by the preview build from the VISE Offline Luau 0.1.0 SDK. The build flag above enables free-roam detection. Without it, the build falls back to the regular controller hold and skips Criminal Profile comparisons unless an equivalent VISE include folder is configured through the environment.
- The VISE host supplies mission status at runtime. If that API is unavailable, the controls use the regular hold. The toggle in the pause menu and the protected-scene signal come from the matching Vice Air integration.

The 16 offline checks include simulator cases. They cannot reproduce frame times, speech continuity or real media-player timing. Keep gameplay testing in a separate offline Story Mode profile and back up saves before testing.

See [changes and limitations](CHANGES.md) and [credits](CREDITS.md).
