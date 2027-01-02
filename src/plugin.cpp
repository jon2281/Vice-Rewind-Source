// Rewind: hold L1 + R1, LB + RB (or Backtick) and the last 15 seconds run backwards. Offline story mode, ViceHook 0.31.0 or newer.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <string>

#include "audio.h"
#include "effect.h"
#include "explosions.h"
#include "natives.h"
#include "vehicle_trail.h"
#include "support_ring.hpp"
#include "particles.h"
#include "poses.h"
#include "stats.h"
#include "police.h"
#include "clothes.h"
#include "tasks.h"
#include "timeline.h"
#include "traffic_queue.h"
#include "traffic_restore.h"
#include "traffic_motion.h"
#include "traffic_request.h"
#include "ped_return.h"
#include "seat_recovery.h"
#include "vice_air.h"
#include "scene_guard.h"
#include "voice_trace.h"
#include "speech_guard.h"
#include "rewind_policy.h"
#include "profile_support.h"
#include "input_hints.h"
#include "dualsense.h"
#include "world.h"

namespace {

constexpr double kSampleClose = 0.05;    // 20 Hz for everything close (<= 45 m) and moved objects
constexpr double kSampleMid = 0.12;      // ~8 Hz for medium distance (45..100 m)
constexpr double kSampleFar = 0.30;      // ~3 Hz for distant traffic/peds (100..200 m)
constexpr float kCloseRadius = 45.0f;
constexpr float kMidRadius = 100.0f;
constexpr float kThirdRadius = 130.0f;   // in a rewind: put back every third frame from there on, every other one from kPoseRadius
constexpr float kPoseRadius = 80.0f;     // bones aren't visible further than this
constexpr double kSampleRest = 0.4;      // objects that lie still: less than kGone, or they would seem to have left
constexpr double kListSeconds = 0.5;     // between two looks at who is around
constexpr double kDamageSeconds = 0.25;  // tyres, doors, windows and detachable parts, unless something just hit
constexpr double kBudgetMs = 1.0;        // of recording a frame, for those close by
constexpr double kFarBudgetMs = 1.0;     // for the distant ones at least: with 0.3, 400 of 900 went unseen for over a second in a crowd
constexpr double kRewindSpeed = 1.0;     // seconds of the past for each second the buttons are held: time times -1
constexpr double kHoldSeconds = 0.3;     // so that a short press of both does nothing
constexpr double kTogether = 0.25;       // from one shoulder button to the other, for the two to be a rewind
constexpr double kEaseSeconds = 0.25;    // from the recorded pose to the game's own afterwards
constexpr float kRadius = 200.0f;        // metres around the player
constexpr float kObjectRadius = 80.0f;   // the same for bins, signs, fences and the like
constexpr float kWorldSpeed = 0.1f;      // slows what the mod can't move back
constexpr float kRailLimit = 600.0f;     // metres a second of the game's slowed time
constexpr int kTries = 20;               // a native that doesn't do its job is not called for ever
constexpr float kSamePlace = 0.05f;
constexpr float kStillMove = 0.01f;      // skip redundant native calls when a frozen vehicle/object hasn't moved
constexpr float kStillTurn = 0.005f;
constexpr float kStanding = 0.97f;       // how high above the ground the middle of somebody on their feet is
constexpr float kKeepFallDrop = 0.35f;   // only replay a fall on release when genuinely down, not while mostly upright
constexpr double kUpSeconds = 0.5;       // brief hand-off once standing up from a recorded fall
constexpr float kCarReach = 4.0f;           // the player's car this close to a body in a replayed fall, plus kCarAhead seconds of its speed
constexpr float kCarAhead = 0.15f;
constexpr double kSlowEase = 0.8;        // when the recording ends while still down
constexpr float kFire = 15.0f;  // metres around an undone explosion where fires go out
constexpr float kScorch = 8.0f, kBlood = 2.0f;  // metres around an explosion, and around a body, cleared of marks
constexpr double kPushSeconds = 0.15;    // after letting go, cars that did not take their speed get it again
constexpr double kStartSeconds = 1.5;     // after letting go, engines that ran then and stall are started again
constexpr double kPoliceSeconds = 0.25;  // between two looks at what the police know
constexpr double kPoliceStep = 0.1, kPoliceHold = 1.5, kCalm = 1.0, kWatch = 30;
constexpr double kWipeStep = 0.2, kWipe = 3;
constexpr float kCarMoves = 2.0f;       // metres a second: on the move
constexpr Hash kDriveStyle = 0x104083;  // GTA VI's default TASK_VEHICLE_DRIVE_WANDER driving style (0x1b7e18c)
constexpr float kDoorMoved = 0.03f;
constexpr uint32_t kTint = 0;             // among the screen effects: the colours a script changed
constexpr Hash kScriptCam = 0x019286A9;     // DEFAULT_SCRIPTED_CAMERA
constexpr double kViewBlend = 0.4;       // from the player's own view to the one of then
constexpr float kStickRest = 0.24f;     // of the right stick's way: nothing before
constexpr float kLookAround = 2.8f, kLookUp = 1.7f;  // radians a second, the stick all the way
constexpr int kViewBackMs = 700;         // and back, once let go
constexpr float kRoad = 120.0f;          // a car the game took away is made again when it was this close to the player
constexpr double kEarly = 0.6;           // seconds before it is seen that it had better be there
constexpr size_t kMostReborn = 88;       // at once, with those kept from before: the game lets a script own 98, the effect has 6, makeCars can go 3 over
constexpr float kKeepBack = 700.0f;      // metres from the player where a car made again is the game's own: nearer, it takes them away, and the road ahead is empty
constexpr float kKeepLess = 180.0f;      // the same once another rewind needs the room
constexpr double kSettle = 4.0;          // seconds
constexpr double kDeaf = 0.4;            // seconds after a rewind before anybody reacts again
constexpr float kFresh = 80.0f;          // a driver this close starts their drive afresh: a swerve is inside it, and does not show
constexpr double kNotYet = 0.5;          // a car first seen this much later than now had not come yet
constexpr int kTyres = 8, kDoors = kDoorCount, kWindows = 8;
constexpr WORD kLeftShoulder = 0x0100, kRightShoulder = 0x0200, kStart = 0x0010;  // XINPUT_GAMEPAD_*

// All that is on or off on a vehicle: noted with its damage, and put back where it differs. A new one is a line here.
struct Switch { int (*read)(Entity); void (*write)(Entity, int); };
constexpr int kLights = 4;  // held during a rewind, given back to the game at its end
constexpr Switch kSwitch[kSwitches] = {
    {[](Entity e) -> int { return world::engineOn(e); }, [](Entity e, int on) { VEHICLE::SET_VEHICLE_ENGINE_ON(e, on, TRUE, FALSE); }},
    {[](Entity e) -> int { return VEHICLE::IS_VEHICLE_SIREN_ON(e) != 0; }, [](Entity e, int on) { VEHICLE::SET_VEHICLE_SIREN(e, on); }},
    {[](Entity e) -> int { return VEHICLE::IS_VEHICLE_ALARM_ACTIVATED(e) != 0; }, [](Entity e, int on) { VEHICLE::SET_VEHICLE_ALARM(e, on); }},
    {[](Entity e) -> int { return VEHICLE::GET_VEHICLE_DOOR_LOCK_STATUS(e); }, [](Entity e, int lock) { VEHICLE::SET_VEHICLE_DOORS_LOCKED(e, lock); }},
    {[](Entity e) -> int { return world::lightsOn(e); }, [](Entity e, int on) { world::setLights(e, on, true); }},
};

struct Around { Entity e; int kind; float distSq; };
struct Live {
    bool isVehicle = false, isObject = false, isProjectile = false, frozen = false, gameFrozen = false, revived = false, gone = false, hidden = false;
    int reviveTries = 0, fixTries = 0;
    seat_guard::Attempts<Entity> seating;
    ped_return::Guard pedReturn;
    bool repaired = false;  // vehicles
    unsigned stood = 0;     // peds: frames put back
    unsigned every = 1;     // put back one frame in so many: see apply
    unsigned phase = 0;     // stable when another traffic request inserts at the front
    size_t arrival = 0;     // valid only for our generated vehicles in this round
    bool verifyHeight = false;
    unsigned lastVehiclePass = 0;  // anonymous tick index for summary only
    bool lit = false;       // vehicles: headlights held as they were
    float dents = 0;        // vehicles: body health its present dents stand for
    bool reborn = false;   // vehicles: made again in place of one the game took away
    bool mounted = false;  // objects: back on what they hung on, which carries them
    bool debris = false;  // a piece of OWNER: not there before it was torn off, nor once the owner is whole again
    Entity owner;
    State damage;  // vehicles: as it is now. Nothing but this mod changes it during a rewind, so it is read once
    bool hasApplied = false;
    Vector3 lastPos, lastRot;
};
struct Active {
    Entity e;
    const Timeline::Track* track = nullptr;
    Live live;
};
struct CarLook { uint64_t model = 0, driver = 0; std::vector<uint32_t> parts; double looked = 0; };
struct Reborn {
    const Timeline::Track* track = nullptr;
    Entity was;           // the car the game took away
    double from = 0, to = 0;  // while it was close to the player
    Vehicle car{};
    Ped driver{};
    bool asked = false, askedDriver = false, wantsDriver = false, over = false;
    traffic_queue::Retry carTry, driverTry;
    traffic_restore::Stage stage;
    uint64_t driverModel = 0;
};
struct Moment {  // of the world, not of an entity
    double t;
    int hours, minutes, seconds;
    std::shared_ptr<const police::Known> police;
    std::shared_ptr<const clothes::Look> clothes;
    vice_recovery::Profile profile{};
};
struct AmmoCount { Hash type; int total; };
struct Loadout {
    double t = 0;
    Hash weapon = 0;
    Hash ammoType = 0;
    uint32_t guid[4] = {};
    bool hasGuid = false;
    int clip = -1;
    std::vector<AmmoCount> ammos;
};
struct BulletTrack {
    uintptr_t key = 0;
    double tStart = 0, tEnd = 0;
    Vector3 start, end;  // start = gun muzzle, end = impact point
    bool decalCleared = false;
};
struct GhostProj {
    Entity obj;
    const Timeline::Track* track = nullptr;
    bool visible = false;
    bool asked = false, failed = false;
};
struct BrokenRef {
    uint32_t ref = 0x1FFFFu;
    double t = 0;
    bool fixed = false;
};

HMODULE g_module;
std::atomic<bool> g_key{false};
vice_input::Press keyboardPress;
vice_input::LastDevice lastDevice;
vice_ds::Chord g_dsChord;
bool g_ps4Hold=false, g_dsConnected=false, g_dsHeld=false, g_dsLast=false, g_dsActions=false;
Timeline g_timeline;
std::deque<Moment> g_moments;
std::deque<Loadout> g_loadout;
double g_comboAt = 1e18;  // when the pad's combo went down: the game takes its first frame for a tap on LB, which draws or puts away the weapon
std::deque<BulletTrack> g_bullets;
std::vector<GhostProj> g_ghosts;
unsigned g_ghostRound = 0;  // which rewind they belong to
std::vector<BrokenRef> g_brokenRefs;
int g_staticMended = 0, g_staticUnseen = 0;
std::vector<Hash> g_seenAmmoTypes;
std::vector<Around> g_around;  // sorted closest first
std::vector<Vector3> g_putOut;  // explosions undone in this rewind
std::set<Entity, EntityOrder> g_whole;  // vehicles made whole in this rewind: their torn-off pieces go
std::map<Entity, CarLook, EntityOrder> g_looks;  // of the cars near the player, to make them again
std::vector<Reborn> g_reborn;
traffic_queue::Queue g_carJobs, g_driverJobs;
unsigned g_noDriverModel = 0;
std::vector<std::pair<Vehicle, Ped>> g_kept;  // made again and let go, still the mod's until they are far
std::set<Entity,EntityOrder> g_deaf;  // peds that notice nothing for now
double g_deafUntil = 0;
double g_began = 0;  // when the recording began: it takes kSettle to have seen every car around
int g_strangers = 0, g_notCome = 0;  // vehicles taken away in this rewind: never recorded, and recorded only later
std::set<Entity, EntityOrder> g_hung;  // vehicles seen hanging on another: they were there before their track
std::set<Entity, EntityOrder> g_heldProjs;  // projectiles seen in a ped's hand: once detached from peds, thrown even if already stuck to a car
std::vector<Active> g_active;  // flat list of live entities during a rewind (vehicles first)
struct Ease { std::shared_ptr<const Pose> pose; double left, total; };
std::map<Entity, Ease, EntityOrder> g_easing;  // let go: from the recorded pose to the game's own
struct Push { Entity e; Vector3 vel; };
std::vector<Push> g_push;  // cars just let go, until G_PUSHUNTIL
struct Start { Entity e; float fuel; double again; };
std::vector<Start> g_starts;  // cars just let go whose engine must run, until G_STARTUNTIL
double g_startUntil = 0;
float g_worstJump = 0;  // metres an object went in one frame of this rewind
uint32_t g_noStart = 0;  // the reasons not to start that had to be lifted
double g_pushUntil = 0;
std::shared_ptr<const police::Known> g_police;  // what the police knew at the moment let go, held until G_POLICEUNTIL
double g_policeUntil = 0;
int g_starCap = -1;  // the most stars there can be, to give back: none at all for a moment (-1: as usual)
double g_calmUntil = 0, g_watchUntil = 0, g_letGoAt = 0;  // of G_CLOCK
double g_wipeUntil = 0;  // of G_CLOCK: the marks of undone explosions are still wiped
std::shared_ptr<const clothes::Look> g_clothes;  // what to be wearing again, until it is on
Timeline g_falls;  // let go in the middle of a fall: the rest of it, which plays on
std::set<Entity, EntityOrder> g_apart;  // of those, the ones the player's car has been away from since
Ped g_player;
double g_effectAt = 0;  // when the look of the rewind was last moved on
int g_undone = 0;      // explosions that never happened after the last rewind
int g_projUndone = 0;  // thrown/fired projectiles removed because we rewound before launch
int g_bulletsDrawn = 0;
std::deque<Shot> g_shots;  // what the screen showed, each frame
std::vector<Seen> g_effects;  // on the screen, and when
int g_effectsUndone = 0, g_marksUndone = 0, g_burnsUndone = 0;
Shot g_viewFrom{};         // what it showed when the view of then took over, at G_VIEWSINCE
double g_viewSince = -1;   // not taken over: -1
Entity g_seatNow;          // what the player sat in when the rewind started
int g_cam = -1;
double g_cursor = 0;   // the moment the rewind shows
double g_clock = 0;
vice_air::Publisher g_viceAir;
vice_scene::Guard g_sceneGuard;
double g_sampleMs = 0, g_worstMs = 0;
double g_applyMs = 0, g_worstApplyMs = 0;
bool g_rewinding = false, g_smoke = false, g_bones = false, g_blasts = false, g_bulletHook = false, g_audio = false, g_stats = false;

double now() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

void onKey(DWORD key, WORD, BYTE scan, BOOL extended, BOOL alt, BOOL repeated, BOOL isUp) {
    if (!vice_input::matches(key,scan,extended!=0) && key!=keyboardPress.active) return;
    const bool modified=alt || (GetAsyncKeyState(VK_MENU)&0x8000) ||
        (GetAsyncKeyState(VK_CONTROL)&0x8000) || (GetAsyncKeyState(VK_LWIN)&0x8000) ||
        (GetAsyncKeyState(VK_RWIN)&0x8000);
    g_key=keyboardPress.update(key,scan,extended!=0,modified,repeated!=0,isUp!=0);
}

bool seated(Ped ped, Vehicle vehicle) { return vehicle.valid() && PED::IS_PED_SITTING_IN_VEHICLE(ped, vehicle); }

// natives.h mistyped the 64-bit GUID pointer parameter of these two natives as int/Hash; invoke with exact pointer args.
bool getHeldWeaponGuid(Ped ped, uint32_t outGuid[4]) {
    memset(outGuid, 0, 16);
    if (!vh::invoke<BOOL>(0xA71ADD9A96D61DDEull, ped, reinterpret_cast<Any>(outGuid), 0, FALSE)) return false;
    return (outGuid[0] | outGuid[1] | outGuid[2] | outGuid[3]) != 0;
}

bool setWeaponClipByGuid(Ped ped, const uint32_t guid[4], int clip) {
    uint32_t copy[4];
    memcpy(copy, guid, 16);
    return vh::invoke<BOOL>(0x29A34B68232D56CBull, ped, reinterpret_cast<Any>(copy), clip) != FALSE;
}

uint64_t entityModelKey(Entity e) {
    return vh::invoke<uint64_t>(0x6DEF2C9A2589560Cull, e);
}

bool worldToScreen(const Vector3& p, float* sx, float* sy) {
    float x = 0, y = 0;
    if (!GRAPHICS::GET_SCREEN_COORD_FROM_WORLD_COORD(p, reinterpret_cast<Any>(&x), reinterpret_cast<Any>(&y))) return false;
    if (x < -0.05f || x > 1.05f || y < -0.05f || y > 1.05f) return false;
    *sx = x, *sy = y;
    return true;
}

Vector3 lerp3(const Vector3& a, const Vector3& b, float t) {
    return Vector3{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t};
}

float distSq(const Vector3& a, const Vector3& b) {
    const float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
    return x * x + y * y + z * z;
}

double sampleInterval(const Around& a) {
    if (a.kind == VH_WORLD_OBJECTS || a.distSq <= kCloseRadius * kCloseRadius) return kSampleClose;
    if (a.distSq <= kMidRadius * kMidRadius) return kSampleMid;
    return kSampleFar;
}

bool samePoseTransform(const Live& live, const Vector3& pos, const Vector3& rot) {
    if (!live.hasApplied) return false;
    if (distSq(live.lastPos, pos) > kStillMove * kStillMove) return false;
    return std::fabs(angleDelta(live.lastRot.x, rot.x)) <= kStillTurn &&
           std::fabs(angleDelta(live.lastRot.y, rot.y)) <= kStillTurn &&
           std::fabs(angleDelta(live.lastRot.z, rot.z)) <= kStillTurn;
}

// ---- Recording ----

void recordLoadout() {
    if (!g_loadout.empty() && g_clock - g_loadout.back().t < kSampleClose) return;
    Loadout lo;
    lo.t = g_clock;
    lo.weapon = WEAPON::_GET_PED_CURRENT_HELD_WEAPON(g_player);
    if (lo.weapon != 0) {
        lo.ammoType = WEAPON::GET_PED_AMMO_TYPE_FROM_WEAPON(g_player, lo.weapon);
        if (lo.ammoType != 0 && std::find(g_seenAmmoTypes.begin(), g_seenAmmoTypes.end(), lo.ammoType) == g_seenAmmoTypes.end()) {
            if (g_seenAmmoTypes.size() < 24) g_seenAmmoTypes.push_back(lo.ammoType);
        }
        lo.hasGuid = getHeldWeaponGuid(g_player, lo.guid);
        int clip = 0;
        if (WEAPON::_GET_AMMO_IN_CLIP_BY_INVENTORY_UID(g_player, reinterpret_cast<Any>(&clip), lo.hasGuid ? reinterpret_cast<Any>(lo.guid) : 0))
            lo.clip = clip;
    }
    lo.ammos.reserve(g_seenAmmoTypes.size());
    for (const Hash at : g_seenAmmoTypes) lo.ammos.push_back({at, WEAPON::GET_PED_AMMO_BY_TYPE(g_player, at)});
    g_loadout.push_back(std::move(lo));
    while (!g_loadout.empty() && g_loadout.front().t < g_clock - kHistorySeconds - 1) g_loadout.pop_front();
}

void applyLoadout(double cursor) {
    if (g_loadout.empty()) return;
    cursor = std::min(cursor, g_comboAt - 0.05);
    const auto next = std::upper_bound(g_loadout.begin(), g_loadout.end(), cursor, [](double t, const Loadout& l) { return t < l.t; });
    const Loadout& then = next == g_loadout.begin() ? g_loadout.front() : *(next - 1);
    for (const AmmoCount& a : then.ammos) {
        if (a.type == 0) continue;
        const int cur = WEAPON::GET_PED_AMMO_BY_TYPE(g_player, a.type);
        if (cur != a.total) WEAPON::SET_PED_AMMO_BY_TYPE(g_player, a.type, a.total, 0);
    }
    Hash held = WEAPON::_GET_PED_CURRENT_HELD_WEAPON(g_player);
    if (then.weapon != 0 && then.weapon != held && WEAPON::HAS_PED_GOT_WEAPON(g_player, then.weapon, 0, FALSE)) {
        WEAPON::SET_CURRENT_PED_WEAPON(g_player, then.weapon, TRUE, 0, FALSE, FALSE, 0);
        held = then.weapon;
    } else if (then.weapon == 0 && held != 0) {
        WEAPON::_HIDE_PED_WEAPONS(g_player, 2, TRUE);  // empty hands: WEAPON_UNARMED does nothing in this game
    }
    if (then.clip >= 0 && then.hasGuid && then.weapon != 0 && then.weapon == held) {
        int curClip = -1;
        uint32_t guidCopy[4];
        memcpy(guidCopy, then.guid, 16);
        if (WEAPON::_GET_AMMO_IN_CLIP_BY_INVENTORY_UID(g_player, reinterpret_cast<Any>(&curClip), reinterpret_cast<Any>(guidCopy)) && curClip != then.clip)
            setWeaponClipByGuid(g_player, then.guid, then.clip);
    }
}

void readDamage(Entity e, State& s) {
    s.engine = VEHICLE::GET_VEHICLE_ENGINE_HEALTH(e);
    s.body = VEHICLE::GET_VEHICLE_BODY_HEALTH(e);
    s.tank = VEHICLE::GET_VEHICLE_PETROL_TANK_HEALTH(e);
    s.fuel = world::fuel(e);
    s.dirt = VEHICLE::GET_VEHICLE_DIRT_LEVEL(e);
    s.brokenParts = static_cast<uint16_t>(std::max(0, VEHICLE::GET_VEHICLE_NUM_OF_BROKEN_OFF_PARTS(e)));
    s.loosenParts = VEHICLE::GET_VEHICLE_NUM_OF_BROKEN_LOOSEN_PARTS(e);
    for (int i = 0; i < kSwitches; i++) s.switches[i] = kSwitch[i].read(e);
    s.tyres = s.doors = s.windows = 0;
    for (int i = 0; i < kTyres; i++) s.tyres |= (VEHICLE::IS_VEHICLE_TYRE_BURST(e, i, FALSE) ? 1 : 0) << i;
    for (int i = 0; i < kDoors; i++) s.doors |= (VEHICLE::_IS_VEHICLE_DOOR_BROKEN(e, i) ? 1 : 0) << i;
    for (int i = 0; i < kWindows; i++) s.windows |= (VEHICLE::IS_VEHICLE_WINDOW_INTACT(e, i) ? 0 : 1) << i;
}

// A thing without parts of its own (a bench) breaks another way: the game hides it and puts broken pieces in its place.
uint16_t readObjectBroken(Entity e) {
    const int n = world::objectBrokenCount(e);
    return static_cast<uint16_t>((n >= 0 ? n : OBJECT::HAS_OBJECT_BEEN_BROKEN(e, FALSE) != 0) + !ENTITY::IS_ENTITY_VISIBLE(e));
}

void mendObject(Entity e) {
    OBJECT::FIX_OBJECT_FRAGMENT(e);
    world::resetObjectSkeleton(e);
    if (ENTITY::IS_ENTITY_VISIBLE(e)) return;
    world::showBroken(e);
    ENTITY::SET_ENTITY_COLLISION(e, TRUE, FALSE, FALSE);
}

// ASKNOWN: only where it is now, the rest as last seen; one not seen for a while keeps just its damage, if it has no new dent.
// Each native finds the entity again behind a counter all the game's threads share: 1 us, or 6 in a busy frame.
State read(Entity e, int kind, float dSq, bool asKnown = false) {
    const bool isVehicle = kind == VH_WORLD_VEHICLES;
    const State* before = g_timeline.last(e);
    State s;
    s.t = g_clock;
    s.isVehicle = isVehicle;
    s.pos = ENTITY::GET_ENTITY_COORDS(e, TRUE);
    s.rot = ENTITY::GET_ENTITY_ROTATION(e, 2);
    s.dead = ENTITY::IS_ENTITY_DEAD(e);
    if (asKnown && before && kind != VH_WORLD_OBJECTS && !before->down && !before->since && before->dead == s.dead && g_clock - before->t <= kGone && dSq > kPoseRadius * kPoseRadius) {
        State same = *before;
        same.t = s.t, same.pos = s.pos, same.rot = s.rot;
        return same;
    }
    s.health = ENTITY::GET_ENTITY_HEALTH(e);
    s.isObject = kind == VH_WORLD_OBJECTS;
    if (s.isObject) {
        s.brokenParts = readObjectBroken(e), s.groups = world::objectGroups(e);
        if (dSq <= kPoseRadius * kPoseRadius) s.pose = poses::read(e);
        return s;
    }
    if (dSq <= kPoseRadius * kPoseRadius) s.pose = poses::read(e);
    if (isVehicle) {
        if (const float* speed = world::railSpeed(e)) s.rails = true, s.railSpeed = *speed;
        for (int i = 0; i < kDoors; i++) s.door[i] = VEHICLE::GET_VEHICLE_DOOR_ANGLE_RATIO(e, i);
        if (dSq <= kMidRadius * kMidRadius) s.wheelCount = static_cast<uint8_t>(world::readWheels(e, s.wheels, 8));
        const float body = VEHICLE::GET_VEHICLE_BODY_HEALTH(e);
        const uint16_t broken = static_cast<uint16_t>(std::max(0, VEHICLE::GET_VEHICLE_NUM_OF_BROKEN_OFF_PARTS(e)));
        const float loosen = VEHICLE::GET_VEHICLE_NUM_OF_BROKEN_LOOSEN_PARTS(e);
        if (before && before->body == body && before->brokenParts == broken && std::fabs(before->loosenParts - loosen) < 0.01f &&
            before->dead == s.dead && (asKnown || std::floor(before->t / kDamageSeconds) == std::floor(s.t / kDamageSeconds))) {
            s.engine = before->engine, s.body = before->body, s.tank = before->tank, s.dirt = before->dirt, s.fuel = before->fuel;
            s.brokenParts = before->brokenParts, s.loosenParts = before->loosenParts;
            s.tyres = before->tyres, s.doors = before->doors, s.windows = before->windows;
            for (int i = 0; i < kSwitches; i++) s.switches[i] = asKnown ? kSwitch[i].read(e) : before->switches[i];
        } else readDamage(e, s);
        if (!s.dead && !s.rails) s.vehDoing = tasks::readVehicle(e, before ? &before->vehDoing : nullptr, dSq <= kMidRadius * kMidRadius);
        return s;
    }
    s.bird = ENTITY::_GET_IS_BIRD(e) != 0;
    s.flying = s.bird && !s.dead && ENTITY::GET_ENTITY_HEIGHT_ABOVE_GROUND(e, FALSE) > 0.7f;
    if (e != g_player && !s.dead) {
        s.doing = tasks::read(e, before ? &before->doing : nullptr, dSq <= kMidRadius * kMidRadius);
        s.cross = dSq <= kMidRadius * kMidRadius && PED::_GET_IS_PED_IN_DISPUTE_WITH_PED(e, g_player);
        // Dragged out of a car, and until that reaction is over: the one who drags lets go before the one who falls is done.
        s.jacked = PED::IS_PED_BEING_JACKED(e) || (before && before->jacked && s.doing.slot >= 0 && s.doing.slot < 3 && tasks::same(before->doing, s.doing));
    }
    if (e == g_player) {
        s.parachute = static_cast<int8_t>(PED::GET_PED_PARACHUTE_STATE(e));
        s.freeFall = PED::IS_PED_IN_PARACHUTE_FREE_FALL(e) != 0;
    }
    if (g_falls.last(e)) {
        s.down = true, s.lying = s.pos;
    } else if (!s.flying && !s.freeFall && s.parachute < 0 && (s.down = PED::IS_PED_RAGDOLL(e))) {
        s.lying = s.pos;
        // One heading for the whole fall: a body on its nose has none of its own.
        standUp(s, before ? before->rot.z : s.rot.z, std::clamp(kStanding - ENTITY::GET_ENTITY_HEIGHT_ABOVE_GROUND(e, FALSE), 0.0f, kStanding));
    }
    const Vehicle vehicle = PED::GET_VEHICLE_PED_IS_USING(e, FALSE);
    if (!seated(e, vehicle)) return s;
    if (before && before->vehicle == vehicle && VEHICLE::GET_PED_IN_VEHICLE_SEAT(vehicle, before->seat) == e) {
        s.vehicle = vehicle, s.seat = before->seat;
        return s;
    }
    for (int seat = -1; seat < 8; seat++) {
        if (VEHICLE::GET_PED_IN_VEHICLE_SEAT(vehicle, seat) != e) continue;
        s.vehicle = vehicle;
        s.seat = seat;
        break;
    }
    return s;
}

void lookAround(const Vector3& here) {
    static world::Near nearBuf[1024];
    static Entity fallbackBuf[1024];
    g_around.clear();
    const float objMaxSq = kRadius * kRadius;
    for (const auto& [e, track] : g_timeline.tracks()) {
        if (!track.back().isObject || track.back().isProjectile) continue;
        const float d2 = distSq(track.back().pos, here);
        if (d2 <= objMaxSq) g_around.push_back({e, VH_WORLD_OBJECTS, d2});
    }
    const float radiusSq = kRadius * kRadius;
    for (const int kind : {VH_WORLD_VEHICLES, VH_WORLD_PEDS}) {
        int count = world::around(kind, here, kRadius, nearBuf, 1024);
        if (count >= 0) {
            for (int i = 0; i < count; i++) {
                const Entity e = nearBuf[i].e;
                if (e == g_player || effect::owns(e)) continue;
                // What hangs on something else goes back with it.
                if (kind == VH_WORLD_VEHICLES && ENTITY::IS_ENTITY_ATTACHED(e) && !world::railSpeed(e)) {
                    g_hung.insert(e);
                    continue;
                }
                g_around.push_back({e, kind, nearBuf[i].distSq});
            }
        } else {
            count = std::min(worldGetAll(kind, fallbackBuf, 1024), 1024);
            for (int i = 0; i < count; i++) {
                const Entity e = fallbackBuf[i];
                if (e == g_player || effect::owns(e)) continue;
                const float d2 = distSq(ENTITY::GET_ENTITY_COORDS(e, TRUE), here);
                if (d2 > radiusSq) continue;
                if (kind == VH_WORLD_VEHICLES && ENTITY::IS_ENTITY_ATTACHED(e) && !world::railSpeed(e)) {
                    g_hung.insert(e);
                    continue;
                }
                g_around.push_back({e, kind, d2});
            }
        }
    }
    std::sort(g_around.begin(), g_around.end(), [](const Around& a, const Around& b) { return a.distSq < b.distSq; });
}

// An object that has just started to move, rotate or break: polled every frame so fast hits keep their upright pose.
double lastObjectCheck = -1;
void lookForObjects(const Vector3& here) {
    static world::Moved moved[128];
    const double before = lastObjectCheck;
    lastObjectCheck = g_clock;
    const int count = world::movedObjects(here, kObjectRadius, g_clock, moved, 128);
    for (int i = 0; i < count; i++) {
        const world::Moved& m = moved[i];
        // A broken-off piece whose parent is a static map entity (e.g., CBuilding sign/railing) not in kObjectPool.
        if (m.isFragment && (m.ownerRef & 0x1FFFFu) != 0x1FFFFu && !m.owner.valid()) {
            const bool seen = std::any_of(g_brokenRefs.begin(), g_brokenRefs.end(), [&](const BrokenRef& b) { return b.ref == m.ownerRef; });
            if (!seen && g_brokenRefs.size() < 128) g_brokenRefs.push_back({m.ownerRef, g_clock, false});
        }
        const Entity e = m.e;
        const float d2 = distSq(m.before, here);
        if (const State* last = g_timeline.last(e)) {
            if (last->isProjectile || g_clock - last->t < kSampleClose) continue;  // recordProjectiles sees to those
            // It lay there up to now: without this it would seem to have crept since the last look.
            if (before > last->t && atRest(g_timeline.tracks().at(e))) {
                State still = *last;
                still.t = before;
                g_timeline.add(e, still);
            }
            g_timeline.add(e, read(e, VH_WORLD_OBJECTS, d2));
            continue;
        }
        State s = read(e, VH_WORLD_OBJECTS, d2), still = s;
        still.t = before >= 0 && before < g_clock ? std::max(before, g_clock - 0.5) : g_clock - 0.01;
        still.pos = m.before;
        still.rot = m.beforeRot;
        still.pose = nullptr;  // never copy a post-impact bent skeleton into the pre-impact still state
        still.since = true;
        still.brokenParts = m.broken, still.groups = m.groups;
        still.isFragment = m.isFragment;
        still.owner = m.owner;
        if (m.mount.on.valid()) still.mount = m.mount;
        else if (m.isFragment) still.t = std::min(m.born >= 0 ? m.born : g_clock, s.t - 0.01), still.born = true;
        // Come with the street a while ago, it did not come from this hit: it stood there, up to now.
        else if (m.born >= 0 && g_clock - m.born <= kGone) still.t = std::min(m.born, s.t - 0.01), still.born = true;
        g_timeline.add(e, still);
        g_timeline.add(e, s);
        g_around.insert(g_around.begin(), {e, VH_WORLD_OBJECTS, d2});
    }
    g_brokenRefs.erase(std::remove_if(g_brokenRefs.begin(), g_brokenRefs.end(),
                                      [](const BrokenRef& b) { return b.t < g_clock - kHistorySeconds - 1; }),
                       g_brokenRefs.end());
}

// Track live projectiles (grenades, molotovs, sticky bombs, rockets) every frame from the moment they launch.
void recordProjectiles(const Vector3& here) {
    static Entity projBuf[512];
    const int count = world::projectiles(here, kRadius, projBuf, 512);
    for (int i = 0; i < count; i++) {
        const Entity e = projBuf[i];
        if (!ENTITY::DOES_ENTITY_EXIST(e)) continue;
        const State* before = g_timeline.last(e);
        if (ENTITY::IS_ENTITY_ATTACHED_TO_ANY_PED(e)) {
            g_heldProjs.insert(e);
            if (before && before->isProjectile && g_clock - g_timeline.tracks().at(e).front().t < 0.15)
                g_timeline.forget(e);  // the next one, just put in the hand: not thrown
            continue;
        }
        // Still in a launcher or attached prop (dozens of them): it starts to live when it leaves it.
        // One that was in a ped's hand is live as soon as it leaves the hand, even if it already stuck to a car in the same frame.
        if (!before || !before->isProjectile) {
            if (ENTITY::IS_ENTITY_ATTACHED(e) && !g_heldProjs.count(e)) continue;
            g_timeline.forget(e), before = nullptr;
        }
        State s = read(e, VH_WORLD_OBJECTS, kPoseRadius * kPoseRadius + 1.0f);
        s.isProjectile = true;
        s.modelKey = before && before->modelKey ? before->modelKey : entityModelKey(e);
        g_timeline.add(e, std::move(s));
    }
}

void recordBullets(const Vector3& here) {
    static world::BulletSeg segBuf[64];
    const int count = world::bullets(here, 120.0f, segBuf, 64);
    for (int i = 0; i < count; i++) {
        const world::BulletSeg& seg = segBuf[i];
        bool merged = false;
        for (auto it = g_bullets.rbegin(); it != g_bullets.rend(); ++it) {
            if (g_clock - it->tEnd > 0.15) break;
            if (it->key == seg.key && distance(it->end, seg.start) < 35.0f) {
                it->end = seg.end;
                it->tEnd = g_clock;
                merged = true;
                break;
            }
        }
        if (!merged) g_bullets.push_back({seg.key, g_clock, g_clock, seg.start, seg.end, false});
    }
    while (g_bullets.size() > 512 || (!g_bullets.empty() && g_bullets.front().tEnd < g_clock - kHistorySeconds - 0.5))
        g_bullets.pop_front();
}

Shot screenNow() { return {g_clock, CAM::GET_FINAL_RENDERED_CAM_COORD(), CAM::GET_FINAL_RENDERED_CAM_ROT(2), CAM::GET_FINAL_RENDERED_CAM_FOV()}; }

std::vector<uint64_t> g_driverModels;  // of the last ones seen at the wheel

bool isKept(const Entity& e);
uint64_t driverOf(const Entity& car) {
    const Ped driver = VEHICLE::GET_PED_IN_VEHICLE_SEAT(car, -1);
    if (!driver.valid() || driver == g_player || !ENTITY::DOES_ENTITY_EXIST(driver)) return 0;
    if (ENTITY::IS_ENTITY_A_MISSION_ENTITY(driver) && !isKept(car)) return 0;
    const uint64_t model = entityModelKey(driver);
    if (model && std::find(g_driverModels.begin(), g_driverModels.end(), model) == g_driverModels.end()) {
        if (g_driverModels.size() >= 12) g_driverModels.erase(g_driverModels.begin());
        g_driverModels.push_back(model);
    }
    return model;
}

// What a car near the player looks like, once: a few a frame, nearest first. The game may seat a driver only later, when it is closer.
void rememberLooks() {
    int read = 0;
    for (const Around& a : g_around) {
        if (a.distSq > kRoad * kRoad || read == 3) break;
        if (a.kind != VH_WORLD_VEHICLES) continue;
        const State* last = g_timeline.last(a.e);
        const auto known = g_looks.find(a.e);
        if (!last) continue;
        if (known != g_looks.end()) {
            const auto& look = known->second;
            if (!traffic_queue::refresh(look.model != 0, look.driver != 0,
                    last->switches[0] != 0 || std::hypot(last->vel.x, last->vel.y) > kCarMoves,
                    g_clock - look.looked)) continue;
        }
        if (!ENTITY::DOES_ENTITY_EXIST(a.e)) continue;
        if (ENTITY::IS_ENTITY_A_MISSION_ENTITY(a.e) && !isKept(a.e)) continue;
        if (known != g_looks.end()) {
            auto& look = known->second;
            if (!look.model) look.model = entityModelKey(a.e);
            if (!look.driver) look.driver = driverOf(a.e);
            look.looked = g_clock;
        } else {
            g_looks[a.e] = {entityModelKey(a.e), driverOf(a.e), world::partsOf(a.e), g_clock};
            // The game's own repair never gives back a wheel an explosion tore off.
            VEHICLE::SET_VEHICLE_WHEELS_CAN_BREAK(a.e, FALSE);
        }
        read++;
    }
}

// Sample the existing sorted list, never enumerate the world again for sound.
// Only flags and aggregate counts leave RAM. A listening participant may be silent.
using VoiceSample = speech_guard::Sample<Entity>;
using VoiceProbe = speech_guard::Probe<Entity>;
speech_guard::History<Entity> g_speechHistory;
speech_guard::Check<Entity> g_speechCheck;
VoiceSample g_pressSpeech;
bool g_contextAvailable=false;

// The SDK's typed Entity -> Hash wrapper for VISE AUDIO::_GET_PLAYING_SPEECH_CONTEXT.
// Query only while actually speaking. A zero result cannot be correlated.
void noteSpeech(VoiceSample& out, const Entity& e, bool speaking, bool member) {
    out.add(e, speaking, member, speaking && g_contextAvailable ? AUDIO::_0x56C92433B5671DD7(e) : 0u);
}
bool talkingOrListening(const Entity& e) {
    return AUDIO::IS_ANY_SPEECH_PLAYING(e) || AUDIO::_IS_PED_IN_ANY_CONVERSATION(e, FALSE);
}
void releaseOurBlock(const Entity& e) {
    if (g_deaf.erase(e)) PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(e, FALSE);
}
bool preserveTasks(const Entity& e, bool close, VoiceProbe& probe) {
    if (!ENTITY::IS_ENTITY_A_MISSION_ENTITY(e) && !g_pressSpeech.find(e) &&
        !g_speechCheck.target.find(e) && !probe.protect(e, close, talkingOrListening)) return false;
    releaseOurBlock(e);
    return true;
}
#include "seat_runtime.inc"
vice_policy::Work g_work;
traffic_restore::Observations g_traffic;
traffic_motion::Totals g_motion;
vice_policy::RescueHint g_rescue;
vice_voice::Trace g_voices;
double g_checkVoicesAt=-1;
bool g_atStart=false;
unsigned voiceFlags(VoiceSample& snapshot) {
    using namespace vice_voice;
    const bool playerSpeaking=AUDIO::IS_ANY_SPEECH_PLAYING(g_player)!=FALSE;
    const bool playerMember=AUDIO::_IS_PED_IN_ANY_CONVERSATION(g_player,FALSE)!=FALSE;
    unsigned flags=playerSpeaking ? lead : 0u;
    if (playerMember) flags|=participant;
    noteSpeech(snapshot,g_player,playerSpeaking,playerMember);
    unsigned checked=0;
    for (const Around& a : g_around) {
        if (a.kind!=VH_WORLD_PEDS || a.e==g_player) continue; // Moved props may precede the sorted list.
        if (a.distSq>speech_guard::reachSq || checked>=speech_guard::nearby) break;
        ++checked;
        if (!ENTITY::DOES_ENTITY_EXIST(a.e) || !ENTITY::IS_ENTITY_A_PED(a.e)) continue;
        const bool speaking=AUDIO::IS_ANY_SPEECH_PLAYING(a.e)!=FALSE;
        noteSpeech(snapshot,a.e,speaking,!speaking && AUDIO::_IS_PED_IN_ANY_CONVERSATION(a.e,FALSE));
        if (!speaking) continue;
        if (AUDIO::IS_SCRIPTED_SPEECH_PLAYING(a.e)) flags|=nearbyScript;
        else if (AUDIO::IS_AMBIENT_SPEECH_PLAYING(a.e)) flags|=nearbyAmbient;
        else flags|=nearbyOther;
    }
    return flags;
}
void sampleVoices() {
    if (!g_voices.due(g_clock)) return;
    VoiceSample sample;
    sample.time=g_clock;
    const auto flags=voiceFlags(sample);
    g_speechHistory.add(sample);
    g_voices.add(g_clock,flags);
    if(g_checkVoicesAt>=0 && g_clock<=g_checkVoicesAt) g_speechCheck.observe(sample);
    if(g_checkVoicesAt>=0 && g_clock>=g_checkVoicesAt){
        char msg[96];
        snprintf(msg,sizeof(msg),"Rewind: voice check after release, flags %u",flags);
        logLine(msg);
        snprintf(msg,sizeof(msg),"Rewind: matching speaker contexts %u of %u within 0.5 s",
                 g_speechCheck.matches,g_speechCheck.eligible);
        logLine(msg);
        g_speechCheck={};
        g_checkVoicesAt=-1;
    }
}
void clearVoices() {
    g_voices.clear();
    g_speechHistory.clear();
    g_pressSpeech={};
    g_speechCheck={};
    g_rescue={};
    vice_recovery::reset();
    g_checkVoicesAt=-1;
    g_atStart=false;
}
void record() {
    static double looked = -1;
    static size_t farTurn = 0;
    const double start = now();
    const State me = read(g_player, VH_WORLD_PEDS, 0.0f);
    const State* before = g_timeline.last(g_player);
    if (before && distance(before->pos, me.pos) > 100.0f) g_timeline.clear(), g_moments.clear(), g_shots.clear(), g_brokenRefs.clear(), g_loadout.clear(), g_bullets.clear(), particles::clear(), audio::clear(), stats::clear();  // teleported
    if (!g_timeline.last(g_player)) { clearVoices(); g_began = g_clock; }
    g_timeline.add(g_player, me);
    // Its wheels turn too fast for 20 looks a second.
    if (me.vehicle.valid() && ENTITY::DOES_ENTITY_EXIST(me.vehicle)) g_timeline.add(me.vehicle, read(me.vehicle, VH_WORLD_VEHICLES, 0.0f));
    while (!g_shots.empty() && (g_shots.back().t >= g_clock || g_shots.front().t < g_clock - kHistorySeconds - 0.5))  // undone, or too old
        if (g_shots.back().t >= g_clock) g_shots.pop_back(); else g_shots.pop_front();
    g_shots.push_back(screenNow());
    uint32_t effects[32];
    for (int i = world::screenEffects(effects, 32); i-- > 0;) see(g_effects, effects[i], g_clock);
    if (GRAPHICS::GET_TIMECYCLE_MODIFIER_INDEX() >= 0) see(g_effects, kTint, g_clock);
    g_effects.erase(std::remove_if(g_effects.begin(), g_effects.end(), [](const Seen& e) { return e.to < g_clock - kHistorySeconds - 0.5; }), g_effects.end());
    recordLoadout();
    stats::recordWorld(g_clock);
    recordProjectiles(me.pos);
    recordBullets(me.pos);
    if (looked > g_clock || g_clock - looked >= kListSeconds || g_around.empty()) {
        looked = g_clock;
        lookAround(me.pos);
        g_timeline.trim(g_clock);
        for (auto it = g_looks.begin(); it != g_looks.end();) it = g_timeline.last(it->first) ? std::next(it) : g_looks.erase(it);
        for (auto it = g_heldProjs.begin(); it != g_heldProjs.end();) it = ENTITY::DOES_ENTITY_EXIST(*it) ? std::next(it) : g_heldProjs.erase(it);
    }
    if (g_moments.empty() || g_clock - g_moments.back().t >= kPoliceSeconds) {
        g_moments.push_back({g_clock, CLOCK::GET_CLOCK_HOURS(), CLOCK::GET_CLOCK_MINUTES(), CLOCK::GET_CLOCK_SECONDS(), police::read(g_player), clothes::read(g_player, g_clock),vice_recovery::sample()});
        while (g_moments.front().t < g_clock - kHistorySeconds - 1) g_moments.pop_front();
    }
    sampleVoices();
    lookForObjects(me.pos);
    // Pass 0: tracked objects are very cheap to sample; update them first, on a budget of their own, so dense crowds never starve moved/broken props.
    const double objects = now();
    for (const Around& a : g_around) {
        if (a.kind != VH_WORLD_OBJECTS) continue;
        if ((now() - objects) * 1000 >= kBudgetMs) break;
        const auto track = g_timeline.tracks().find(a.e);
        if (track != g_timeline.tracks().end() && track->second.back().isProjectile) continue;
        if (track != g_timeline.tracks().end() && g_clock - track->second.back().t < (atRest(track->second) ? kSampleRest : kSampleClose)) continue;
        if (!ENTITY::DOES_ENTITY_EXIST(a.e)) continue;
        g_timeline.add(a.e, read(a.e, a.kind, a.distSq));
    }
    // Pass 1: always keep close entities (<= 45 m) at full 20 Hz. On their own time: what objects take must not be theirs.
    const double living = now();
    const float closeSq = kCloseRadius * kCloseRadius;
    size_t closeEnd = 0;
    for (; closeEnd < g_around.size() && g_around[closeEnd].distSq <= closeSq; closeEnd++) {
        if ((now() - living) * 1000 >= kBudgetMs) break;
        const Around& a = g_around[closeEnd];
        if (a.kind == VH_WORLD_OBJECTS) continue;
        const State* last = g_timeline.last(a.e);
        if ((last && g_clock - last->t < kSampleClose) || !ENTITY::DOES_ENTITY_EXIST(a.e)) continue;
        g_timeline.add(a.e, read(a.e, a.kind, a.distSq));
    }
    // Pass 2: spend remaining budget round-robin on medium and distant entities at lower frequency.
    const size_t rest = g_around.size() > closeEnd ? g_around.size() - closeEnd : 0;
    const double farMs = std::max(kBudgetMs - (now() - living) * 1000, kFarBudgetMs), farStart = now();
    for (size_t i = 0; i < rest && (now() - farStart) * 1000 < farMs; i++) {
        const Around& a = g_around[closeEnd + (farTurn++ % rest)];
        if (a.kind == VH_WORLD_OBJECTS) continue;
        const State* last = g_timeline.last(a.e);
        if ((last && g_clock - last->t < sampleInterval(a)) || !ENTITY::DOES_ENTITY_EXIST(a.e)) continue;
        g_timeline.add(a.e, read(a.e, a.kind, a.distSq));
    }
    rememberLooks();
    const double ms = (now() - start) * 1000;
    g_sampleMs = g_sampleMs * 0.95 + ms * 0.05;
    g_worstMs = std::max(g_worstMs, ms);
}

double oldest() {
    const auto it = g_timeline.tracks().find(g_player);
    return it == g_timeline.tracks().end() ? g_clock : it->second.front().t;
}

// ---- Rewinding ----

void freeze(const Entity& e, Live& live, bool on) {
    if (live.frozen == on) return;
    ENTITY::FREEZE_ENTITY_POSITION(e, on);
    live.frozen = on;
}

void setTransform(const Entity& e, const Vector3& pos, const Vector3& rot, Live& live, bool allowSkip) {
    if (allowSkip && live.frozen && samePoseTransform(live, pos, rot)) return;
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(e, pos, FALSE, FALSE, FALSE, 0.0f);
    ENTITY::SET_ENTITY_ROTATION(e, rot, 2, TRUE);
    live.lastPos = pos;
    live.lastRot = rot;
    live.hasApplied = true;
}

void setRailSpeed(const Entity& e, float speed) {
    if (float* v = world::railSpeed(e)) v[0] = v[1] = v[3] = v[4] = speed;  // as SET_TRAIN_SPEED does, which has a limit
}

// The game puts a train on its track itself, from its speed: so it gets the speed that brings it where it was.
void applyTrain(const Entity& e, const State& s) {
    const float dt = MISC::GET_FRAME_TIME();
    if (dt <= 0) return;
    const Vector3 here = ENTITY::GET_ENTITY_COORDS(e, TRUE), ahead = ENTITY::GET_ENTITY_FORWARD_VECTOR(e);
    const float along = (s.pos.x - here.x) * ahead.x + (s.pos.y - here.y) * ahead.y + (s.pos.z - here.z) * ahead.z;
    // Speed counts along the track, which a carriage may face either way.
    const float facing = (s.vel.x * ahead.x + s.vel.y * ahead.y + s.vel.z * ahead.z) * s.railSpeed < 0 ? -1.0f : 1.0f;
    setRailSpeed(e, std::clamp(along * facing / dt, -kRailLimit, kRailLimit));
}

// A door still on its hinges, to where it was. Nothing to do: FALSE.
int putDoors(Entity e, const State& s, const float* before) {
    int moved = 0;
    for (int i = 0; i < kDoors; i++) {
        if (s.doors >> i & 1 || (before && before[i] < kDoorMoved && s.door[i] < kDoorMoved)) continue;
        if (std::fabs(VEHICLE::GET_VEHICLE_DOOR_ANGLE_RATIO(e, i) - s.door[i]) < kDoorMoved) continue;
        if (s.door[i] < kDoorMoved) VEHICLE::SET_VEHICLE_DOOR_SHUT(e, i, TRUE);
        else VEHICLE::SET_VEHICLE_DOOR_CONTROL(e, i, 0, s.door[i]);  // 0: off its latch first
        moved++;
    }
    return moved;
}

void revealArrival(Reborn& item) {
    if (item.stage.place(
            [&]{ ENTITY::SET_ENTITY_VISIBLE(item.car, TRUE); },
            [&]{ if (item.driver.valid() && ENTITY::DOES_ENTITY_EXIST(item.driver))
                     ENTITY::SET_ENTITY_VISIBLE(item.driver, TRUE); })) ++g_traffic.placed;
}

void applyVehicle(Entity e, const State& s, Live& live, const Timeline::Track& track) {
    const bool firstPlacement = live.reborn && !live.hasApplied;
    bool reanchor = false;
    bool missed = false;
    if (!s.rails && live.hasApplied && live.isVehicle) {
        g_traffic.step(live.lastPos.z,s.pos.z);
        // Check the previous target once, immediately after placement or
        // repair. No ambient per-frame position scan or ground snapping.
        if (live.verifyHeight) {
            live.verifyHeight = false;
            const auto observed = ENTITY::GET_ENTITY_COORDS(e, TRUE);
            reanchor = g_traffic.drift(observed.z,live.lastPos.z);
            missed = !traffic_restore::Stage::atTarget(distSq(observed,live.lastPos));
        }
    }
    const State current = live.damage;
    State dented = current;
    dented.body = live.dents;
    Repair repair = repairFor(s, current);
    // The game takes all dents out at once: at the hit that made them, not at a bumper that came loose afterwards.
    if (const Repair all = repairFor(s, dented); all.whole && (current.dead || !harderBefore(track, s, live.dents))) {
        repair = all;
    } else if (repair.whole) {
        repair = {};
        repair.any = true;
        repair.fixTyres = current.tyres & ~s.tyres;
    }
    // An engine that burned down slowly comes back in many small steps: those don't count.
    bool rebuilt = false;
    if (repair.any && (!repair.whole || live.fixTries++ < kTries)) {
        live.repaired = true;
        // p1 = TRUE runs vehicle fire cleanup (0xf96b70) and sets CFire flag 0x80000; without it an engine fire can detonate the car ~15 s later.
        FIRE::STOP_ENTITY_FIRE(e, TRUE, TRUE);
        if (repair.whole) {
            VEHICLE::SET_VEHICLE_FIXED(e);
            rebuilt = true;
            ++g_traffic.repairs;
            g_whole.insert(e);
            if (world::hasDriveable(e)) VEHICLE::SET_VEHICLE_UNDRIVEABLE(e, FALSE);
            for (int i = 0; i < kTyres; i++) if (repair.burstTyres >> i & 1) VEHICLE::SET_VEHICLE_TYRE_BURST(e, i, FALSE, 1000.0f);
            for (int i = 0; i < kDoors; i++) if (repair.dropDoors >> i & 1) VEHICLE::SET_VEHICLE_DOOR_BROKEN(e, i, TRUE);
            for (int i = 0; i < kWindows; i++) if (repair.dropWindows >> i & 1) VEHICLE::REMOVE_VEHICLE_WINDOW(e, i);
            VEHICLE::SET_VEHICLE_DIRT_LEVEL(e, s.dirt);
        }
        for (int i = 0; i < kTyres; i++) if (repair.fixTyres >> i & 1) VEHICLE::SET_VEHICLE_TYRE_FIXED(e, i);
        ENTITY::SET_ENTITY_HEALTH(e, s.health, Entity{}, FALSE, FALSE);
        VEHICLE::SET_VEHICLE_ENGINE_HEALTH(e, s.engine);
        VEHICLE::SET_VEHICLE_BODY_HEALTH(e, s.body);
        VEHICLE::SET_VEHICLE_PETROL_TANK_HEALTH(e, s.tank);
        char line[128];
        if (repair.whole) snprintf(line, sizeof(line), "Rewind: vehicle repaired, body %.2f -> %.2f", current.body, s.body), logLine(line);
        // Update tracked damage directly: SET_VEHICLE_FIXED can take a frame to reflect in getters, which used to retrigger repairs.
        live.damage.dead = s.dead;
        live.damage.body = std::max(live.damage.body, s.body);
        live.damage.engine = std::max(live.damage.engine, s.engine);
        live.damage.tank = std::max(live.damage.tank, s.tank);
        live.damage.tyres &= s.tyres;
        if (repair.whole) {
            live.dents = s.body;
            live.damage.dirt = s.dirt;
            live.damage.doors = s.doors;
            live.damage.windows = s.windows;
            live.damage.brokenParts = s.brokenParts;
            live.damage.loosenParts = s.loosenParts;
        }
    }
    if (s.switches[kLights] && !live.lit) live.damage.switches[kLights] = 0;  // held from the start, or the game puts out those of a car that stands
    for (int i = 0; i < kSwitches; i++) {
        if (live.damage.switches[i] == s.switches[i]) continue;
        if (i == 0 && s.switches[0]) world::mendEngine(e, s.fuel);
        kSwitch[i].write(e, s.switches[i]);
        live.lit |= i == kLights;
        live.damage.switches[i] = s.switches[i];
    }
    putDoors(e, s, live.damage.door);
    std::copy_n(s.door, kDoors, live.damage.door);
    if (s.rails) return applyTrain(e, s);
    // A repair may reset suspension or freeze state despite an unchanged
    // recorded position. Re-apply the recorded transform on that frame.
    if (rebuilt || reanchor) {
        if (live.frozen) ENTITY::FREEZE_ENTITY_POSITION(e, TRUE);
        if (reanchor) ++g_traffic.reanchored;
    }
    freeze(e, live, true);
    if (s.wheelCount > 0) world::writeWheels(e, s.wheels, s.wheelCount, false);
    if (s.pose) poses::applyDirect(e, s.pose);
    setTransform(e, s.pos, s.rot, live, !(rebuilt || reanchor || (missed && live.reborn)));
    live.verifyHeight = rebuilt || firstPlacement;
    if (live.reborn && live.arrival < g_reborn.size()) {
        auto& item = g_reborn[live.arrival];
        if (!item.over && item.car == e && item.stage.hidden) {
            if (item.stage.ready(firstPlacement,reanchor || missed)) revealArrival(item);
            else {
                live.verifyHeight=true;
            }
        }
    }
}

void heal(Entity e, int health) {
    if (ENTITY::GET_ENTITY_HEALTH(e) < health) PED::CLEAR_PED_BLOOD_DAMAGE(e);
    ENTITY::SET_ENTITY_HEALTH(e, health, Entity{}, FALSE, FALSE);
}

// The player looks around freely in a rewind, until it puts them in or out of a vehicle: the game's camera then travels to its
// new place, through the inside of the car, and crawls as the world is slowed. From there on this one goes round the player: as far as
// the game's was then, turned by the right stick alone.
void showView(double cursor, const Entity& seat, const Vector3& middle) {
    static Vector3 rot, first;
    static float reach = 1;  // how much of the way out nothing is in
    static double last = 0;
    if (g_shots.empty()) return;
    if (g_viewSince < 0) {
        if (seat == g_seatNow || !CAM::IS_GAMEPLAY_CAM_RENDERING()) return;  // a mission's own camera stays
        g_viewFrom = screenNow();
        if (g_cam < 0 || !CAM::DOES_CAM_EXIST(g_cam)) g_cam = CAM::CREATE_CAMERA_WITH_PARAMS(kScriptCam, g_viewFrom.pos, g_viewFrom.rot, g_viewFrom.fov, TRUE, 2);
        if (!CAM::DOES_CAM_EXIST(g_cam)) return;
        CAM::SET_CAM_NEAR_CLIP(g_cam, effect::kNear);  // a new camera has another: the effect would take every distance wrong
        CAM::SET_CAM_ACTIVE(g_cam, TRUE);
        CAM::RENDER_SCRIPT_CAMS(TRUE, FALSE, 0, TRUE, FALSE, 0);
        g_viewSince = last = now();
        rot = {g_viewFrom.rot.x, 0, g_viewFrom.rot.z}, first = framing(g_viewFrom.pos, rot, middle), reach = 1;
    }
    const float f = static_cast<float>(std::min((now() - g_viewSince) / kViewBlend, 1.0));
    const Shot then = shotAt(g_shots, cursor);
    Shot shot = mix(g_viewFrom, then, f * f * (3 - 2 * f));
    const float dt = static_cast<float>(std::min(now() - last, 0.1));
    last = now();
    VhPad pad = {};
    getPadState(&pad);
    const float x = pad.thumbRX / 32767.0f, y = pad.thumbRY / 32767.0f, push = std::min(std::sqrt(x * x + y * y), 1.0f);
    if (push > kStickRest) {
        const float speed = (push - kStickRest) / (1 - kStickRest) * dt / push;
        rot.z -= x * speed * kLookAround;
        rot.x = std::clamp(rot.x + (PAD::IS_LOOK_INVERTED() ? -y : y) * speed * kLookUp, -1.2f, 0.9f);
    }
    const Vector3 its = framing(then.pos, then.rot, middle);
    const float k = f * f * (3 - 2 * f);
    const Vector3 framed{first.x + (its.x - first.x) * k, first.y + (its.y - first.y) * k, first.z + (its.z - first.z) * k};
    shot.rot = rot, shot.pos = cameraFor(framed, rot, middle);
    // Not into a wall or the ground: in at once, out again gently.
    float open = 1;
    const int probe = SHAPETEST::START_EXPENSIVE_SYNCHRONOUS_SHAPE_TEST_LOS_PROBE(middle, shot.pos, 1, seat.valid() ? seat : g_player, 7);
    alignas(16) float hit[4] = {}, end[4] = {}, normal[4] = {};
    alignas(16) Entity what{};
    if (probe && vh::invoke<uint32_t>(0xAEF704E212175383ull, probe, hit, end, normal, &what, FALSE) == 2 && (*reinterpret_cast<uint8_t*>(hit))) {
        const float whole = distance(middle, shot.pos), clear = distance(middle, Vector3{end[0], end[1], end[2]});
        if (std::isfinite(clear) && whole > 0.1f) open = std::clamp((clear - 0.25f) / whole, 0.1f, 1.0f);
    }
    reach = std::min(open, reach + dt * 1.5f);
    shot.pos = {middle.x + (shot.pos.x - middle.x) * reach, middle.y + (shot.pos.y - middle.y) * reach, middle.z + (shot.pos.z - middle.z) * reach};
    CAM::SET_CAM_COORD(g_cam, shot.pos, FALSE);
    CAM::SET_CAM_ROT(g_cam, shot.rot, 2, FALSE);
    CAM::SET_CAM_FOV(g_cam, shot.fov);
    effect::seeFrom(shot.pos, shot.rot, shot.fov);
}

// Whatever is on the screen and was not then goes: a flash, a blur or a tint leaves where it came.
void undoEffects(double cursor) {
    static double done = 0;
    if (now() - done < 0.1) return;  // the game takes a moment to end one
    done = now();
    uint32_t effects[32];
    for (int i = world::screenEffects(effects, 32); i-- > 0;)
        if (!wasThere(g_effects, effects[i], cursor)) GRAPHICS::_ANIMPOSTFX_STOP_STACKHASH_POSTFX(effects[i]), g_effectsUndone++;
    if (GRAPHICS::GET_TIMECYCLE_MODIFIER_INDEX() >= 0 && !wasThere(g_effects, kTint, cursor)) GRAPHICS::CLEAR_TIMECYCLE_MODIFIER(), g_effectsUndone++;
}

void giveViewBack() {
    if (g_viewSince < 0) return;
    g_viewSince = -1;
    CAM::RENDER_SCRIPT_CAMS(FALSE, TRUE, kViewBackMs, TRUE, FALSE, 0);
}

void applyPed(Entity e, const State& s, Live& live) {
    // The screen reddens with the player's health: that of then, all along.
    if (e == g_player && !s.dead && ENTITY::GET_ENTITY_HEALTH(e) != s.health) heal(e, s.health);
    if (!s.dead && e != g_player && ENTITY::IS_ENTITY_DEAD(e) && live.reviveTries++ < kTries) {
        GRAPHICS::REMOVE_DECALS_IN_RANGE(ENTITY::GET_ENTITY_COORDS(e, TRUE), kBlood);
        // The game stands them up where they are: first where they stood.
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(e, s.pos, FALSE, FALSE, FALSE, 0.0f);
        ENTITY::SET_ENTITY_ROTATION(e, s.rot, 2, TRUE);
        PED::RESURRECT_PED(e);
        PED::REVIVE_INJURED_PED(e);
        ENTITY::SET_ENTITY_HEALTH(e, s.health, Entity{}, FALSE, FALSE);
        PED::CLEAR_PED_BLOOD_DAMAGE(e);
        TASK::CLEAR_PED_TASKS_IMMEDIATELY(e, FALSE, FALSE);
        live.revived = true;
        live.hasApplied = false;
    }
    // A missing vehicle is not an on-foot frame. Do not eject a rider from
    // a different car or spend retries meant for the next recorded seat.
    live.seating.target(s.vehicle, s.vehicle.valid() ? s.seat : 0);
    if (s.vehicle.valid()) {
        if (!ENTITY::DOES_ENTITY_EXIST(s.vehicle)) return;
        if (!seated(e, s.vehicle) && live.seating.tries < kTries &&
            availableSeat(e, s.vehicle, s.seat) && live.seating.take(kTries)) {
            freeze(e, live, false);
            PED::SET_PED_INTO_VEHICLE(e, s.vehicle, s.seat);
            live.hasApplied = false;
        }
        return;  // the vehicle carries them
    }
    if (PED::IS_PED_IN_ANY_VEHICLE(e, FALSE, FALSE, FALSE)) {
        if (live.seating.take(kTries)) {
            // This one takes a ped out of a vehicle. It wants the place under the feet, about a metre lower.
            ENTITY::SET_ENTITY_COORDS(e, Vector3{s.pos.x, s.pos.y, s.pos.z - 1.0f}, FALSE, FALSE, FALSE, FALSE, -1.0f);
            live.hasApplied = false;
        }
        return;
    }
    // Only once back before the fall: let go earlier, the body is still limp and goes on falling.
    // Never clear tasks on an airborne bird or parachuting ped: doing so kills flight / canopy control.
    if (!s.dead && !s.down && !s.flying && !s.freeFall && s.parachute < 0 && PED::IS_PED_RAGDOLL(e)) {
        TASK::CLEAR_PED_TASKS_IMMEDIATELY(e, FALSE, FALSE);
        live.hasApplied = false;
    }
    freeze(e, live, true);
    // One that stands still is put back now and then only, in case something pushed it.
    setTransform(e, s.pos, s.rot, live, e != g_player && ++live.stood % 8);
}

// Is a piece of OWNER still flying at CURSOR? Whole again, it would lose it in the air.
bool pieceOut(const Entity& owner, double cursor) {
    return std::any_of(g_active.begin(), g_active.end(), [&](const Active& p) { return p.live.debris && !p.live.gone && p.live.owner == owner && p.track->front().t < cursor; });
}

void applyObject(Entity e, const State& s, Live& live, const Timeline::Track& track, double cursor) {
    if (ENTITY::IS_ENTITY_ATTACHED(e)) {
        // Somebody picked it up, or a bomb that sticks: that one comes off where it was still flying.
        if (!live.isProjectile || distance(s.pos, ENTITY::GET_ENTITY_COORDS(e, TRUE)) < 0.3f) return;
        ENTITY::DETACH_ENTITY(e, FALSE, FALSE);
    }
    if (live.hidden) {
        ENTITY::SET_ENTITY_VISIBLE(e, TRUE);
        live.hidden = false;
    }
    if ((live.damage.brokenParts > s.brokenParts || lostGroups(s.groups, live.damage.groups)) && !live.debris && !wholerBefore(track, s) && !pieceOut(e, cursor)) {
        mendObject(e);
        live.damage.brokenParts = s.brokenParts, live.damage.groups = s.groups;
        live.repaired = true;
        live.hasApplied = false;
        g_whole.insert(e);  // its pieces go
    }
    freeze(e, live, true);
    if (live.hasApplied) g_worstJump = std::max(g_worstJump, distance(live.lastPos, s.pos));
    setTransform(e, s.pos, s.rot, live, !live.isProjectile);
    if (s.pose) poses::applyDirect(e, s.pose);  // frozen, the game does not animate it: a sign would stay bent, then jump
}

// Back on what it hung on (truck bed, ped's hand, prop), which carries it from here on.
void remount(const Active& a, Live& live) {
    const Mount& m = a.track->front().mount;
    if (!ENTITY::DOES_ENTITY_EXIST(m.on)) return;
    freeze(a.e, live, false);
    ENTITY::ATTACH_ENTITY_TO_ENTITY(a.e, m.on, m.bone, m.pos, m.rot, FALSE, FALSE, TRUE, FALSE, 2);
    live.mounted = true;
}

// Some cars take no speed in the very frame they are thawed.
void pushOn() {
    if (g_push.empty()) return;
    for (const Push& p : g_push)
        if (ENTITY::DOES_ENTITY_EXIST(p.e) && ENTITY::GET_ENTITY_SPEED(p.e) < 0.5f * std::hypot(p.vel.x, p.vel.y)) ENTITY::SET_ENTITY_VELOCITY(p.e, p.vel);
    if (g_clock >= g_pushUntil) g_push.clear();
}

// The crash that was undone can still stall an engine in the frames after: the game counts the damage later.
void startEngines() {
    if (g_starts.empty()) return;
    for (Start& s : g_starts) {
        if (g_clock < s.again || !ENTITY::DOES_ENTITY_EXIST(s.e) || ENTITY::IS_ENTITY_DEAD(s.e) || world::engineOn(s.e)) continue;
        s.again = g_clock + 0.2;  // time for the starter
        g_noStart |= world::mendEngine(s.e, s.fuel);
        VEHICLE::SET_VEHICLE_ENGINE_ON(s.e, TRUE, TRUE, FALSE);
    }
    if (g_clock < g_startUntil) return;
    int stalled = 0;
    for (const Start& s : g_starts) stalled += ENTITY::DOES_ENTITY_EXIST(s.e) && !world::engineOn(s.e);
    char line[128];
    snprintf(line, sizeof(line), "Rewind: %zu engines looked after (reasons not to start lifted %x), %d still stalled", g_starts.size(), g_noStart, stalled);
    g_noStart = 0;
    logLine(line);
    g_starts.clear();
}

const Moment* momentAt(double cursor) {
    for (auto it = g_moments.rbegin(); it != g_moments.rend(); ++it) if (it->t <= cursor) return &*it;
    return g_moments.empty() ? nullptr : &g_moments.front();
}

// A few times a second: the game writes in its records too, and needs a moment for new ones.
void goPolice(const std::shared_ptr<const police::Known>& then) {
    static double done = 0;
    if (!then || now() - done < kPoliceStep) return;
    done = now();
    police::goTo(g_player, *then);
}

// A crime somebody saw is reported a while later, stars or not: undone, it would still bring the police. The game forgets it
// while no star is allowed (found for Kerosene, player.cpp).
void calm() {
    if (g_starCap >= 0) return;
    const int cap = PLAYER::GET_MAX_WANTED_LEVEL();
    if (cap <= 0) return;  // another mod keeps the police away
    g_starCap = cap;
    g_calmUntil = g_clock + kCalm;
    PLAYER::SET_MAX_WANTED_LEVEL(0);
    PLAYER::_SET_DISABLE_PLAYER_WANTED_LEVEL(g_player, TRUE);
}

void endCalm() {
    if (g_starCap < 0) return;
    PLAYER::_SET_DISABLE_PLAYER_WANTED_LEVEL(g_player, FALSE);
    PLAYER::SET_MAX_WANTED_LEVEL(g_starCap);
    g_starCap = -1;
}

void watchPolice() {
    if (g_starCap >= 0) {
        if (g_clock < g_calmUntil) PLAYER::CLEAR_PLAYER_WANTED_LEVEL(g_player);
        else endCalm();
    }
    if (g_clock >= g_watchUntil) return;
    const int stars = PLAYER::GET_PLAYER_WANTED_LEVEL(g_player);
    if (stars == 0) return;
    g_watchUntil = 0;
    char line[96];
    snprintf(line, sizeof(line), "Rewind: %d stars came %.1f s after letting go without any", stars, g_clock - g_letGoAt);
    logLine(line);
}

// More than once: a fire going out still blackens the ground after the explosion's own mark is gone.
void wipeMarks() {
    static double done = 0;
    if (now() - done < kWipeStep) return;
    done = now();
    for (const Vector3& at : g_putOut) GRAPHICS::REMOVE_DECALS_IN_RANGE(at, kScorch);
    if (g_rewinding) g_marksUndone += world::undoMarks(g_cursor), g_burnsUndone += world::undoBurns(g_cursor);
    else world::undoBurns(g_wipeUntil - kWipe, &g_putOut, kScorch);
}

void drawBulletsAndGhosts(double cursor) {
    // Reversed bullets: clear the bullet hole decal on impact, then draw a bright tracer zipping back into the gun barrel.
    // Note: ViceHook's drawLine width is a fraction of window height (e.g. 0.002 ~= 2 px at 1080p), NOT pixels.
    for (BulletTrack& b : g_bullets) {
        const double dur = std::clamp(b.tEnd - b.tStart, 0.22, 0.42);
        if (cursor <= b.tEnd && !b.decalCleared) {
            GRAPHICS::REMOVE_DECALS_IN_RANGE(b.end, 0.45f);
            b.decalCleared = true;
        }
        if (cursor > b.tEnd || cursor < b.tEnd - dur) continue;
        const float p = static_cast<float>((b.tEnd - cursor) / dur);  // 0 at impact -> 1 back at muzzle
        const Vector3 head = lerp3(b.end, b.start, p);
        const Vector3 tail = lerp3(b.end, b.start, std::max(0.0f, p - 0.28f));
        float x1 = 0, y1 = 0, x2 = 0, y2 = 0;
        if (!worldToScreen(tail, &x1, &y1) || !worldToScreen(head, &x2, &y2)) continue;
        drawLine(x1, y1, x2, y2, 0.0040f, 0xFFAE3390);
        drawLine(x1, y1, x2, y2, 0.0018f, 0xFFF5CCFF);
        drawRect(x2 - 0.0018f, y2 - 0.0028f, 0.0036f, 0.0056f, 0xFFFFFFFF);
        g_bulletsDrawn++;
    }
    // Reversed exploded projectiles: fly the respawned 3D grenade/molotov/rocket back along its exact arc into hand/gun.
    for (GhostProj& g : g_ghosts) {
        const double tFirst = g.track->front().t, tLast = g.track->back().t;
        const double span = tLast - tFirst;
        const double tMin = span < 0.15 ? tLast - 0.15 : tFirst;
        const bool inFlight = cursor >= tMin && cursor <= tLast;
        const std::optional<State> s = inFlight ? Timeline::at(*g.track, std::clamp(cursor, tFirst, tLast)) : std::nullopt;
        if (!s) {
            if (g.obj.valid() && g.visible && ENTITY::DOES_ENTITY_EXIST(g.obj)) {
                ENTITY::SET_ENTITY_VISIBLE(g.obj, FALSE);
                g.visible = false;
            }
            continue;
        }
        if (g.obj.valid() && ENTITY::DOES_ENTITY_EXIST(g.obj)) {
            if (!g.visible) {
                ENTITY::SET_ENTITY_VISIBLE(g.obj, TRUE);
                g.visible = true;
            }
            ENTITY::SET_ENTITY_COORDS_NO_OFFSET(g.obj, s->pos, FALSE, FALSE, FALSE, 0.0f);
            ENTITY::SET_ENTITY_ROTATION(g.obj, s->rot, 2, TRUE);
        } else if (g.failed) {
            // Fallback marker only if the 3D prop failed to spawn.
            float x2 = 0, y2 = 0;
            if (worldToScreen(s->pos, &x2, &y2)) drawRect(x2 - 0.003f, y2 - 0.005f, 0.006f, 0.010f, 0xFFDD88FF);
        }
    }
}

// The fires an undone explosion left would burn the repaired cars again. The game keeps them going meanwhile: put out
// here, and once more on release.
void putOut(const Vector3& at) {
    FIRE::STOP_FIRE_IN_RANGE(at, kFire);
    for (const Vector3& p : g_putOut) if (distance(p, at) < 1.0f) return;
    g_putOut.push_back(at);
}

// A projectile before its launch, a piece of a car or object that has it again.
bool unborn(const Active& a, double cursor) {
    if (a.live.debris && a.live.owner.valid() && g_whole.count(a.live.owner)) return true;
    return (a.live.isProjectile || a.live.debris) && cursor < a.track->front().t;
}

template <class F>
void withRiders(Vehicle car, F each) {
    for (int seat = -1; seat < 8; seat++) {
        const Ped rider = VEHICLE::GET_PED_IN_VEHICLE_SEAT(car, seat);
        if (rider.valid() && rider != g_player) each(rider);
    }
    for (const Entity& e : g_hung) if (ENTITY::DOES_ENTITY_EXIST(e) && ENTITY::GET_ENTITY_ATTACHED_TO(e) == car) each(e);
    each(car);
}

void remove(Entity e) {
    if (!ENTITY::DOES_ENTITY_EXIST(e)) return;
    if (ENTITY::IS_ENTITY_ATTACHED(e)) ENTITY::DETACH_ENTITY(e, FALSE, FALSE);
    ENTITY::SET_ENTITY_AS_MISSION_ENTITY(e, TRUE, TRUE);  // the game only lets a script delete its own
    ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&e));
}

