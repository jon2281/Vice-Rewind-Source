// The peds and vehicles around a place, traffic included, straight from the game's pools.
#pragma once
#include <vector>
#include "timeline.h"
#include "types.h"

namespace world {

struct Near { Entity e; float distSq; };

// Up to CAP into OUT (with squared distance from HERE), how many into the result; -1 when this game build isn't known.
// Traffic has no script handle, so the closest handle-less vehicles are given one, a few at a call, while the game's handle
// pool has room. Script thread.
int around(int kind, const Vector3& here, float radius, Near* out, int cap);

// The loose objects within RADIUS that moved, rotated, broke or spawned as fragments since the last call.
// Only these get a handle. Call it every frame so fast impacts keep their upright pre-impact pose.
// BORN: when it came into the world (CLOCK of that call), -1 when it was already on the map.
// MOUNT: what it was fixed on at the last call, a vehicle or another object, when it has just come off.
// BROKEN: how many broken parts/flags it had at the last call (0 when intact before the hit).
// ISFRAGMENT: true when the engine marked it as a broken-off fragment piece (CObject+0x101 & 0x40).
// OWNER / OWNERREF: exact parent entity (CObject/CVehicle handle, and packed pool ref for static CBuildings too).
struct Moved {
    Entity e;
    Vector3 before;
    Vector3 beforeRot;
    double born;
    Mount mount;
    uint16_t broken;
    int16_t groups;  // groups of parts at the last call, -1 unknown
    bool isFragment;
    Entity owner;
    uint32_t ownerRef;
};
int screenEffects(uint32_t* out, int cap);  // the hashes of the effects on the screen now (flashes, blurs, tints)
int movedObjects(const Vector3& here, float radius, double clock, Moved* out, int cap);

// Exact broken count (broken flag + missing fragCacheEntry groups) for a tracked object; -1 when build isn't known.
int objectBrokenCount(const Entity& e);
int16_t objectGroups(const Entity& e);
// Shows again a thing the game hid because it broke (SET_ENTITY_VISIBLE only undoes a script's hiding).
void showBroken(const Entity& e);
// Resets a fragment object's skeleton bones back to its intact rest pose (call right after FIX_OBJECT_FRAGMENT).
void resetObjectSkeleton(const Entity& e);
// Repairs a static non-pool entity (e.g., CBuilding sign/railing) by its packed pool ref (CObjectECS_C0A+0x27C).
bool fixEntityByRef(uint32_t packedRef);

// Active projectiles (grenades, molotovs, sticky bombs, rockets) within RADIUS. Script thread.
int projectiles(const Vector3& here, float radius, Entity* out, int cap);

// Installs the bullet-destruction and detached-fragment hooks.
bool install(HMODULE module);

// Active and recently destroyed bullet flight segments from CBulletManager (start -> end in world space). Script thread.
struct BulletSeg { uintptr_t key; Vector3 start, end; };
int bullets(const Vector3& here, float radius, BulletSeg* out, int cap);

// The speed of a train (each carriage has its own), metres a second along its track; null for anything else.
float* railSpeed(const Entity& e);
// The game shows a grey, dotted stand-in for a car it has just made, and swaps it for the car over a second of its own clock, ten
// times longer in a rewind. ON: swapped at once.
void swapStandInsAtOnce(bool on);

// Is its engine on? FALSE for anything without one.
bool engineOn(const Entity& e);
// Its headlights. KEEP: the game's own day-and-night rule leaves them alone until this is called again without.
bool lightsOn(const Entity& e);
// False for a car just made: the game gives it its lights a moment later, and never does once its parts have changed.
bool hasLights(const Entity& e);
// The parts a car wears, its body first.
std::vector<uint32_t> partsOf(const Entity& car);
// Gives a car just made these parts, but for the body: the one of a taxi or a police car is not drawn on a car made plain, only its
// wheels would show. Waits a few frames: on a script fiber only, and the car may be gone after.
void dress(const Entity& made, const std::vector<uint32_t>& parts);
void setLights(const Entity& e, bool on, bool keep);
// Petrol left in all its tanks together, -1 without any.
float fuel(const Entity& e);
// The game refuses to start an engine it holds for dead (it only looks again later), without petrol, or on a vehicle with a
// reason not to drive: undoes all three. The reasons it lifted, a bit each (2: engine dead, 4: no petrol...).
uint32_t mendEngine(const Entity& e, float fuel);
// Whether SET_VEHICLE_UNDRIVEABLE may be called: it crashes on a vehicle that has no such component.
bool hasDriveable(const Entity& e);

// Reads/writes wheel spin angle, steering angle, suspension compression and angular speed on cars, bikes and bicycles.
int readWheels(const Entity& e, WheelState* out, int cap);
void writeWheels(const Entity& e, const WheelState* in, int count, bool writeSpeed);

// Live usage of the game's script-handle pool (false when unknown on this build).
bool handlePool(int* used, int* capacity);

int handlesMade();
void uninstall();
void clearHistory();
void rememberMarks(double clock);  // on the ground, as a rewind starts
int undoMarks(double cursor);      // takes away those that came after; how many
void watchBurns(double clock);     // what fire blackens (kept apart from the marks): every frame that is recorded
// Takes away the burns that came after CURSOR, all or only those within RADIUS of one of AROUND; how many.
int undoBurns(double cursor, const std::vector<Vector3>* around = nullptr, float radius = 0);
int badSounds();  // sounds that came from no direction, same
int badCloth();  // points of cloth that were not numbers, kept from the game since the last call

}  // namespace world
