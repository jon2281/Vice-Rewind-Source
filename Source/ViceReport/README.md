# ViceReport 1.0 · Windows x64

Run `python build.py` from a fresh copy of this directory on Windows with Python 3.9+ and .NET Framework 4.8. It builds the app, runs offline tests with synthetic data and writes the sample screens under `out`. It never submits an issue. Keep the test executable out of the game.

**Rewind** can run independently. To use the desktop reporter, put `out/ViceReport.exe` in the active `plugins` folder alongside `Rewind.asi`.

**Vice Air** checks the exact executable size and SHA-256 before launching it. The committed `support_hash.hpp` identifies the binary in both official ZIPs. If you build your own executable, replace the radio’s `src/support_hash.hpp` with `out/support_hash.hpp` before compiling the radio. Install the matching pair together. A rebuild can produce a different digest. Recreate the installer inventory only after reviewing every changed file.

**Data flow.** The plug-ins expose at most 512 fixed events per mod in volatile local memory. A report takes a snapshot of up to 60 seconds when opened. The reader checks the process ID, type, buffer size, event bounds and time range. It ignores unknown codes. It can also create a written report when no mod is running. Only a player action opens the desktop app. Saving and copying require no network access. The player can separately choose a public GitHub draft or confirm a direct public post with their own GitHub CLI. There are no bundled credentials.

Source by jon2281. GPL-3.0-or-later. See the copy of the license included with the project.
