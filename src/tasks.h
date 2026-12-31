// What a ped is doing, as the game keeps it: a copy of the real task (its scenario, its road, whom it chases), to be given
// back later. The game replaces and deletes the original, so a copy is all that lasts.
#pragma once
#include <cstdint>
#include <memory>

#include "types.h"

namespace tasks {

struct Doing {
    uintptr_t root = 0;  // the task at the top, only to tell whether it is still the same one
    uint32_t serial = 0;
    uint16_t type = 0;
    int8_t slot = -1;    // 0-2 a reaction to something, 3 given by a script, 5 what it always does; -1: nothing read
    uint32_t chain = 0;  // the tasks below it, in one number
    std::shared_ptr<void> copy;  // null when there was no room for one
};

// What a vehicle's own AI is doing (CVehicleIntelligence): T0 is its driving mission (cruise, stop, chase...),
// T3 is its temporary override (crash brake, post-impact stop, cut-off swerve).
struct VehicleDoing {
    Doing primary;
    uint16_t tempType = 0;
    uint32_t tempSerial = 0;
};

// What E is doing now. The copy is taken over from BEFORE while the task is the same. Script thread, as everything here.
Doing read(const Entity& e, const Doing* before, bool wantCopy);
bool same(const Doing& a, const Doing& b);

// E goes on with THEN, in a new copy. False when that can't be done.
bool give(const Entity& e, const Doing& then);

// Same for a vehicle's own AI trees (T0 primary mission + T3 temp action / crash brake / swerve).
VehicleDoing readVehicle(const Entity& e, const VehicleDoing* before, bool wantCopy);
// Clears any unwanted T3 override (crash/brake/swerve) and restores or refreshes T0. True if anything was changed.
bool restoreVehicle(const Entity& e, const VehicleDoing& then, bool forceFresh);

int held();  // copies alive now
void abandon();  // the game is gone or going: leave its memory alone

}  // namespace tasks