// For finding faults: with a file Rewind-trace.txt next to the mod, what every object that moved did in a rewind goes into it.
FILE* g_trace = nullptr;
bool isKept(const Entity& e) { return std::any_of(g_kept.begin(), g_kept.end(), [&](const auto& k) { return k.first == e; }); }

// The cars made again go back to the game once they are far, or all of them when the mod goes.
void giveBack(float reach) {
    const Vector3 here = reach > 0 ? ENTITY::GET_ENTITY_COORDS(g_player, TRUE) : Vector3{};
    g_kept.erase(std::remove_if(g_kept.begin(), g_kept.end(), [&](const std::pair<Vehicle, Ped>& k) {
        const bool there = ENTITY::DOES_ENTITY_EXIST(k.first);
        if (there && reach > 0 && distance(ENTITY::GET_ENTITY_COORDS(k.first, TRUE), here) < reach) return false;
        Entity car = k.first, driver = k.second;
        if (driver.valid() && ENTITY::DOES_ENTITY_EXIST(driver)) ENTITY::SET_PED_AS_NO_LONGER_NEEDED(reinterpret_cast<Any>(&driver));
        if (there) ENTITY::SET_VEHICLE_AS_NO_LONGER_NEEDED(reinterpret_cast<Any>(&car));
        return true;
    }), g_kept.end());
}

