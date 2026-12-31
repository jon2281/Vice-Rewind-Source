// Bones: what a ped or a vehicle looks like now, and holding it in a recorded pose whatever its animation says.
#pragma once
#include "timeline.h"

#include <string>

namespace poses {

bool install(HMODULE module);  // false: not this game build, or something else hooked it
std::shared_ptr<const Pose> read(const Entity& e);  // null: no skeleton. Script thread.
// From the next frame on E shows POSE, WEIGHT 1 fully and 0 not at all. Script thread.
void hold(const Entity& e, std::shared_ptr<const Pose> pose, float weight);
// Writes POSE directly into E's skeleton buffer right now (used for frozen vehicles whose skeletons bypass kPass).
void applyDirect(const Entity& e, const std::shared_ptr<const Pose>& pose);
void show();     // what was held since the last show() takes effect, the rest lets go
// The game's time runs at SPEED while bodies are moved at full speed: cloth gets the full time, or it would trail behind them.
void clothTime(float speed);
struct Stats { int passes, applied, remapped, otherLayout, wheeled, followed, framed, copied; };
// Script thread, before hold(): how far what E shows is from what it was held in, over the frames since the last drift().
void watch(const Entity& e);
std::string drift();
Stats stats();   // since the last call: skeletons posed, held (incl. LOD-remapped), remapped across LOD, unmatched, wheels held, rows that followed the body, frames and copies of them written for clothes

}  // namespace poses
