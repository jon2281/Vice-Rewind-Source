# Vice Rewind Preview 5.2

**28 December 2026** • Modified by jon2281 from [Wilnox23’s Tenet-VI v0.8.7](https://github.com/Wilnox23/Tenet-VI/tree/v0.8.7).

## Changes from upstream

- Added a timing signal for Vice Air, a hold at the oldest recorded frame and a release prompt. A protected scene signalled by the matching radio build cancels rewind and starts fresh history afterward.
- Bounded traffic recovery work and added a retry for missing cars and drivers. Reduced distant updates during sustained heavy frames and disabled the broad debris scan.
- Added nearby speech checks and preserved speaking and listening tasks during cleanup. Context matches are diagnostic hints. Scripted lines can still go missing or resume at a different point.
- Added a manual warning after a large nonfatal injury. The optional faster hold requires the warning and a confirmed free-roam state. Queued vehicle movement and reaction corrections clear when a timeline ends.
- Added a Criminal Profile comparison, disabled profile writes by default and tightened checks on relationship readback.
- Added simulator and regression checks. The build now accepts VISE status headers for the free-roam check.

The modified areas include the plug-in loop, audio, effects, traffic, world state, statistics, speech and recovery helpers, CMake build and tests. [BUILD.md](BUILD.md) describes the matching build inputs.

## Limits

Rewind cannot undo a completed player death or restore the state of every script, checkpoint, broken object or bystander. Under load, cars or drivers can disappear and performance can dip. Other animation hooks can interfere with pose restoration. Save before testing. Avoid story decisions, multiplayer and protected sequences. Rewind controls are intended for offline Story Mode.

Music synchronization, the pause-menu switch and the protected-scene signal require a compatible Vice Air build. A track change can prevent a seek. A second rewind that starts before the previous song position has been confirmed and its history restored may skip the second music jump.