void hearAgain() {
    for (const Entity& e : g_deaf) if (ENTITY::DOES_ENTITY_EXIST(e)) PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(e, FALSE);
    g_deaf.clear();
}

// First seen later than this: back then the game had not put it on the road yet, and the player drove where it stands now.
bool notCome(const Active& a, double cursor) {
    const State& first = a.track->front();
    return a.live.isVehicle && !first.rails && first.t - cursor >= kNotYet && first.t >= g_began + kSettle && !g_hung.count(a.e) && ENTITY::DOES_ENTITY_EXIST(a.e) &&
           distance(ENTITY::GET_ENTITY_COORDS(a.e, TRUE), ENTITY::GET_ENTITY_COORDS(g_player, TRUE)) < kRadius && (!ENTITY::IS_ENTITY_A_MISSION_ENTITY(a.e) || isKept(a.e)) && !a.live.reborn && !seated(g_player, a.e);
}

void removeReborn(Reborn& r) {
    r.over = true;
    if (r.driver.valid()) remove(r.driver);
    if (r.car.valid()) remove(r.car);
}

#include "traffic_request.inc"

// Which of the cars the game took away were near the road the player took. The last ones seen come first: so does the rewind.
void findReborn() {
    g_reborn.clear();
    g_carCounts = {};
    g_carJobs = {}; g_driverJobs = {}; g_noDriverModel = 0;
    const auto me = g_timeline.tracks().find(g_player);
    if (me == g_timeline.tracks().end()) return;
    for (const auto& [e, look] : g_looks) {
        const auto it = g_timeline.tracks().find(e);
        if (it == g_timeline.tracks().end() || !look.model || g_hung.count(e) || ENTITY::DOES_ENTITY_EXIST(e)) continue;
        const State& last = it->second.back();
        if (last.dead || last.rails) continue;
        const auto close = Timeline::closeTo(it->second, me->second, kRoad);
        if (!close) continue;
        // Only rebuild missing road traffic. Live aircraft and boats keep their own recorded tracks.
        if (!vice_trail::road(vice_trail::vehicleType(look.model))) continue;
        Reborn r;
        r.track = &it->second, r.was = e, r.from = close->first, r.to = close->second;
        // Its engine ran or it was moving, so somebody drove it, seen or not.
        r.wantsDriver = look.driver || std::any_of(it->second.begin(), it->second.end(), [](const State& s) {
            return s.switches[0] != 0 || std::hypot(s.vel.x, s.vel.y) > kCarMoves;
        });
        // Resolve once, before any yielding spawn. Never make a moving empty
        // car if no observed driver model is available.
        r.driverModel = traffic_queue::driverModel(look.driver, r.wantsDriver, g_driverModels, g_reborn.size());
        if (r.wantsDriver && !r.driverModel) { ++g_noDriverModel; continue; }
        r.askedDriver = !r.wantsDriver;
        g_reborn.push_back(r);
    }
    std::sort(g_reborn.begin(), g_reborn.end(), [](const Reborn& a, const Reborn& b) { return a.to > b.to; });
}

