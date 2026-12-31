// Explosions during a rewind: they stop hurting and growing, and go on afterwards from the moment gone back to.
// Their fire and smoke are particles (particles.h).
#pragma once
#include <windows.h>

#include "types.h"

namespace explosions {

bool install(HMODULE module);  // false: not this game build, or something else hooked it
void clock(double now);
void clear();
void rewind();                 // until resume(): explosions stand still
int lit(double since, Vector3* out, int cap);  // where explosions were lit after SINCE; each is told once
int resume(double target);     // those lit after TARGET never happened, the others get their time back; how many undone
int crashesAvoided();          // how many times the 0x1FD4CFE null-deref fire-check guard prevented a crash

}  // namespace explosions