// Those left behind make room for the next, if any: without a next they stay, on the road the player will take again.
void dropReborn(double cursor) {
    const double t = now();
    if (!g_carJobs.open(t)) return;
    size_t alive = g_kept.size(), next = 0;
    for (const Reborn& r : g_reborn) alive += !r.over && r.car.valid(), next += !r.over && !r.asked && r.carTry.ready(t) && traffic_request::due(r.from,r.to,cursor,kEarly);
    for (Reborn& r : g_reborn) {  // the farthest behind first
        if (r.over || !r.car.valid() || !next || alive + 8 <= kMostReborn || cursor >= r.from - kNotYet) continue;
        alive--;
        removeReborn(r);
    }
}

// On a script fiber of its own, as makeGhosts: the cars.
void makeCars() {
    for (;; WAIT(0)) {
        if (!g_rewinding) continue;
        const size_t alive = std::count_if(g_reborn.begin(), g_reborn.end(), [](const Reborn& r) { return !r.over && r.car.valid(); });
        const double t = now();
        if (!g_carJobs.open(t) || alive + g_kept.size() + g_carJobs.pending >= kMostReborn) continue;
        // Too late for one the rewind is about to leave: the next instead.
        const auto next = traffic_restore::best(g_reborn.begin(), g_reborn.end(), g_cursor, [t](const Reborn& r) { return !r.asked && !r.over && r.carTry.ready(t) && traffic_request::due(r.from,r.to,g_cursor,kEarly); });
        if (next == g_reborn.end()) continue;
        const size_t i = next - g_reborn.begin();
        next->asked = true;
        const auto its = g_looks.find(next->was);
        if (its == g_looks.end()) continue;
        const CarLook look = its->second;
        const Timeline::Track* const track = next->track;
        const unsigned round = g_ghostRound;
        const Vector3 at = track->back().pos;
        CarRequest job{look.model,Vector3{at.x, at.y, at.z - 40},track->back().rot.z,round,next->from};
        g_carJobs.begin(next->carTry);
        const auto result=traffic_request::run(job,g_carModels);
        const Vehicle made=job.made;
        const bool ok=result==traffic_request::End::ready || (result==traffic_request::End::legacy && job.match());
        if (round != g_ghostRound || !g_rewinding) {  // that rewind ended meanwhile
            if (ok) job.discard();
            continue;
        }
        g_carCounts.add(result);
        if (g_carJobs.finish(g_reborn[i].carTry, ok, now(), traffic_request::canRetry(result))) g_reborn[i].asked = false;
        if (!ok) continue;
        ENTITY::FREEZE_ENTITY_POSITION(made, TRUE);
        // Only hide the new, validated, empty car. It starts below the
        // road and must not be rendered until after its first placement.
        if (g_reborn[i].stage.begin()) {
            ENTITY::SET_ENTITY_VISIBLE(made, FALSE);
            ++g_traffic.staged;
        }
        world::dress(made, look.parts);
        if (round != g_ghostRound || !g_rewinding) {
            remove(made);
            continue;
        }
        g_reborn[i].car = made;
        Active a;
        a.e = made, a.track = track;
        a.live.isVehicle = a.live.reborn = a.live.frozen = true;
        a.live.arrival = i;
        a.live.phase = static_cast<unsigned>(g_active.size());
        readDamage(made, a.live.damage);
        a.live.dents = a.live.damage.body;
        g_active.insert(g_active.begin(), std::move(a));  // vehicles come first
    }
}

// And, on another one, who drives them.
void makeDrivers() {
    for (;; WAIT(0)) {
        if (!g_rewinding) continue;
        // Any car already spawned and still active needs its driver even if the cursor has almost reached r.from.
        const double t = now();
        if (!g_driverJobs.open(t)) continue;
        const auto next = std::find_if(g_reborn.begin(), g_reborn.end(), [t](const Reborn& r) {
            return r.car.valid() && r.driverModel && !r.askedDriver && !r.over && r.driverTry.ready(t);
        });
        if (next == g_reborn.end()) continue;
        const size_t i = next - g_reborn.begin();
        next->askedDriver = true;
        if (!ENTITY::DOES_ENTITY_EXIST(next->car) || VEHICLE::GET_PED_IN_VEHICLE_SEAT(next->car, -1).valid()) continue;
        const unsigned round = g_ghostRound;
        const Vector3 at = next->track->back().pos;
        Ped made{};
        const uint64_t model = next->driverModel;
        g_driverJobs.begin(next->driverTry);
        const bool ok = spawnPed(model, Vector3{at.x, at.y, at.z - 40}, 0, &made) && made.valid();
        if (round != g_ghostRound || !g_rewinding) {
            if (ok) remove(made);
            continue;
        }
        Reborn& item = g_reborn[i];
        if (g_driverJobs.finish(item.driverTry, ok, now()) && !item.over) item.askedDriver = false;
        if (!ok) continue;
        if (item.over || !ENTITY::DOES_ENTITY_EXIST(item.car) || VEHICLE::GET_PED_IN_VEHICLE_SEAT(item.car, -1).valid()) {
            remove(made);
            continue;
        }
        PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(made, TRUE);
        g_deaf.insert(made);
        if (item.stage.addDriver()) {
            ENTITY::SET_ENTITY_VISIBLE(made, FALSE);
            ++g_traffic.hiddenDrivers;
        }
        PED::SET_PED_INTO_VEHICLE(made, g_reborn[i].car, -1);
        g_reborn[i].driver = made;
    }
}

// The game goes on putting cars on the road during a rewind, and some came from out of reach: none of them was here then. Taken
// away, not hidden: each one hidden keeps a handle, and once those run low the mod no longer sees the next ones at all.
void removeStrangers(const Vector3& here) {
    static world::Near found[1024];
    static double looked = 0;
    VEHICLE::SET_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME(0);
    VEHICLE::SET_RANDOM_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME(0);
    VEHICLE::SET_PARKED_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME(0);
    if (now() - looked < 0.1 || g_cursor < g_began + kSettle) return;
    looked = now();
    const int count = world::around(VH_WORLD_VEHICLES, here, kRadius, found, 1024);
    for (int i = 0; i < count; i++) {
        const Entity e = found[i].e;
        if (g_timeline.last(e) || g_hung.count(e) || effect::owns(e) || world::railSpeed(e) || ENTITY::IS_ENTITY_A_MISSION_ENTITY(e) || seated(g_player, e)) continue;
        if (std::any_of(g_reborn.begin(),g_reborn.end(),[&](const Reborn& r){return !r.over && r.car==e;})) continue;
        withRiders(e, remove);
        g_strangers++;
    }
}

// Those the game brings during a rewind see the player's car come at them backwards: they notice nothing either.
std::vector<world::Near> g_newcomers;
void deafenNewcomers(const Vector3& here) {
    static world::Near found[1024];
    static double looked = 0;
    if (now() - looked < 0.2) return;
    looked = now();
    const int count = world::around(VH_WORLD_PEDS, here, kRadius, found, 1024);
    VoiceProbe sweep;
    for (int i = 0; i < count; i++) {
        const Entity e = found[i].e;
        if (e == g_player || effect::owns(e) || g_deaf.count(e) || g_pressSpeech.find(e) ||
            ENTITY::IS_ENTITY_A_MISSION_ENTITY(e) || PED::_GET_BLOCKING_OF_NON_TEMPORARY_EVENTS(e)) continue;
        if (sweep.protect(e, found[i].distSq <= speech_guard::reachSq, talkingOrListening)) continue;
        PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(e, TRUE);
        g_deaf.insert(e);
        g_newcomers.push_back(found[i]);
    }
}

void openTrace() {
    wchar_t path[MAX_PATH];
    if (!GetModuleFileNameW(g_module, path, MAX_PATH)) return;
    std::wstring file(path);
    file = file.substr(0, file.find_last_of(L"\\/") + 1) + L"Rewind-trace.txt";
    if (GetFileAttributesW(file.c_str()) == INVALID_FILE_ATTRIBUTES || _wfopen_s(&g_trace, file.c_str(), L"a")) return g_trace = nullptr, void();
    fprintf(g_trace, "REWIND %.3f\n", g_clock);
    for (const Active& a : g_active) {
        const Timeline::Track& t = *a.track;
        if (!a.live.isObject || std::none_of(t.begin(), t.end(), [&](const State& s) { return distance(s.pos, t.front().pos) > 0.3f || s.brokenParts != t.front().brokenParts || s.groups != t.front().groups; })) continue;
        fprintf(g_trace, "OBJECT %llx model %llx debris %d owner %llx born %d mount %d\n", a.e.b, static_cast<unsigned long long>(entityModelKey(a.e)), a.live.debris, a.live.owner.b, t.front().born, t.front().mount.on.valid());
        const State* last = nullptr;
        for (const State& s : t) {
            if (last && s.t - last->t < 0.5 && distance(last->pos, s.pos) < 0.02f && last->brokenParts == s.brokenParts && last->groups == s.groups) continue;
            fprintf(g_trace, " rec %.3f pos %.2f %.2f %.2f rot %.2f %.2f %.2f broken %d groups %d bones %d\n", s.t, s.pos.x, s.pos.y, s.pos.z, s.rot.x, s.rot.y, s.rot.z, s.brokenParts, s.groups, s.pose ? static_cast<int>(s.pose->bones.size()) : -1);
            last = &s;
        }
    }
}
void trace(const Active& a, double cursor, const char* what, const Vector3& p) {
    if (g_trace && a.live.isObject) fprintf(g_trace, " %s %llx %.3f pos %.2f %.2f %.2f seen %d repaired %d\n", what, a.e.b, cursor, p.x, p.y, p.z, ENTITY::IS_ENTITY_VISIBLE(a.e), a.live.repaired);
}

// Its piece is undone, so it is whole again, even if it was too far or too many to be followed itself.
void mendOwner(Entity owner, double cursor) {
    if (!owner.valid() || g_whole.count(owner) || !ENTITY::DOES_ENTITY_EXIST(owner) || ENTITY::IS_ENTITY_A_VEHICLE(owner) || pieceOut(owner, cursor)) return;
    mendObject(owner);
    g_whole.insert(owner);
    g_staticMended++;
    g_staticUnseen += !ENTITY::IS_ENTITY_VISIBLE(owner);
}

// ALL: the distant ones too, which otherwise take turns: moving hundreds of them costs the game as much as the mod.
void apply(double cursor, bool all = false) {
    const double start = now();
    g_cursor = cursor;
    dropReborn(cursor);
    static unsigned frame = 0;
    frame++;
    traffic_motion::Pass cadence;
    std::optional<Shot> camera;
    const std::optional<State> shown = g_timeline.at(g_player, cursor);
    // g_active is already ordered vehicles first, then objects/projectiles and peds, with only entities alive at startRewind.
    for (Active& a : g_active) {
        if (a.live.gone || a.live.mounted) continue;
        if (a.live.reborn && (a.live.arrival>=g_reborn.size() || g_reborn[a.live.arrival].over ||
                             !(g_reborn[a.live.arrival].car == a.e))) { a.live.gone=true; continue; }
        const bool staged = a.live.reborn && g_reborn[a.live.arrival].stage.hidden;
        if (!traffic_restore::due(frame,a.live.phase,a.live.every,all)) {
            // Preserve the full release pass, normal slots and the retry timing
            // of hidden arrivals. Only bring visible vehicle work forward.
            if (!a.live.isVehicle || !a.live.hasApplied || staged || a.live.hidden ||
                !cadence.extra(a.live.verifyHeight,a.live.hasApplied,a.live.lastPos.z,
                             *a.track,cursor,g_motion)) continue;
        }
        if (a.track->front().mount.on.valid() && cursor <= a.track->front().t && ENTITY::DOES_ENTITY_EXIST(a.e)) {
            remount(a, a.live);
            if (a.live.mounted) continue;
        }
        const std::optional<State> s = unborn(a, cursor) || (a.live.reborn && cursor > a.track->back().t) ? std::nullopt : Timeline::at(*a.track, cursor);
        if (!s) {
            // Not launched or torn off yet: hide and freeze it until release (when it is deleted).
            if (unborn(a, cursor)) {
                if (!ENTITY::DOES_ENTITY_EXIST(a.e)) {
                    a.live.gone = true;
                    continue;
                }
                freeze(a.e, a.live, true);
                if (a.live.debris) mendOwner(a.live.owner, cursor);
                if (!a.live.hidden) {
                    trace(a, cursor, "hide", a.live.lastPos);
                    ENTITY::SET_ENTITY_VISIBLE(a.e, FALSE);
                    a.live.hidden = true;
                }
            } else if (!a.live.hidden && notCome(a, cursor)) {
                withRiders(a.e, remove);  // the rewind only goes further back: it will not come any more
                a.live.gone = true;
                g_notCome++;
            }
            continue;
        }
        if (!ENTITY::DOES_ENTITY_EXIST(a.e)) {
            a.live.gone = true;
            continue;
        }
        const float d2 = shown && !a.live.isProjectile ? distSq(s->pos, shown->pos) : 0;
        const bool priority = a.e==g_player || a.live.isProjectile || (shown && a.e==shown->vehicle);
        a.live.every = g_work.stride(d2,priority,kPoseRadius,kThirdRadius);
        // A limp body that lay there then too: taken in hand it would lose its limpness, and jump when let go.
        if (!a.live.isVehicle && !a.live.isObject && !a.live.isProjectile && a.e!=g_player)
            a.live.pedReturn.observe(s->down,s->dead);
        if (s->down && !a.live.frozen && PED::IS_PED_RAGDOLL(a.e) && distance(s->lying, ENTITY::GET_ENTITY_COORDS(a.e, TRUE)) < kSamePlace) continue;
        if (a.live.isVehicle) {
            const unsigned steps = g_traffic.steps, drifts = g_traffic.mismatches;
            applyVehicle(a.e, *s, a.live, *a.track);
            const bool step = steps != g_traffic.steps, drift = drifts != g_traffic.mismatches;
            if (step || drift) {
                const bool hidden = staged || a.live.hidden;
                bool right = false;
                if (!hidden && !priority) {
                    if (!camera) camera=screenNow();
                    right=traffic_motion::aheadRight(*camera,s->pos);
                }
                traffic_motion::classify(g_motion,step,drift,hidden,priority,shown.has_value(),
                    d2<=kPoseRadius*kPoseRadius,frame-a.live.lastVehiclePass>1u,right);
            }
            a.live.lastVehiclePass=frame;
            if (a.live.reborn && g_reborn[a.live.arrival].stage.failed()) {
                removeReborn(g_reborn[a.live.arrival]);
                ++g_traffic.unplaced;
                a.live.gone=true;
                continue;
            }
        }
        else if (a.live.isObject) {
            // Where the last frame left it and where it goes now: apart means something else moves it.
            if (g_trace && a.live.hasApplied && distance(a.live.lastPos, s->pos) > 0.3f) trace(a, cursor, "from", ENTITY::GET_ENTITY_COORDS(a.e, TRUE)), trace(a, cursor, "to", s->pos);
            const bool whole = a.live.repaired;
            applyObject(a.e, *s, a.live, *a.track, cursor);
            if (a.live.repaired && !whole) trace(a, cursor, "mend", s->pos);
        }
        else applyPed(a.e, *s, a.live);
        if (a.e == g_player) showView(cursor, s->vehicle, s->pos);
        // A resurrection can rebuild attachments. Keep applying position, rotation and
        // health, but once upright let the game animate this NPC's own clothes and hair.
        if (s->pose && !a.live.pedReturn.ownPose(a.e==g_player,a.live.revived,*s))
            poses::hold(a.e, s->pose, 1);
    }
    const double actorMs = (now()-start)*1000;
    for (BrokenRef& br : g_brokenRefs) {
        if (!br.fixed && cursor <= br.t) {
            if (world::fixEntityByRef(br.ref)) g_staticMended++;
            else ++g_traffic.unavailableProps;
            br.fixed = true;
        }
    }
    const std::optional<State> seat = shown && shown->vehicle.valid() ? g_timeline.at(shown->vehicle, cursor) : std::nullopt;
    effect::frame(g_player, shown ? &*shown : nullptr, seat ? &*seat : nullptr, std::min(start - g_effectAt, 0.1));
    g_effectAt = start;
    poses::show();
    applyLoadout(cursor);
    if (const Moment* then = momentAt(cursor)) {
        goPolice(then->police);
        g_clothes = then->clothes;
        if (g_clothes) clothes::goTo(g_player, *g_clothes, now());
    }
    if (shown) removeStrangers(shown->pos), deafenNewcomers(shown->pos);
    drawBulletsAndGhosts(cursor);
    if (g_smoke) particles::rewindTo(cursor);
    explosions::rewind();
    Vector3 marks[32];
    for (int i = explosions::lit(cursor, marks, 32); i-- > 0;) {
        GRAPHICS::REMOVE_DECALS_IN_RANGE(marks[i], kScorch);
        putOut(marks[i]);
    }
    wipeMarks();
    CAM::STOP_GAMEPLAY_CAM_SHAKING(TRUE);
    undoEffects(cursor);
    EVENT::SUPPRESS_SHOCKING_EVENTS_NEXT_FRAME();  // a world running backwards scares nobody
    const double ms = (now() - start) * 1000;
    g_work.add(ms,actorMs,all);
    g_applyMs = g_applyMs * 0.9 + ms * 0.1;
    g_worstApplyMs = std::max(g_worstApplyMs, ms);
}

// The game can't make a body limp again in the middle of a fall: it would stand up at once. So when a ped is genuinely
// down on the ground (or dead) at release, replay the rest of the fall. If they are still mostly upright mid-stumble,
// leave them live so releasing stops the animation right there instead of forcing a full fall and get-up.
void keepFalls(const std::vector<std::pair<Active*, State>>& there, double cursor) {
    for (const auto& [a, s] : there) {
        const Entity& e = a->e;
        if (!s.down || s.flying || s.freeFall || s.parachute >= 0 || s.vehicle.valid() || !ENTITY::DOES_ENTITY_EXIST(e) || PED::IS_PED_RAGDOLL(e)) continue;
        const float drop = s.pos.z - s.lying.z;
        if (!s.dead && drop < kKeepFallDrop) continue;  // still mostly upright: let live AI resume smoothly here
        State first = s;
        first.t = cursor;
        g_falls.add(e, first);
        double up = 0;
        for (const State& next : *a->track) {
            if (next.t <= cursor) continue;
            if (next.vehicle.valid() || (up > 0 && (next.down || next.t > up + kUpSeconds))) break;
            if (!next.down && up == 0) up = next.t;
            g_falls.add(e, next);
            if (next.dead && distance(next.pos, a->track->back().pos) < kSamePlace) break;  // come to rest
        }
        ENTITY::FREEZE_ENTITY_POSITION(e, TRUE);
        if (e != g_player) ENTITY::SET_ENTITY_COLLISION(e, FALSE, FALSE, FALSE);  // a frozen body is a wall: a car would stop dead on it, or be pushed under the road
    }
}

void endFall(const Entity& e) {
    ENTITY::FREEZE_ENTITY_POSITION(e, FALSE);
    if (e != g_player) ENTITY::SET_ENTITY_COLLISION(e, TRUE, FALSE, FALSE);
}

void playFalls() {
    std::vector<Entity> over;
    const Vehicle car = g_falls.tracks().empty() ? Vehicle{} : PED::GET_VEHICLE_PED_IS_USING(g_player, FALSE);
    const Vector3 carAt = car.valid() ? ENTITY::GET_ENTITY_COORDS(car, TRUE) : Vector3{};
    const float reach = car.valid() ? kCarReach + ENTITY::GET_ENTITY_SPEED(car) * kCarAhead : 0;
    for (const auto& [e, track] : g_falls.tracks()) {
        const State& end = track.back();
        const bool there = ENTITY::DOES_ENTITY_EXIST(e);
        const std::optional<State> s = there && g_clock < end.t ? Timeline::at(track, g_clock) : std::nullopt;
        // The body can't be hit meanwhile (see keepFalls): once the player's car has been away from it, it is let go before the car is back on it.
        const bool close = s && e != g_player && car.valid() && distance(carAt, s->pos) < reach;
        if (!close) g_apart.insert(e);
        // If the player hits a living ped during the fall hand-off, release them immediately so they aren't stuck on rails.
        const bool interrupted = s && e != g_player && ((close && g_apart.count(e)) || (!s->dead && ENTITY::GET_ENTITY_HEALTH(e) < s->health - 2));
        if (!s || interrupted) {
            over.push_back(e);
            if (!there) continue;
            endFall(e);
            const double seconds = interrupted ? kEaseSeconds : (end.down && !end.dead ? kSlowEase : kEaseSeconds);
            const std::shared_ptr<const Pose>& pose = (interrupted && s->pose) ? s->pose : end.pose;
            if (pose) g_easing[e] = {pose, seconds, seconds};
            continue;
        }
        if (s->dead && e != g_player && !ENTITY::IS_ENTITY_DEAD(e)) ENTITY::SET_ENTITY_HEALTH(e, 0, Entity{}, FALSE, FALSE);
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(e, s->pos, FALSE, FALSE, FALSE, 0.0f);
        ENTITY::SET_ENTITY_ROTATION(e, s->rot, 2, TRUE);
        poses::hold(e, s->pose, 1);
    }
    for (const Entity& e : over) g_falls.forget(e), g_apart.erase(e);
}

void stopFalls() {
    for (const auto& [e, track] : g_falls.tracks())
        if (ENTITY::DOES_ENTITY_EXIST(e)) endFall(e);
    g_falls.clear();
    g_apart.clear();
}

void clearGhosts() {
    for (GhostProj& g : g_ghosts) {
        if (!g.obj.valid() || !ENTITY::DOES_ENTITY_EXIST(g.obj)) continue;
        Entity e = g.obj;
        ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&e));
    }
    g_ghosts.clear();
    g_ghostRound++;
    g_strangers = g_notCome = 0;
}

// On a script fiber of its own: each object takes the game several frames, and the rewind must not wait for them.
void makeGhosts() {
    for (;; WAIT(0)) {
        for (size_t i = 0; i < g_ghosts.size(); i++) {
            if (g_ghosts[i].asked) continue;
            g_ghosts[i].asked = true;
            const unsigned round = g_ghostRound;
            const State& last = g_ghosts[i].track->back();
            Object obj{};
            const bool made = spawnObject(last.modelKey, last.pos, &obj) && obj.valid();
            if (made) {
                ENTITY::SET_ENTITY_COLLISION(obj, FALSE, FALSE, FALSE);
                ENTITY::FREEZE_ENTITY_POSITION(obj, TRUE);
                ENTITY::SET_ENTITY_VISIBLE(obj, FALSE);
            }
            if (round != g_ghostRound) {  // that rewind ended meanwhile
                Entity e = obj;
                if (made) ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&e));
                break;
            }
            g_ghosts[i].obj = obj, g_ghosts[i].failed = !made;
        }
    }
}

// Also runs when the plugin is unloaded in the middle of a rewind, so nobody stays frozen.
void letGo(double backSeconds = -1.0) {
    stopFalls();
    clearGhosts();
    const auto reversed = audio::stopRewind(backSeconds);
    if (!g_rewinding) return;
    if (backSeconds >= 0.0) g_viceAir.finish(backSeconds);
    else g_viceAir.cancel();
    char report[192];
    snprintf(report, sizeof(report),
             "Rewind: reverse audio %s, hook %s, %llu calls, %llu/%llu channel-frames pulled/requested",
             backSeconds >= 0.0 ? "finish" : "cancel", g_audio ? "on" : "OFF",
             reversed.calls, reversed.pulled, reversed.requested);
    logLine(report);
    snprintf(report,sizeof(report),"Rewind: reverse audio boundary, held %llu, missing %llu channel-frames",
             reversed.held,reversed.requested-reversed.pulled-reversed.held);
    logLine(report);
    g_rewinding = false, world::swapStandInsAtOnce(false);
    effect::end();
    giveViewBack();
    for (Active& a : g_active) {
        if (a.live.gone || !ENTITY::DOES_ENTITY_EXIST(a.e)) continue;
        if (a.live.hidden) {
            ENTITY::SET_ENTITY_VISIBLE(a.e, TRUE);
            a.live.hidden = false;
        }
        if (a.live.lit) world::setLights(a.e, world::lightsOn(a.e), false);
        if (!a.live.gameFrozen) freeze(a.e, a.live, false);  // a mission may have frozen it
    }
    for (Reborn& r : g_reborn) if (!r.over) removeReborn(r);  // those finishRewind did not keep
    g_reborn.clear();
    poses::show();  // nothing held
    particles::resume();
    g_undone = explosions::resume(g_cursor);
    if (g_player.valid() && ENTITY::DOES_ENTITY_EXIST(g_player))
        ENTITY::SET_ENTITY_INVINCIBLE(g_player, FALSE);
    poses::clothTime(1);
    MISC::SET_TIME_SCALE(1.0f);
}

// In a crowd the distant ones were last looked at a moment ago: without a look at where they are now, they would jump back there.
int lookOnceMore() {
    int looked = 0;
    const Vector3 here = ENTITY::GET_ENTITY_COORDS(g_player, TRUE);
    for (const auto& [e, track] : g_timeline.tracks()) {
        const State& last = track.back();
        // Vehicles however long ago: they may have driven out of reach, and drive back from where they are.
        if (last.isProjectile || last.t >= g_clock || (!last.isVehicle && g_clock - last.t > kGone) || g_hung.count(e) || !ENTITY::DOES_ENTITY_EXIST(e)) continue;
        const Vector3 at = ENTITY::GET_ENTITY_COORDS(e, TRUE);
        if (last.isObject && distance(last.pos, at) < 0.01f) continue;
        const float d2 = distSq(at, here);
        g_timeline.add(e, read(e, last.isVehicle ? VH_WORLD_VEHICLES : last.isObject ? VH_WORLD_OBJECTS : VH_WORLD_PEDS, d2, d2 > kCloseRadius * kCloseRadius));
        looked++;
    }
    return looked;
}

void startRewind() {
    seatFollow.clear();
    const double began = now();
    const int looked = lookOnceMore();
    const double seen = now();
    effect::begin();
    g_whole.clear();
    g_putOut.clear();
    g_active.clear();
    g_staticMended = g_staticUnseen = 0;
    for (BrokenRef& br : g_brokenRefs) br.fixed = false;
    clearGhosts();
    stopFalls();
    g_easing.clear();
    g_policeUntil = 0;
    endCalm();
    g_watchUntil = g_wipeUntil = 0;
    police::forget();
    clothes::forget();
    g_push.clear();
    g_starts.clear();
    vice_recovery::begin();
    g_rewinding = true;
    world::swapStandInsAtOnce(true);
    g_viceAir.start();
    g_atStart=false;
    g_work={};
    g_traffic={};
    g_motion={};
    g_checkVoicesAt=-1;
    g_speechCheck={};
    g_pressSpeech=g_speechHistory.at(g_clock);
    if(g_pressSpeech.time!=g_clock){
        // Refresh only on this edge if the regular sampler did not run this tick.
        g_pressSpeech={};
        g_pressSpeech.time=g_clock;
        voiceFlags(g_pressSpeech);
    }
    audio::startRewind(g_clock-oldest());
    g_applyMs = g_worstApplyMs = 0;
    g_projUndone = 0;
    g_bulletsDrawn = 0;
    g_worstJump = 0;
    g_effectsUndone = g_marksUndone = g_burnsUndone = 0;
    world::rememberMarks(g_clock);
    const State* me = g_timeline.last(g_player);
    const Vector3 here = me ? me->pos : ENTITY::GET_ENTITY_COORDS(g_player, TRUE);
    g_seatNow = me ? me->vehicle : Entity{};
    ENTITY::SET_ENTITY_INVINCIBLE(g_player, TRUE);
    int peds = 0, vehicles = 0, vehiclesGone = 0, posed = 0, objects = 0, pedsInGame = 0, vehiclesInGame = 0, most = 0;
    int pedsGone=0, objectsGone=0;
    // Collect exploded projectiles (up to 8 most recent) so we can respawn real 3D props for their reverse flight.
    struct DeadProj { const Timeline::Track* track; double tEnd; };
    std::vector<DeadProj> deadProjs;
    double carsListed = 0;
    g_active.reserve(g_timeline.tracks().size());
    // Build a flat list of currently existing entities (vehicles first so peds find their car in place).
    for (const bool wantVehicles : {true, false}) {
        for (const auto& [e, track] : g_timeline.tracks()) {
            const State& back = track.back();
            if (back.isVehicle != wantVehicles) continue;
            (back.isObject ? objects : back.isVehicle ? vehicles : peds)++;
            posed += back.pose != nullptr;
            const bool fresh = back.t == g_clock;  // read in this very frame, by lookOnceMore
            if (!fresh && !ENTITY::DOES_ENTITY_EXIST(e)) {
                vehiclesGone += back.isVehicle;
                pedsGone += !back.isVehicle && !back.isObject;
                objectsGone += back.isObject;
                if (back.isProjectile && back.modelKey != 0) deadProjs.push_back({&track, back.t});
                continue;
            }
            Active a;
            a.e = e;
            a.track = &track;
            a.live.isVehicle = back.isVehicle;
            a.live.isObject = back.isObject;
            a.live.isProjectile = back.isProjectile;
            a.live.gameFrozen = ENTITY::_IS_ENTITY_FROZEN(e);
            a.live.damage.dead = fresh ? back.dead : ENTITY::IS_ENTITY_DEAD(e) != 0;
            if (back.isVehicle) {
                const bool known = fresh && distSq(back.pos, here) > kCloseRadius * kCloseRadius;
                if (known) a.live.damage = back;
                else readDamage(e, a.live.damage);
                a.live.dents = a.live.damage.body;
                for (int i = 0; i < kDoors && !known; i++) a.live.damage.door[i] = VEHICLE::GET_VEHICLE_DOOR_ANGLE_RATIO(e, i);
            } else if (back.isObject) {
                a.live.damage.brokenParts = readObjectBroken(e), a.live.damage.groups = world::objectGroups(e);
                if (!back.isProjectile && track.front().isFragment) {
                    a.live.debris = true;
                    a.live.owner = track.front().owner;
                }
            }
            // Or they see the player's car come at them all through the rewind, and jump aside when it ends.
            if (!back.isVehicle && !back.isObject && e != g_player) {
                a.live.pedReturn.observe(back.down,back.dead);
                if (g_pressSpeech.find(e) || ENTITY::IS_ENTITY_A_MISSION_ENTITY(e)) {
                    releaseOurBlock(e);  // a fast second press can overlap the previous cooldown
                } else if (!PED::_GET_BLOCKING_OF_NON_TEMPORARY_EVENTS(e)) {
                    PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(e, TRUE);
                    g_deaf.insert(e);
                }
            }
            a.live.phase = static_cast<unsigned>(g_active.size());
            g_active.push_back(std::move(a));
        }
        if (wantVehicles) carsListed = now();
    }
    const double listed = now();
    // Vice Air offline preview. A second activation can assert in ViceHook while
    // enumerating all world objects. Preserve the exact owner/fragment pairs
    // above, and leave ambiguous new objects alone instead of guessing.
    logLine("Rewind: exact debris only, full object scan disabled");
    g_cursor = g_clock;
    giveBack(kKeepLess);
    findReborn();
    const double sorted = now();
    if (!deadProjs.empty()) {
        std::sort(deadProjs.begin(), deadProjs.end(), [](const DeadProj& a, const DeadProj& b) { return a.tEnd > b.tEnd; });
        const size_t limit = std::min<size_t>(deadProjs.size(), 8);
        for (size_t i = 0; i < limit; i++) g_ghosts.push_back({Entity{}, deadProjs[i].track});  // made by makeGhosts
    }
    poolCapacity(VH_WORLD_PEDS, &pedsInGame, &most);
    poolCapacity(VH_WORLD_VEHICLES, &vehiclesInGame, &most);
    int late = 0;  // around, but not looked at lately: they will not go back
    for (const Around& a : g_around) {
        const State* last = a.kind == VH_WORLD_OBJECTS ? nullptr : g_timeline.last(a.e);
        late += a.kind != VH_WORLD_OBJECTS && (!last || g_clock - last->t > kGone) && ENTITY::DOES_ENTITY_EXIST(a.e);
    }
    int hpUsed = 0, hpCap = 0;
    char hpText[48];
    if (world::handlePool(&hpUsed, &hpCap)) snprintf(hpText, sizeof(hpText), "%d/%d (+%d made)", hpUsed, hpCap, world::handlesMade());
    else snprintf(hpText, sizeof(hpText), "%d made", world::handlesMade());
    char line[320];
    snprintf(line, sizeof(line), "Rewind: start, %.1f s recorded, %zu live (%d ped tracks, %d peds loaded, %d car tracks, %d vehicles loaded, %d object tracks, %d poses, %d missed), handles %s, recording %.2f ms (worst %.2f)",
             g_clock - oldest(), g_active.size(), peds, pedsInGame, vehicles, vehiclesInGame, objects, posed, late, hpText, g_sampleMs, g_worstMs);
    g_worstMs = 0;
    logLine(line);
    snprintf(line,sizeof(line),"Rewind: recorded entities no longer loaded at press - cars %d, peds %d, objects %d (history counts, not all due)",vehiclesGone,pedsGone,objectsGone);
    logLine(line);
    openTrace();
    const double done = now();
    snprintf(line, sizeof(line), "Rewind: start took %.1f ms (last look at %d: %.1f, list %.1f of which cars %.1f, pieces %.1f, rest %.1f), %zu projectiles to make, %d vehicles taken away by the game since, %zu of them near the road",
             (done - began) * 1000, looked, (seen - began) * 1000, (listed - seen) * 1000, (carsListed - seen) * 1000, (sorted - listed) * 1000, (done - sorted) * 1000, g_ghosts.size(), vehiclesGone, g_reborn.size());
    logLine(line);
}

int g_forgot = 0;  // reactions taken away without a task to give back

int g_forgave = 0;

// A quarrel with the player is kept apart from the tasks: with those alone taken away, they get angry again seconds later.
bool forgive(const Ped& e) {
    if (!PED::_GET_IS_PED_IN_DISPUTE_WITH_PED(e, g_player)) return false;
    vh::invoke<void>(0xD26887942AEDDDC6ull, e);  // no name known: ends the interaction the ped is in
    g_forgave++;
    return true;
}

// A ped goes on with what it was doing at S, unless it still is. TRUE: it was given that back.
bool resume(const Active& a, const State& s, double cursor) {
    if (g_falls.last(a.e)) return false;
    if (s.vehicle.valid() && !ENTITY::DOES_ENTITY_EXIST(s.vehicle)) return false;
    // Nobody drags them out any more, but their half of it would play on alone.
    if (s.jacked || a.track->back().jacked) {
        TASK::CLEAR_PED_TASKS_IMMEDIATELY(a.e, FALSE, FALSE);
        if (s.vehicle.valid() && ENTITY::DOES_ENTITY_EXIST(s.vehicle) && availableSeat(a.e, s.vehicle, s.seat))
            PED::SET_PED_INTO_VEHICLE(a.e, s.vehicle, s.seat);
        logLine("Rewind: a ped no longer dragged out of their car");
        if (s.jacked) return false;  // what they did then was being dragged out
    }
    const tasks::Doing now_ = tasks::read(a.e, nullptr, false);
    bool moving = false;
    float speed = 0;
    if (s.vehicle.valid()) {
        const auto car = g_timeline.at(s.vehicle, cursor);
        if (car && !car->rails) speed = std::hypot(car->vel.x, car->vel.y);
        moving = speed > kCarMoves;
        if (moving && s.seat == -1) VEHICLE::SET_VEHICLE_ENGINE_ON(s.vehicle, TRUE, TRUE, FALSE);
    }
    if (!a.live.revived && !PED::IS_PED_HUMAN(a.e)) return false;  // a fish given its own task back stops swimming
    // The same task may have moved on since (e.g., bumped on foot, parked, got out): check both main task and sub-task chain.
    const bool forgiven = !s.cross && forgive(a.e);  // the reaction itself may be older than the quarrel: a honk, then the crash
    const bool reacts = now_.slot >= 0 && now_.slot < 3 && (forgiven || !tasks::same(now_, s.doing));
    if (!a.live.revived && !s.doing.copy) {  // no room to keep what they did: at least they forget what had not happened
        if (reacts) TASK::CLEAR_PED_TASKS(a.e, TRUE, FALSE), g_forgot++;
        return false;
    }
    if (!a.live.revived && !forgiven && tasks::same(now_, s.doing) && now_.chain == s.doing.chain) return false;
    // What it reacts to now (main event or secondary look-at/flinch) had not happened then.
    if (now_.slot >= 0 && now_.slot < 3) TASK::CLEAR_PED_TASKS(a.e, TRUE, FALSE);
    TASK::CLEAR_PED_SECONDARY_TASK(a.e);
    const bool given = tasks::give(a.e, s.doing);
    if (!given && a.live.revived) {
        if (!s.vehicle.valid()) TASK::TASK_WANDER_STANDARD(a.e, 10.0f, 10);
        else if (s.seat == -1) TASK::TASK_VEHICLE_DRIVE_WANDER(a.e, s.vehicle, 15.0f, kDriveStyle, FALSE);
    }
    return given;
}

std::string told(const std::shared_ptr<const police::Known>& k) {
    if (!k) return "?";
    int red = 0;
    for (const police::Record& r : k->records) red = std::max(red, police::level(r));
    return std::to_string(k->stars) + " stars, searched " + std::to_string(red) + (k->inSight ? ", in sight" : "");
}

// Which things stay broken though a piece of them was undone, by model: tells what the repair does not reach.
void tellUnmended(const std::vector<Entity>& undone) {
    std::set<Entity, EntityOrder> told;
    for (const Active& a : g_active) {
        const Entity& owner = a.live.owner;
        if (!a.live.debris || std::find(undone.begin(), undone.end(), a.e) == undone.end()) continue;
        if (owner.valid() && (g_whole.count(owner) || !told.insert(owner).second)) continue;
        const bool there = owner.valid() && ENTITY::DOES_ENTITY_EXIST(owner);
        char line[128];
        snprintf(line, sizeof(line), "Rewind: a piece undone, its owner not mended: %s, model %llx, broken %d", owner.valid() ? there ? "there" : "gone" : "of the map (maybe mended, see the count)",
                 there ? static_cast<unsigned long long>(entityModelKey(owner)) : 0ull, there ? world::objectBrokenCount(owner) : -1);
        logLine(line);
    }
}

bool still(const State& s) { return std::hypot(s.vel.x, s.vel.y, s.vel.z) < 0.05f; }

bool sceneBlocked();
void forgetHistory();
vice_recovery::Boundary playerBoundary(Ped p){
    using B=vice_recovery::Boundary;
    if(!p.valid() || !ENTITY::DOES_ENTITY_EXIST(p))return B::lost;
    if(ENTITY::IS_ENTITY_DEAD(p))return B::dead;
    if(CAM::IS_SCREEN_FADED_OUT() || CAM::IS_SCREEN_FADING_OUT())return B::fading;
    return B::clear;
}
bool playerUnavailable(Ped p){return playerBoundary(p)!=vice_recovery::Boundary::clear;}
void finishRewind(double cursor) {
    va_support::note(va_support::Event::release,static_cast<unsigned>(std::clamp(g_clock-cursor,0.,16.)*1000.0+.5));
    std::vector<std::pair<Active*, State>> there;
    std::vector<Entity> removeProj;
    int mounted = 0, doors = 0, sent = 0, notYet = 0;
    there.reserve(g_active.size());
    const Vector3 here = ENTITY::GET_ENTITY_COORDS(g_player, TRUE);
    std::vector<Reborn> kept;
    int lost = 0;  // cars the game took away during the rewind, that should be close by now
    const size_t wanted = g_reborn.size();
    const size_t madeCars = std::count_if(g_reborn.begin(), g_reborn.end(), [](const Reborn& r) { return r.car.valid(); });
    const size_t madeDrivers = std::count_if(g_reborn.begin(), g_reborn.end(), [](const Reborn& r) { return r.driver.valid(); });
    const size_t driven = std::count_if(g_reborn.begin(), g_reborn.end(), [](const Reborn& r) { return r.car.valid() && r.wantsDriver; });
    for (Active& a : g_active) {
        if (a.live.mounted) mounted++;
        if (a.live.isVehicle && !a.live.reborn && !ENTITY::DOES_ENTITY_EXIST(a.e))
            if (const auto s = Timeline::at(*a.track, cursor)) lost += distance(s->pos, here) < kRoad;
        if (a.live.gone || a.live.mounted) continue;
        if (unborn(a, cursor)) {
            removeProj.push_back(a.e);
            continue;
        }
        if (a.live.reborn) {
            if (a.live.arrival >= g_reborn.size() || !ENTITY::DOES_ENTITY_EXIST(a.e)) continue;
            auto* r=&g_reborn[a.live.arrival];
            if (!(r->car == a.e)) continue;
            auto s = Timeline::at(*a.track, cursor);
            if (!s && cursor < a.track->front().t) s = a.track->front();  // up the road, where it was first seen
            // Never leave an empty car blocking traffic if its driver didn't finish spawning in time.
            if (r->over || !s || cursor > a.track->back().t || (r->wantsDriver &&
                    (!r->driver.valid() || !ENTITY::DOES_ENTITY_EXIST(r->driver) ||
                     !(VEHICLE::GET_PED_IN_VEHICLE_SEAT(a.e,-1)==r->driver)))) continue;
            // If spawned after cursor passed front().t, it is still staged 40 m underground: place it before thawing.
            if (!a.live.hasApplied) applyVehicle(a.e, *s, a.live, *a.track);
            if (r->stage.hidden) {
                if (!traffic_restore::Stage::atTarget(distSq(ENTITY::GET_ENTITY_COORDS(a.e, TRUE),s->pos))) {
                    ++g_traffic.unplaced;
                    continue;  // cleanup removes unplaced pairs before normal traffic resumes
                }
                revealArrival(*r);
            }
            r->over = true;  // it stays
            kept.push_back(*r);
            there.push_back({&a, std::move(*s)});
            continue;
        }
        if (auto s = Timeline::at(*a.track, cursor)) there.push_back({&a, std::move(*s)});
    }
    // Two cars in one another fly off: one made again gives way.
    int inTheWay = 0, handles = 0, mostHandles = 0;
    for (auto it = kept.begin(); it != kept.end();) {
        const auto mine = std::find_if(there.begin(), there.end(), [&](const auto& t) { return t.first->e == it->car; });
        const bool taken = mine != there.end() && std::any_of(there.begin(), there.end(), [&](const auto& t) { return t.first != mine->first && t.second.isVehicle && !g_hung.count(t.first->e) && distance(t.second.pos, mine->second.pos) < 2.0f; });
        if (!taken) {
            ++it;
            continue;
        }
        removeReborn(*it);
        there.erase(mine);
        it = kept.erase(it);
        inTheWay++;
    }
    world::handlePool(&handles, &mostHandles);
    char cars[260];
    snprintf(cars, sizeof(cars), "Rewind: cars that were not there then, taken away: %d recorded later, %d never recorded; %d in the way of one made again; handles %d/%d", g_notCome, g_strangers, inTheWay, handles, mostHandles);
    notYet = g_notCome;
    logLine(cars);
    snprintf(cars, sizeof(cars), "Rewind: cars made again: %zu of %zu, %zu drivers of %zu, %zu stay", madeCars, wanted, madeDrivers, driven, kept.size());
    logLine(cars);
    snprintf(cars, sizeof(cars), "Rewind: traffic failed/retried/recovered/pending cars %u/%u/%u/%u drivers %u/%u/%u/%u, no driver model %u",
        g_carJobs.failures, g_carJobs.retries, g_carJobs.recovered, g_carJobs.pending,
        g_driverJobs.failures, g_driverJobs.retries, g_driverJobs.recovered, g_driverJobs.pending, g_noDriverModel);
    logLine(cars);
    const auto untouched=std::count_if(g_reborn.begin(),g_reborn.end(),[](const Reborn& item){
        return !item.asked && !item.carTry.after && !item.car.valid() && !item.over;
    });
    snprintf(cars,sizeof(cars),"Rewind: arrivals staged %u, shown %u, drivers staged %u, placement failed %u, untried %zu, failure budget %u/%u, unconfirmed object repairs %u",
        g_traffic.staged,g_traffic.placed,g_traffic.hiddenDrivers,g_traffic.unplaced,static_cast<size_t>(untouched),g_carJobs.failures,g_carJobs.limit(),g_traffic.unavailableProps);
    logLine(cars);
    snprintf(cars,sizeof(cars),"Rewind: height checks %u, drift over 15 cm %u, max drift %.2f m, reanchored %u, target steps over 50 cm %u, max step %.2f m, full repairs %u",
        g_traffic.checked,g_traffic.mismatches,g_traffic.maxError,g_traffic.reanchored,g_traffic.steps,g_traffic.maxStep,g_traffic.repairs);
    logLine(cars);
    snprintf(cars,sizeof(cars),"Rewind: traffic cadence checks advanced %u, deferred %u, intermediate updates %u, path lookups %u",
             g_motion.earlyChecks,g_motion.waiting,g_motion.intermediate,g_motion.sampled);
    logLine(cars);
    snprintf(cars,sizeof(cars),"Rewind: height steps near %u, far %u, unknown %u, player %u, hidden %u, traffic after gap %u, camera front-right steps %u, drift %u",
             g_motion.nearSteps,g_motion.distantSteps,g_motion.unknownSteps,g_motion.playerSteps,
             g_motion.hiddenSteps,g_motion.afterGap,g_motion.rightSteps,g_motion.rightDrift);
    logLine(cars);
    const auto& c=g_carCounts;
    snprintf(cars,sizeof(cars),"Rewind: car requests exact %u, legacy attempts %u, model timeout %u, refused %u, failed %u, unknown %u, invalid %u, expired %u",
             c.exact,c.legacy,c.model,c.refused,c.failed,c.unknown,c.invalid,c.expired);
    logLine(cars);
    const int ghosts = static_cast<int>(g_ghosts.size());
    int ghostsSpawned = 0;
    for (const GhostProj& g : g_ghosts) if (g.obj.valid()) ghostsSpawned++;
    // What stood still goes on standing until something touches it: woken up, a post torn out of the ground would fall.
    for (const auto& [a, s] : there)
        if (s.isObject && ENTITY::DOES_ENTITY_EXIST(a->e)) OBJECT::SET_ACTIVATE_OBJECT_PHYSICS_AS_SOON_AS_IT_IS_UNFROZEN(a->e, !still(s));
    g_marksUndone += world::undoMarks(cursor), g_burnsUndone += world::undoBurns(cursor);
    const auto voiceWindow=g_voices.read(cursor,g_clock);
    char voiceReport[128];
    snprintf(voiceReport,sizeof(voiceReport),
        "Rewind: voice flags at start %u, target %d, crossed %u",
        voiceWindow.start,voiceWindow.targetKnown ? static_cast<int>(voiceWindow.target) : -1,voiceWindow.crossed);
    logLine(voiceReport);
    if(lost)va_support::note(va_support::Event::miss,static_cast<unsigned>(lost));
    if(g_traffic.steps)va_support::note(va_support::Event::steps,g_traffic.steps);
    letGo(g_clock - cursor);  // Same duration as Tenet's end log. Release before the first WAIT.
    WAIT(0);  // a frozen entity takes no speed: let the game thaw them first
    const bool protectedScene=sceneBlocked();
    const bool changed=!protectedScene && (PLAYER::PLAYER_PED_ID()!=g_player || playerUnavailable(g_player));
    if (protectedScene || changed) {  // The player or scene may have changed during WAIT.
        if(changed){
            g_sceneGuard.requireRelease();
            logLine("Rewind: player unavailable after release, skipping remaining restore");
        }
        for (const Reborn& r : kept) g_kept.emplace_back(r.car, r.driver);
        if (!g_kept.empty()) giveBack(0);
        if(changed) {
            forgetHistory();
            hearAgain();
            g_player={};
        }
        return;
    }
    EVENT::REMOVE_ALL_SHOCKING_EVENTS(FALSE);  // an undone explosion would still scare people now
    for (const Vector3& at : g_putOut) FIRE::STOP_FIRE_IN_RANGE(at, kFire);
    for (Entity e : removeProj) {
        if (!ENTITY::DOES_ENTITY_EXIST(e)) continue;
        remove(e);
        g_projUndone++;
    }
    applyLoadout(cursor);
    while (g_loadout.size() > 1 && g_loadout.back().t > cursor) g_loadout.pop_back();
    while (!g_bullets.empty() && g_bullets.back().tStart > cursor) g_bullets.pop_back();
    for (BulletTrack& b : g_bullets) b.decalCleared = false;
    int relit = 0, unseen = 0, mended = 0, switched = 0, revived = 0, stillDead = 0, fixed = 0, stillWrecked = 0, unseated = 0, objects = 0;
    unsigned walkers = 0, raised = 0, sampled = 0, changedLayout = 0, changedParts = 0;
    g_easing.clear();
    keepFalls(there, cursor);
    g_speechCheck.begin(g_speechHistory.at(cursor));
    VoiceProbe releaseProbe;
    seatFollow.clear();
    seatReport = {};
    seatFreeRoam = vice_recovery::freeRoam();
    const Vehicle releaseCar = PED::GET_VEHICLE_PED_IS_USING(g_player, FALSE);
    for (const auto& [a, s] : there) {
        const Entity& e = a->e;
        const Live& live = a->live;
        if (!ENTITY::DOES_ENTITY_EXIST(e)) continue;
        const bool dead = ENTITY::IS_ENTITY_DEAD(e);
        // Never register easing on top of a ped actively driven by g_falls (they would fight over the skeleton).
        if (live.pedReturn.ownPose(e==g_player,live.revived,s) && !dead) {
            ++walkers;
            if (live.revived) ++raised;
            // Aggregate evidence only. Parts can differ because of distance or props
            // too, so this is not a test for any specific garment or visual defect.
            if (walkers<=6 && s.pose) {
                const auto present=poses::read(e);
                if (present) {
                    ++sampled;
                    if (s.pose->layout!=present->layout) ++changedLayout;
                    if (s.pose->partsHash!=present->partsHash) ++changedParts;
                }
            }
        } else if (s.pose && !g_falls.last(e)) g_easing[e] = {s.pose, kEaseSeconds, kEaseSeconds};
        if (s.isObject) {
            objects++;
            mended += live.repaired;
            unseen += live.repaired && !ENTITY::IS_ENTITY_VISIBLE(e);
        } else if (s.isVehicle) {
            if (s.rails) setRailSpeed(e, s.railSpeed);
            if (s.wheelCount > 0) world::writeWheels(e, s.wheels, s.wheelCount, true);
            doors += putDoors(e, s, nullptr);
            if (live.repaired && !s.dead) {
                FIRE::STOP_ENTITY_FIRE(e, TRUE, TRUE);
                FIRE::STOP_FIRE_IN_RANGE(s.pos, 5.0f);
                if (VEHICLE::GET_VEHICLE_ENGINE_HEALTH(e) < s.engine) VEHICLE::SET_VEHICLE_ENGINE_HEALTH(e, s.engine);
                if (VEHICLE::GET_VEHICLE_PETROL_TANK_HEALTH(e) < s.tank) VEHICLE::SET_VEHICLE_PETROL_TANK_HEALTH(e, s.tank);
                if (VEHICLE::GET_VEHICLE_BODY_HEALTH(e) < s.body) VEHICLE::SET_VEHICLE_BODY_HEALTH(e, s.body);
            }
            if (!s.dead && s.switches[0] && (live.repaired || !world::engineOn(e))) {
                g_noStart |= world::mendEngine(e, s.fuel);
                g_starts.push_back({e, s.fuel, 0});
            }
            for (int i = 0; i < kSwitches; i++) {
                if (i == kLights || s.dead || kSwitch[i].read(e) == s.switches[i]) continue;
                kSwitch[i].write(e, s.switches[i]);
                switched++;
            }
            if (live.lit) world::setLights(e, s.switches[kLights], false), relit += s.switches[kLights] != 0;
            if (live.repaired) (dead && !s.dead ? stillWrecked : fixed)++;
        } else if (!s.dead && !dead) {
            if (ENTITY::GET_ENTITY_HEALTH(e) < s.health) heal(e, s.health);
            const int curPara = e == g_player ? PED::GET_PED_PARACHUTE_STATE(e) : -1;
            if (s.flying) {
                // Keep airborne birds flying instead of dropping like stones when thawed in mid-air.
                ENTITY::SET_ENTITY_COORDS_NO_OFFSET(e, s.pos, FALSE, FALSE, FALSE, 0.0f);
                const float hSpeed = std::sqrt(s.vel.x * s.vel.x + s.vel.y * s.vel.y);
                Vector3 dir = hSpeed > 0.5f ? Vector3{s.vel.x / hSpeed, s.vel.y / hSpeed, 0.0f} : ENTITY::GET_ENTITY_FORWARD_VECTOR(e);
                const float dLen = std::sqrt(dir.x * dir.x + dir.y * dir.y);
                if (dLen > 0.01f) dir.x /= dLen, dir.y /= dLen;
                else dir = Vector3{1.0f, 0.0f, 0.0f};
                const Vector3 dest{s.pos.x + dir.x * 60.0f, s.pos.y + dir.y * 60.0f, s.pos.z + 2.0f};
                TASK::TASK_FLY_TO_COORD(e, std::clamp(hSpeed, 4.0f, 15.0f), dest, FALSE, FALSE);
                ENTITY::SET_ENTITY_VELOCITY(e, Vector3{s.vel.x, s.vel.y, std::max(s.vel.z, 0.5f)});
            } else if ((s.parachute == 1 || s.parachute == 2) && curPara < 1) {
                TASK::TASK_PARACHUTE(e, TRUE, TRUE);
                PED::FORCE_PED_TO_OPEN_PARACHUTE(e);
            } else if ((s.freeFall || s.parachute == 0) && curPara >= 1) {
                TASK::CLEAR_PED_TASKS_IMMEDIATELY(e, FALSE, FALSE);
            } else if (e != g_player) {
                revived += live.revived;
                // Guard before resume can clear even the jacking task. Revival keeps its own recovery.
                if (live.revived || !preserveTasks(e, distSq(s.pos, here) <= speech_guard::reachSq, releaseProbe))
                    sent += resume(*a, s, cursor);
            }
        } else if (!s.dead) {
            stillDead++;
        }
        if (s.vehicle.valid()) {
            countSeat(*a, s, cursor, distSq(s.pos, here), releaseCar, unseated);
        } else if (!live.gameFrozen && !s.rails && !s.flying && !g_falls.last(e) && !(s.isObject && still(s))) {
            ENTITY::SET_ENTITY_VELOCITY(e, s.vel);
            if (s.isObject || s.isVehicle) ENTITY::SET_ENTITY_ANGULAR_VELOCITY(e, Timeline::spinAt(*a->track, cursor));
            if (s.isVehicle && std::hypot(s.vel.x, s.vel.y) > kCarMoves) g_push.push_back({e, s.vel});
        }
    }
    // Restore vehicles' own AI task trees (T0 driving mission + T3 crash-brake/swerve overrides) AFTER peds are seated and resumed.
    const Vehicle playerCar = PED::GET_VEHICLE_PED_IS_USING(g_player, FALSE);
    for (const auto& [a, s] : there) {
        const Entity& e = a->e;
        if (!s.isVehicle || s.dead || s.rails || a->live.reborn || e == playerCar || !ENTITY::DOES_ENTITY_EXIST(e) || ENTITY::IS_ENTITY_DEAD(e)) continue;
        if (ENTITY::IS_ENTITY_A_MISSION_ENTITY(e) && !isKept(e)) continue;
        const float speed = std::hypot(s.vel.x, s.vel.y);
        const bool forceFresh = a->live.repaired || (speed > kCarMoves && distance(s.pos, here) < kFresh);
        tasks::restoreVehicle(e, s.vehDoing, forceFresh);
        if (speed > kCarMoves) {
            const Vector3 fwd = ENTITY::GET_ENTITY_FORWARD_VECTOR(e);
            const float fwdSpeed = s.vel.x * fwd.x + s.vel.y * fwd.y;
            if (fwdSpeed > kCarMoves && fwdSpeed > 0.9f * speed && std::fabs(s.vel.z) < 2.0f)
                VEHICLE::SET_VEHICLE_FORWARD_SPEED(e, fwdSpeed, FALSE);
        }
    }
    for (const Reborn& r : kept) {
        if (!ENTITY::DOES_ENTITY_EXIST(r.car)) continue;
        const auto s = Timeline::at(*r.track, cursor);
        if (r.driver.valid() && ENTITY::DOES_ENTITY_EXIST(r.driver)) {
            if (!seated(r.driver, r.car) && availableSeat(r.driver, r.car, -1))
                PED::SET_PED_INTO_VEHICLE(r.driver, r.car, -1);
            VEHICLE::SET_VEHICLE_HANDBRAKE(r.car, FALSE);
            VEHICLE::SET_VEHICLE_ENGINE_ON(r.car, TRUE, TRUE, FALSE);
            const float speed = s ? std::hypot(s->vel.x, s->vel.y) : 0;
            if (speed > kCarMoves) VEHICLE::SET_VEHICLE_FORWARD_SPEED(r.car, speed, FALSE);
            TASK::TASK_VEHICLE_DRIVE_WANDER(r.driver, r.car, std::max(speed, 12.0f), kDriveStyle, FALSE);
        }
        g_kept.emplace_back(r.car, r.driver);
    }
    for (const world::Near& newcomer : g_newcomers) {
        const Entity& e = newcomer.e;
        if (!ENTITY::DOES_ENTITY_EXIST(e) || ENTITY::IS_ENTITY_DEAD(e)) continue;
        if (preserveTasks(e, newcomer.distSq <= speech_guard::reachSq, releaseProbe)) continue;
        const int slot = tasks::read(e, nullptr, false).slot;
        if (slot >= 0 && slot < 3) TASK::CLEAR_PED_TASKS(e, TRUE, FALSE), g_forgot++;
        forgive(e);
    }
    g_newcomers.clear();
    g_deafUntil = cursor + kDeaf;
    snprintf(cars, sizeof(cars), "Rewind: %zu peds noticed nothing, %d reactions taken away without a task, %d quarrels with the player forgotten, %zu cars of the mod's on the road, %d lost in the rewind, %d with their headlights on again", g_deaf.size(), g_forgot, g_forgave, g_kept.size(), lost, relit);
    logLine(cars);
    g_forgot = g_forgave = 0;
    g_pushUntil = cursor + kPushSeconds;
    g_startUntil = cursor + kStartSeconds;
    tellUnmended(removeProj);
    bool calmNext = false;
    const std::shared_ptr<const police::Known> policeBefore = g_moments.empty() ? nullptr : g_moments.back().police;
    const std::shared_ptr<const clothes::Look> clothesBefore = g_moments.empty() ? nullptr : g_moments.back().clothes;
    while (g_moments.size() > 1 && g_moments.back().t > cursor) g_moments.pop_back();
    if (!g_moments.empty()) {
        const Moment& then = g_moments.back();
        g_police = then.police, g_policeUntil = cursor + kPoliceHold;
        calmNext = g_police && g_police->stars == 0 && g_police->records.empty();
        g_clothes = then.clothes;
        // Not across midnight: that would also need the date back.
        if (then.hours <= CLOCK::GET_CLOCK_HOURS()) CLOCK::SET_CLOCK_TIME(then.hours, then.minutes, then.seconds, FALSE);
    }
    const int statsUndone = stats::rewindTo(cursor);
    logLine((std::string("Rewind: ")+stats::report()).c_str());
    if (!g_moments.empty() && g_player==PLAYER::PLAYER_PED_ID() && !playerUnavailable(g_player)
        && !g_sceneGuard.reported()) {
        const auto& moment=g_moments.back();
        vice_recovery::release(moment.profile,cursor-moment.t,cursor);
    } else vice_recovery::reset();
    if (walkers) {
        char info[224];
        snprintf(info,sizeof(info),"Rewind: on-foot pose handed back %u (revived %u), compared %u, layout changed %u, parts changed %u",
                 walkers,raised,sampled,changedLayout,changedParts);
        logLine(info);
    }
    const poses::Stats bones = poses::stats();
    const particles::Stats smoke = particles::stats();
    const audio::Stats snd = audio::stats();
    char line[384];
    snprintf(line, sizeof(line), "Rewind: smoke, %d clouds (%d more on the graphics card), %.1f MB, %d particles put back in the last frame (no room for %d), %d effects, %d kept alive (%d evicted), worst %.2f ms; %d explosions undone, %d proj undone (%d/%d ghosts), %d bullets (%d drawn), %d objects put back",
             smoke.emitters, smoke.gpuEmitters, smoke.bytes / 1e6, smoke.restored, smoke.clipped, smoke.effects, smoke.held, smoke.evicted, smoke.worstMs, g_undone, g_projUndone, ghostsSpawned, ghosts, static_cast<int>(g_bullets.size()), g_bulletsDrawn, objects);
    logLine(line);
    snprintf(line, sizeof(line), "Rewind: end, %.1f s back, revived %d (still dead %d), fixed %d (still wrecked %d), not back in their seat %d, poses %d of %d (remapped %d, followed %d, other %d, wheels %d, clothes %d + %d), stats undone %d, audio %d Hz %dch in %d streams (%.1f s left, %d cb), apply %.2f ms (worst %.2f), fireGuard %d",
             g_clock - cursor, revived, stillDead, fixed, stillWrecked, unseated, bones.applied, bones.passes, bones.remapped, bones.followed, bones.otherLayout, bones.wheeled, bones.framed, bones.copied, statsUndone, snd.sampleRate, snd.channels, snd.streams, snd.secondsRecorded, snd.callbacks, g_applyMs, g_worstApplyMs, explosions::crashesAvoided());
    logLine(line);
    snprintf(line, sizeof(line), "Rewind: police %s -> %s, %d peds given their task back (%d tasks kept), %d doors and %d switches put back, %d objects mended (%d still hidden), %d pieces of cargo back on, %d cars not come yet, furthest jump of an object %.2f m%s",
             told(policeBefore).c_str(), told(g_police).c_str(), sent, tasks::held(), doors, switched, mended + g_staticMended, unseen + g_staticUnseen, mounted, notYet, g_worstJump, g_clothes != clothesBefore ? ", dressed as then" : "");
    logLine(line);
    if (g_trace) fclose(g_trace), g_trace = nullptr;
    g_active.clear();
    g_around.clear();
    g_brokenRefs.erase(std::remove_if(g_brokenRefs.begin(), g_brokenRefs.end(), [&](const BrokenRef& b) { return b.t > cursor; }),
                       g_brokenRefs.end());
    for (BrokenRef& br : g_brokenRefs) br.fixed = false;
    g_timeline.cut(cursor);
    for (const Reborn& r : kept) {
        g_timeline.rename(r.was, r.car);
        if (auto look = g_looks.extract(r.was); !look.empty()) look.key() = r.car, g_looks.insert(std::move(look));
    }
    if(g_work.count){
        char perf[256];
        snprintf(perf,sizeof(perf),
            "Rewind: cost %u passes, avg %.2f ms, peak %.2f ms (entities %.2f, rest %.2f), above 8.33 ms %u, reduced far detail %u, release %.2f ms",
            g_work.count,g_work.total/g_work.count,g_work.worst,g_work.actors,g_work.other,g_work.slow,g_work.reduced,g_work.release);
        logLine(perf);
    }
    g_rescue.branch(cursor);
    g_voices.cut(cursor);
    g_speechHistory.cut(cursor);
    g_pressSpeech={};
    g_checkVoicesAt=cursor+.5;
    g_clock = cursor;
    startSeatChecks();
    g_wipeUntil = cursor + kWipe;
    if (calmNext) calm(), g_letGoAt = cursor, g_watchUntil = cursor + kWatch;
    g_effects.erase(std::remove_if(g_effects.begin(), g_effects.end(), [&](const Seen& e) { return e.from > cursor; }), g_effects.end());
    for (Seen& e : g_effects) e.to = std::min(e.to, cursor);
    logLine(("Rewind: screen effects ended " + std::to_string(g_effectsUndone) + ", player health " + std::to_string(ENTITY::GET_ENTITY_HEALTH(g_player)) + ", bad cloth points " + std::to_string(world::badCloth()) + ", sounds from nowhere " + std::to_string(world::badSounds()) + ", marks on the ground undone " + std::to_string(g_marksUndone) + ", burns " + std::to_string(g_burnsUndone) + " (" + std::to_string(g_putOut.size()) + " explosions)").c_str());
}

void ease(double dt) {
    for (auto it = g_easing.begin(); it != g_easing.end();) {
        Ease& ease = it->second;
        ease.left -= dt;
        if (ease.left <= 0 || !ENTITY::DOES_ENTITY_EXIST(it->first)) { it = g_easing.erase(it); continue; }
        poses::hold(it->first, ease.pose, static_cast<float>(ease.left / ease.total));
        ++it;
    }
}

void drawOverlay(double cursor, double start) {
    const float left = static_cast<float>((cursor - oldest()) / kHistorySeconds);
    if (effect::kind() == effect::Kind::Basic) {
        drawRect(0, 0, 1, 1, 0x2E6BFF26);
        const float line = static_cast<float>(1.0 - std::fmod(now() * 0.7, 1.0));  // a tape line that runs up the screen
        drawRect(0, line, 1, 0.012f, 0xFFFFFF18);
    }
    char text[64];
    snprintf(text, sizeof(text), "<<  -%.1f s", start - cursor);
    drawText(text, 0.5f, 0.055f, 0.045f, 0xFFFFFFFF, 1);
    drawRect(0.35f, 0.115f, 0.30f, 0.008f, 0x00000090);
    drawRect(0.35f, 0.115f, 0.30f * left, 0.008f, 0x7FB2FFFF);
    if (vice_voice::limit(cursor,oldest())) {
        if (!g_atStart) {
            g_atStart=true;
            logLine("Rewind: start of history, waiting for release");
        }
        drawText(vice_input::boundary(g_key.load(),g_dsHeld),
                 0.5f,0.14f,0.027f,0xFFFFFFFF,1);
    } else if (vice_voice::warn(g_voices.read(cursor,start).crossed)) {
        drawText("Dialogue may not replay",0.5f,0.14f,0.027f,0xFFFFFFFF,1);
    }
}

// ---- The script ----

// The copies of tasks are the game's memory: they go back while it still listens.
void unload() {
    va_support::stop();
    vice_ds::close();
    seatFollow.clear();
    CarRequest::shutdown();
    g_viceAir.close();
    letGo();
    hearAgain();
    giveBack(0);
    effect::uninstall();
    world::uninstall();
    endCalm();
    if (g_cam >= 0 && CAM::DOES_CAM_EXIST(g_cam)) CAM::DESTROY_CAM(g_cam, FALSE);
    g_active.clear();
    g_falls.clear();
    g_timeline.clear();
}

// Restore the normal game state before dropping any tracks referenced by live entities.
void forgetHistory() {
    g_dsChord={}; g_dsHeld=false;
    seatFollow.clear();
    letGo();
    // Every timeline boundary retires pending corrections from the old player.
    g_newcomers.clear();
    g_push.clear();
    g_pushUntil = 0;
    g_easing.clear();
    g_comboAt = 1e18;
    g_active.clear();
    g_timeline.clear();
    g_brokenRefs.clear();
    g_moments.clear();
    g_shots.clear();
    g_effects.clear();
    g_policeUntil = 0;
    endCalm();
    g_watchUntil = g_wipeUntil = 0;
    g_starts.clear();
    g_clothes = nullptr;
    clothes::forget();
    g_loadout.clear();
    g_bullets.clear();
    g_around.clear();
    clearVoices();
    g_hung.clear();
    g_heldProjs.clear();
    particles::clear();
    audio::clear();
    stats::clear();
}

bool sceneBlocked() {
    using Edge = vice_scene::Guard::Edge;
    switch (g_sceneGuard.step(g_sceneGuard.reported(), GetTickCount64())) {
    case Edge::enter: {
        vice_scene::paused.store(true, std::memory_order_release);
        const bool cancelling = g_rewinding;
        forgetHistory();  // Includes letGo() and a timing cancel if mid-rewind.
        hearAgain();
        if (!g_kept.empty()) giveBack(0);
        g_looks.clear(); g_driverModels.clear();
        g_whole.clear(); g_putOut.clear();
        g_police.reset(); police::forget(); g_seenAmmoTypes.clear();
        g_startUntil = g_deafUntil = g_calmUntil = 0;
        g_cursor = g_began = g_clock;
        lastObjectCheck = -1;
        g_comboAt = 1e18;
        world::clearHistory();
        explosions::clear();
        effect::clearTrail();
        poses::show();
        logLine(cancelling ? "Rewind: scene entry, cancelled, history cleared" :
                             "Rewind: scene entry, history cleared");
        return true;
    }
    case Edge::hold:
        return true;
    case Edge::leave:
        vice_scene::paused.store(false, std::memory_order_release);
        logLine("Rewind: scene exit, fresh recording, release controls to rearm");
        return false;
    default:
        return false;
    }
}

// The launcher's native PlayStation reader bypasses the SDK's XInput
// mask. Disable the specific game actions for this frame only. Never take
// over the pad, the camera, pause or the controller's output interface.
constexpr unsigned actionId(const char* s) {
    unsigned h=0;
    while (*s) {
        const unsigned c=static_cast<unsigned char>(*s++);
        h+=(c>='A' && c<='Z') ? c+32 : c;
        h+=(h<<10); h^=h>>6;
    }
    h+=h<<3; h^=h>>11;
    return h+(h<<15);
}
void maskShoulderActions() {
    static constexpr unsigned actions[]={
        actionId("INPUT_OPEN_WHEEL_MENU"),actionId("INPUT_SELECT_NEXT_WHEEL"),
        actionId("INPUT_HUD_QUICK_SELECT_NEXT_WHEEL"),actionId("INPUT_VEH_OPEN_VEHICLE_MENU"),
        actionId("INPUT_DRAW_WEAPON"),actionId("INPUT_COVER")
    };
    for (const auto action:actions) PAD::DISABLE_CONTROL_ACTION(0,action,TRUE);
}

bool buttonsHeld(double dt) {
    static vice_recovery::ShoulderHold hold;
    static bool combo=false;
    static double alone=0;
    VhPad pad={};
    getPadState(&pad);
    const auto stamp=GetTickCount64();
    const auto ds=vice_ds::poll(stamp);
    static vice_ds::Tick lastReadyLog=0;
    static bool warned=false;
    if (vice_ds::ps4Unavailable() && !warned) {
        logLine("Rewind: DualShock 4 detected but no compatible shared input. Check USB or exclusive controller access.");
        warned=true;
    }
    if (ds.valid && !g_dsConnected && (!lastReadyLog || stamp-lastReadyLog>=5000)) {
        logLine(vice_ds::isPS4(ds.pad) ? "Rewind: DualShock 4 read-only input ready, native L1 + R1" :
                                        "Rewind: DualSense read-only input ready, native L1 + R1");
        lastReadyLog=stamp;
    }
    if (!ds.valid && g_dsConnected && g_dsHeld)
        logLine(g_ps4Hold ? "Rewind: DualShock 4 signal lost, releasing hold" :
                            "Rewind: DualSense signal lost, releasing hold");
    g_dsConnected=ds.valid;
    LASTINPUTINFO kbm{sizeof kbm,0};
    GetLastInputInfo(&kbm);
    const bool moving=std::abs(int(pad.thumbLX))>16000 || std::abs(int(pad.thumbLY))>16000 ||
        std::abs(int(pad.thumbRX))>16000 || std::abs(int(pad.thumbRY))>16000 ||
        pad.leftTrigger>60 || pad.rightTrigger>60;
    lastDevice.sample(stamp,kbm.dwTime,pad.buttons,moving);
    const bool lb=(pad.buttons & kLeftShoulder)!=0, rb=(pad.buttons & kRightShoulder)!=0;
    const bool phone=!g_rewinding && (g_key || ds.bits || (lb && rb)) && vice_recovery::phoneOpen();
    if (g_key && phone) {
        keyboardPress.block();
        g_key=false;
        logLine("Rewind: Backtick ignored while using the phone");
    }
    if (!g_sceneGuard.armed(g_key,lb || (ds.bits&vice_ds::Left),rb || (ds.bits&vice_ds::Right))) {
        g_dsChord={}; g_dsHeld=false;
        hold={}; alone=0; combo=false;
        g_comboAt=1e18;
        return false;
    }
    const bool focused=ds.valid && vice_ds::foreground();
    const bool nativeAllowed=focused && !phone && (!ds.bits || g_rewinding || MISC::GET_FRAME_TIME()>0.f);
    const auto ps=g_dsChord.step(ds,nativeAllowed,stamp,static_cast<vice_ds::Tick>(kTogether*1000.0));
    // One reason per unsuccessful in-game pair. Never record raw input.
    static bool pairWasDown=false;
    if (focused && ds.bits==vice_ds::Both && !pairWasDown && !ps.mask) {
        if (phone) logLine("Rewind: native pair ignored while using the phone");
        else if (!nativeAllowed) logLine("Rewind: native pair ignored while gameplay is paused");
        else if (g_dsChord.expired) logLine("Rewind: late pair left to the item wheel (over 250 ms)");
        else logLine("Rewind: release both shoulders before a fresh pair");
    }
    pairWasDown=ds.bits==vice_ds::Both;
    if (ps.mask && g_dsActions) maskShoulderActions();
    if (ps.started) {
        g_ps4Hold=vice_ds::isPS4(ds.pad);
        g_comboAt=g_clock-static_cast<double>(ps.leadMs)*0.001;
        logLine(g_dsActions ? "Rewind: native L1 + R1 paired, wheel actions held" :
                              "Rewind: native L1 + R1 paired, action mask unavailable");
    }
    if (nativeAllowed && ds.bits) { lastDevice.keyboard=false; g_dsLast=true; }
    else if (!ds.valid || lastDevice.keyboard || moving || pad.buttons) g_dsLast=false;
    // Never join inputs from different paths, or let a mirrored SDL pad
    // count the same press twice. Hold timing is per physical combination.
    const bool nativeWasHeld=g_dsHeld;
    g_dsHeld=ps.pair;
    if (g_dsHeld!=nativeWasHeld) hold={};
    if (ps.mask || nativeWasHeld || phone || (ds.bits && !nativeAllowed)) {
        combo=false; alone=0;
        if (!ps.pair && !g_rewinding) g_comboAt=1e18;
    } else if (!lb && !rb) {
        combo=false; alone=0;
        if (!g_rewinding) g_comboAt=1e18;
    } else if (!combo) {
        combo=lb && rb && alone<=kTogether;
        if (combo) g_comboAt=g_clock-alone;
        else alone+=dt;
    }
    // Preserve the original SDK behavior for Xbox and SDL controllers.
    if (g_rewinding) holdGamePad(g_module, "Rewind", (0xFFFFu & ~kStart & ~0x0C00u) | VH_PADMASK_LT | VH_PADMASK_RT | VH_PADMASK_LEFT_STICK);
    else if (combo || (ps.mask && (lb || rb))) holdGamePad(g_module, "Rewind", kLeftShoulder | kRightShoulder);
    const bool both=ps.pair || (combo && lb && rb);
    const double held=hold.update(both,dt);
    const bool hint=held>0 && !g_rewinding && g_rescue.show(g_clock);
    const bool quicker=hint && vice_recovery::fastPress();
    if (quicker && !g_key && held>=.1 && held<kHoldSeconds && g_clock-oldest()>=.2)
        logLine("Rewind: low health quick hold accepted");
    return g_key || held>=vice_recovery::holdThreshold(hint,quicker,kHoldSeconds)
        || (g_rewinding && both && nativeWasHeld==g_dsHeld);
}

void scriptMain() {
    va_support::start(2);
    va_support::note(va_support::Event::rewind);
    logLine(g_viceAir.open() ? "Rewind: Vice Air v1 timing ready" : "Rewind: Vice Air timing unavailable");
    g_bones = poses::install(g_module);
    g_smoke = particles::install(g_module);
    const bool law = police::install(), dress = clothes::install();
    g_blasts = explosions::install(g_module);
    g_bulletHook = world::install(g_module);
    g_audio = audio::install(g_module);
    g_stats = stats::install(g_module);
    vice_recovery::initialize();
    seatNativeChecks = seatChecksSupported();
    logLine(seatNativeChecks ? "Rewind: 5.3.2, road trails, native PS4/PS5, seat follow-up ready" :
        "Rewind: 5.3.2, road trails, native PS4/PS5, seat follow-up disabled (unsupported checks)");
    logLine(CarRequest::available() ? "Rewind: VISE tracked traffic available, pedestrian recovery enabled" :
        "Rewind: standard traffic fallback, pedestrian recovery enabled");
    g_dsActions = nativeExists(0xF863094301664992ull)!=FALSE;
    g_contextAvailable = nativeExists(0x56C92433B5671DD7ull)!=FALSE;
    effect::install(g_module);
    char line[192];
    snprintf(line, sizeof(line), "Rewind: loaded, hold L1 + R1, LB + RB or Backtick. Bones %s, smoke %s, explosions %s, bullets %s, audio %s, stats %s, police %s, clothes %s",
             g_bones ? "on" : "OFF", g_smoke ? "on" : "OFF", g_blasts ? "on" : "OFF", g_bulletHook ? "on" : "OFF",
             g_audio ? "on" : "OFF", g_stats ? "on" : "OFF", law ? "on" : "OFF", dress ? "on" : "OFF");
    logLine(line);
    double last = now(), cursor = 0, gaveBack = 0;
    vice_voice::PressHint blockedPress,sonyBlocked;
    for (;; WAIT(0)) {
        const double t = now(), dt = std::min(t - last, 0.1);
        last = t;
        if (sceneBlocked()) {
            // Read-only hint. Do not mask controls or arm a press across a scene.
            VhPad pad={};
            getPadState(&pad);
            const auto ds=vice_ds::poll(GetTickCount64());
            const bool wasVisible=blockedPress.shown||sonyBlocked.shown;
            blockedPress.step(g_key,(pad.buttons&kLeftShoulder)!=0,(pad.buttons&kRightShoulder)!=0,dt,kTogether,kHoldSeconds);
            sonyBlocked.step(false,ds.valid && (ds.bits&vice_ds::Left)!=0,ds.valid && (ds.bits&vice_ds::Right)!=0,dt,kTogether,kHoldSeconds);
            if(blockedPress.shown||sonyBlocked.shown){
                if(!wasVisible){
                    va_support::note(va_support::Event::blocked);
                    logLine("Rewind: controls pressed during protected interval");
                }
                drawText("Rewind paused - wait for gameplay",0.5f,0.14f,0.027f,0xFFFFFFFF,1);
            }
            continue;
        }
        sonyBlocked={};blockedPress={};
        const Ped me = PLAYER::PLAYER_PED_ID();
        const auto boundary=playerBoundary(me);
        const bool unfit = boundary!=vice_recovery::Boundary::clear;
        if (unfit || me != g_player) {
            if(unfit || g_player.valid())g_sceneGuard.requireRelease();
            if(g_player.valid() && g_timeline.last(g_player))
                logLine(vice_recovery::boundaryText(unfit?boundary:vice_recovery::Boundary::replaced));
            forgetHistory();
            if(!g_deaf.empty())hearAgain();
            g_player = me;
            if (unfit) continue;
        }
        const bool held = buttonsHeld(dt);
        if (!g_rewinding) {
            g_clock += dt;
            vice_recovery::verify(g_clock);
            particles::clock(g_clock);
            world::watchBurns(g_clock);
            explosions::clock(g_clock);
            stats::clock(g_clock);
            ease(dt);
            playFalls();
            pushOn();
            startEngines();
            if (!g_deaf.empty()) {
                EVENT::REMOVE_ALL_SHOCKING_EVENTS(FALSE);  // an undone explosion must be forgotten before they hear again
                if (g_clock >= g_deafUntil) hearAgain();
            }
            if (t - gaveBack > 1) giveBack(kKeepBack), gaveBack = t;
            if (g_clock < g_policeUntil) goPolice(g_police);
            watchPolice();
            followSeats(held);
            if (g_clock < g_wipeUntil) wipeMarks();
            if (g_clothes && clothes::goTo(g_player, *g_clothes, now())) g_clothes = nullptr;
            effect::frame(g_player, nullptr, nullptr, dt);
            g_effectAt = t;
            poses::show();
            record();
            // Offer a normal manual rewind following a large nonfatal health drop.
            if(!held && g_clock>=g_rescue.nextCheck && g_clock-oldest()>=.5){
                const auto past=g_timeline.at(g_player,(std::max)(oldest(),g_clock-3.));
                const auto* current=g_timeline.last(g_player);
                if(past && current && !past->dead && !current->dead &&
                   g_rescue.sample(g_clock,past->health,current->health))
                    logLine("Rewind: major injury, manual rewind available");
            }
            if(!held && g_rescue.show(g_clock))
                drawText(vice_input::injury(lastDevice.keyboard,g_dsLast),0.5f,0.14f,0.027f,0xFFFFFFFF,1);
            if (!held || g_clock - oldest() < 0.2) continue;
            logLine(g_key ? "Rewind: Backtick held" : (g_dsHeld ? (g_ps4Hold ? "Rewind: DualShock 4 L1 + R1 held" :
                                                                   "Rewind: DualSense L1 + R1 held") :
                    "Rewind: controller hold"));
            va_support::note(g_key ? va_support::Event::keyboard :
                g_dsHeld ? (g_ps4Hold ? va_support::Event::ps4 : va_support::Event::ps5) : va_support::Event::pad);
            startRewind();
            cursor = g_clock;
            last = now();  // what the start took is not time to go back
        }
        if (!held) {
            apply(cursor, true);
            finishRewind(cursor);
            last = now();
            continue;
        }
        cursor = std::max(cursor - dt * kRewindSpeed, oldest());
        poses::clothTime(kWorldSpeed);
        MISC::SET_TIME_SCALE(kWorldSpeed);  // the game resets it, so every frame
        particles::clock(g_clock);
        explosions::clock(g_clock);
        apply(cursor);
        drawOverlay(cursor, g_clock);
    }
}

}  // namespace

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_module = module;
        scriptRegister(module, scriptMain);
        scriptRegisterAdditionalThread(module, effect::makeCopies);
        scriptRegisterAdditionalThread(module, makeGhosts);
        for (int i = 0; i < 4; i++) scriptRegisterAdditionalThread(module, makeCars);  // four at once: one makes 4 cars a second, and a car needs time to load before it is seen
        for (int i = 0; i < 4; i++) scriptRegisterAdditionalThread(module, makeDrivers);
        unloadHandlerRegister(module, unload);
        keyboardHandlerRegister(onKey);
    } else if (reason == DLL_PROCESS_DETACH) {
        g_viceAir.close();
        world::uninstall();
        keyboardHandlerUnregister(onKey);
        tasks::abandon();
        scriptUnregister(module);
    }
    return TRUE;
}
