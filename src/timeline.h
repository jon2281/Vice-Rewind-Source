// The last 15 seconds: one track of states per entity, and what it looked like at any moment between two of them.
// Each entity is read on its own frame, so the work is spread out. No game calls in here: test.cpp checks it alone.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <optional>
#include <vector>

#include "tasks.h"
#include "types.h"

constexpr double kHistorySeconds = 15.0;
constexpr double kGone = 1.0;  // no state for this long: the entity had left
constexpr float kFastest = 90.0f;  // m/s, of a vehicle

// One bone: its turn as four 16-bit numbers, its place, and its scale (packed x4096, 4096 = 1.0).
struct Bone {
    int16_t q[4] = {0, 0, 0, 32767};
    float p[3] = {0, 0, 0};
    int16_t s[3] = {4096, 4096, 4096};
};
constexpr Bone kUnread{{0, 0, 0, 0}, {0, 0, 0}, {0, 0, 0}};  // no turn at all: the game's memory held no bone there
inline bool unread(const Bone& b) { return !b.q[0] && !b.q[1] && !b.q[2] && !b.q[3]; }
// One model part within a skeleton (body, hair, prop, weapon attachment...). Matching by part pointer + bone count
// lets animations keep playing backwards on the body/hair even when a grenade/hat/prop part attaches or detaches.
struct PartRef {
    uintptr_t ptr = 0;
    uint16_t startBone = 0;
    uint16_t boneCount = 0;
};

struct Pose {
    uint32_t layout = 0;     // which bones, in which order: it changes with the level of detail
    uint32_t partsHash = 0;  // which model parts (and bone counts): changes if a hat/prop detaches
    std::vector<Bone> bones;   // object-space (against the entity)
    std::vector<Bone> locals;  // parent-space (against the parent bone); empty after standUp()
    std::shared_ptr<const std::vector<uint16_t>> boneIds;  // row -> model bone id (0xFFFF if none), shared per layout
    std::shared_ptr<const std::vector<PartRef>> parts;     // model parts list, shared per partsHash
};

struct WheelState {
    float spin = 0;   // rotation angle around wheel axle (rad)
    float speed = 0;  // angular speed (rad/s), restored on release
};

constexpr int kDoorCount = 6;
constexpr int kSwitches = 5;  // what is on or off on a vehicle: see the table in plugin.cpp

// Something fixed on something else (cargo on a truck, prop in a ped's hand): on what, bone index, and local offset/rotation.
struct Mount {
    Entity on;
    int bone = 0;
    Vector3 pos, rot;
};

struct State {
    double t = 0;
    bool isVehicle = false, isObject = false, isProjectile = false, dead = false;
    bool bird = false, flying = false;  // airborne birds need a flight task resumed on release so they don't drop
    bool freeFall = false;              // peds: parachute freefall
    int8_t parachute = -1;              // peds: GET_PED_PARACHUTE_STATE (-1 none, 0 freefall, 1 opening, 2 open, 3 landing)
    bool since = false;  // it had been standing like this for long: true of any earlier moment too
    bool born = false;   // objects: it came into the world at this moment
    bool isFragment = false;  // objects: broken-off fragment piece (CObject+0x101 & 0x40)
    Entity owner;             // objects: exact parent entity from CObjectECS_C0A+0x27C when broken off
    uint64_t modelKey = 0;  // projectiles: 64-bit model key to respawn visual prop after detonation
    Vector3 pos, rot;
    Vector3 vel;  // worked out by the timeline: the game has no native that reads it
    int health = 0;
    bool jacked = false;  // peds: being dragged out of a car
    bool cross = false;   // peds: in a quarrel with the player
    bool down = false;  // peds: fallen, the body is limp
    Vector3 lying;      // then, where the game had it, before standUp
    std::shared_ptr<const Pose> pose;  // null when it could not be read
    Entity vehicle;                    // peds: the vehicle they sit in
    int seat = 0;
    bool rails = false;                // vehicles: a train, and its speed along the track
    float railSpeed = 0;
    float engine = 0, body = 0, tank = 0, dirt = 0;      // vehicles
    float fuel = -1;                                     // vehicles: petrol left in all tanks together, -1 unknown
    uint16_t tyres = 0, doors = 0, windows = 0;          // vehicles, a bit for each one that is broken
    uint16_t brokenParts = 0;                            // vehicles: bumpers / hoods / detachable parts broken off; objects: 1 once broken
    int16_t groups = -1;                                 // objects: groups of parts it still has, -1 unknown
    float loosenParts = 0;                               // vehicles, 1: every part holds firmly, less as they come loose
    uint8_t wheelCount = 0;                              // vehicles: wheels recorded (cars, bikes, bicycles, trucks)
    WheelState wheels[8] = {};
    float door[kDoorCount] = {};                         // vehicles: how far each door is open, 0 to 1
    int switches[kSwitches] = {};                        // vehicles
    tasks::Doing doing;                                  // peds
    tasks::VehicleDoing vehDoing;                        // vehicles: T0 primary driving mission + T3 temp action / crash brake / swerve
    Mount mount;                                         // objects, first state only: until then it hung on this
};

inline bool allFinite(const float* v, int n) {
    return std::all_of(v, v + n, [](float f) { return std::isfinite(f); });
}

inline bool isDirection(const float* v) { return allFinite(v, 3) && v[0] * v[0] + v[1] * v[1] + v[2] * v[2] > 1e-6f; }

// Order-2 Euler angles (radians) from a RAGE 3x4 basis (rows: right, forward, up, four floats each).
inline Vector3 eulerFromMatrix(const float* m) {
    const float sx = std::clamp(m[6], -1.0f, 1.0f);
    const float rx = std::asin(sx);
    if (std::fabs(sx) < 0.9999f)
        return Vector3{rx, std::atan2(-m[2], m[10]), std::atan2(-m[4], m[5])};
    return Vector3{rx, 0.0f, std::atan2(m[1], m[0])};
}

// Order-2 Euler angles (radians) from a unit quaternion (x, y, z, w).
inline Vector3 eulerFromQuat(const float q[4]) {
    const float x = q[0], y = q[1], z = q[2], w = q[3];
    const float m[12] = {
        1 - 2 * (y * y + z * z), 2 * (x * y + w * z),     2 * (x * z - w * y),     0,
        2 * (x * y - w * z),     1 - 2 * (x * x + z * z), 2 * (y * z + w * x),     0,
        2 * (x * z + w * y),     2 * (y * z - w * x),     1 - 2 * (x * x + y * y), 0,
    };
    return eulerFromMatrix(m);
}

// Whether two RAGE 3x4 orientation bases differ by more than ~1.1 degrees (cos(0.02 rad) ~= 0.9998).
inline bool basisTurned(const float* a, const float* b, float minCos = 0.9998f) {
    for (int row = 0; row < 3; row++) {
        const float* x = a + row * 4;
        const float* y = b + row * 4;
        if (x[0] * y[0] + x[1] * y[1] + x[2] * y[2] < minCos) return true;
    }
    return false;
}

// CHILD's place seen from PARENT, both as the game keeps them: right, forward, up and position, four floats each.
inline Mount relative(const float* parent, const float* child) {
    float r[3][3], p[3];  // child row, parent axis
    const auto dot = [](const float* a, const float* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
    const float d[3] = {child[12] - parent[12], child[13] - parent[13], child[14] - parent[14]};
    for (int k = 0; k < 3; k++) {
        p[k] = dot(d, parent + 4 * k);
        for (int i = 0; i < 3; i++) r[i][k] = dot(child + 4 * i, parent + 4 * k);
    }
    Mount m;
    m.pos = Vector3{p[0], p[1], p[2]};
    m.rot = Vector3{std::asin(std::clamp(r[1][2], -1.0f, 1.0f)), std::atan2(-r[0][2], r[2][2]), std::atan2(-r[1][0], r[1][1])};  // order 2
    return m;
}

inline bool entityLess(const Entity& a, const Entity& b) { return a.a != b.a ? a.a < b.a : a.b < b.b; }
struct EntityOrder {
    bool operator()(const Entity& a, const Entity& b) const { return entityLess(a, b); }
};

inline float distance(const Vector3& a, const Vector3& b) {
    return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z));
}

inline float angleDelta(float from, float to) { return std::remainder(to - from, 6.28318531f); }

struct Quat { float x, y, z, w; };
inline Quat operator*(const Quat& a, const Quat& b) {
    return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
            a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}

inline Quat about(float x, float y, float z, float angle) {
    const float n = std::sin(angle / 2);
    return Quat{x * n, y * n, z * n, std::cos(angle / 2)};
}
inline Quat turnOf(const Vector3& rot) { return about(0, 0, 1, rot.z) * about(1, 0, 0, rot.x) * about(0, 1, 0, rot.y); }  // the game's order 2

// Between two turns, the short way, as the game's angles.
inline Vector3 turnBetween(const Vector3& a, const Vector3& b, float f) {
    const Quat p = turnOf(a), r = turnOf(b);
    const float side = p.x * r.x + p.y * r.y + p.z * r.z + p.w * r.w < 0 ? -f : f;
    Quat q{p.x * (1 - f) + r.x * side, p.y * (1 - f) + r.y * side, p.z * (1 - f) + r.z * side, p.w * (1 - f) + r.w * side};
    const float n = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    if (n < 1e-4f) return f < 0.5f ? a : b;
    q = {q.x / n, q.y / n, q.z / n, q.w / n};
    return Vector3{std::asin(std::clamp(2 * (q.y * q.z + q.w * q.x), -1.0f, 1.0f)),
                   std::atan2(2 * (q.w * q.y - q.x * q.z), 1 - 2 * (q.x * q.x + q.y * q.y)),
                   std::atan2(2 * (q.w * q.z - q.x * q.y), 1 - 2 * (q.x * q.x + q.z * q.z))};
}

// What the screen showed at a moment.
struct Shot { double t; Vector3 pos, rot; float fov; };

inline Shot mix(const Shot& a, const Shot& b, float f) {
    return {a.t + (b.t - a.t) * f, Vector3{a.pos.x + (b.pos.x - a.pos.x) * f, a.pos.y + (b.pos.y - a.pos.y) * f, a.pos.z + (b.pos.z - a.pos.z) * f},
            turnBetween(a.rot, b.rot, f), a.fov + (b.fov - a.fov) * f};
}

// SHOTS must not be empty. Two far apart in one frame are a cut: nothing in between was ever on the screen.
inline Shot shotAt(const std::deque<Shot>& shots, double t) {
    const auto next = std::lower_bound(shots.begin(), shots.end(), t, [](const Shot& s, double at) { return s.t < at; });
    if (next == shots.begin()) return *next;
    if (next == shots.end()) return shots.back();
    const Shot& before = *std::prev(next);
    if (distance(before.pos, next->pos) > 8.0f) return before;
    return mix(before, *next, static_cast<float>((t - before.t) / (next->t - before.t)));
}

inline Vector3 turned(const Quat& q, const Vector3& v) {
    const Quat r = q * Quat{v.x, v.y, v.z, 0} * Quat{-q.x, -q.y, -q.z, q.w};
    return {r.x, r.y, r.z};
}
// Where MIDDLE is on the screen of a camera at POS turned by ROT (right, ahead, up), and the camera that has it there when turned otherwise.
inline Vector3 framing(const Vector3& pos, const Vector3& rot, const Vector3& middle) {
    const Quat q = turnOf(rot);
    return turned({-q.x, -q.y, -q.z, q.w}, {middle.x - pos.x, middle.y - pos.y, middle.z - pos.z});
}
inline Vector3 cameraFor(const Vector3& framed, const Vector3& rot, const Vector3& middle) {
    const Vector3 v = turned(turnOf(rot), framed);
    return {middle.x - v.x, middle.y - v.y, middle.z - v.z};
}

// A mark on the ground, and when it came.
struct GroundMark { float x, y, z; double born; };

// MARKS are those of when the rewind started: one that is not among them came during it.
inline bool markUndone(const std::vector<GroundMark>& marks, float x, float y, float z, double t) {
    for (const GroundMark& m : marks) if (m.x == x && m.y == y && m.z == z) return m.born > t;
    return true;
}

// A burn on the ground: the number its place in the game's list had when first seen, and when that was. The number changes with the burn.
struct Burn { uint16_t made = 0; double born = 0; };

inline void seeBurn(Burn& b, uint16_t made, double t) {
    if (b.made != made) b = {made, t};
}

// One never seen came during the rewind.
inline bool burnUndone(const Burn& b, uint16_t made, double t) { return b.made != made || b.born > t; }

// An effect on the screen, from when to when it was seen.
struct Seen { uint32_t what; double from, to; };

// WHAT is on the screen at T, last looked at a moment ago.
inline void see(std::vector<Seen>& seen, uint32_t what, double t) {
    for (Seen& s : seen) if (s.what == what && t - s.to < 0.2) { s.to = t; return; }
    seen.push_back({what, t, t});
}

inline bool wasThere(const std::vector<Seen>& seen, uint32_t what, double t) {
    return std::any_of(seen.begin(), seen.end(), [&](const Seen& s) { return s.what == what && t >= s.from && t <= s.to + 0.2; });
}

// How fast something turns that goes from A to B in DT: radians a second about the axes of the world.
inline Vector3 spinBetween(const Vector3& a, const Vector3& b, float dt) {
    const Quat p = turnOf(a), d = turnOf(b) * Quat{-p.x, -p.y, -p.z, p.w};
    const float n = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
    if (n < 1e-5f || dt <= 0) return Vector3{0, 0, 0};
    const float k = std::remainder(2 * std::atan2(n, d.w), 6.28318531f) / (n * dt);
    return Vector3{d.x * k, d.y * k, d.z * k};
}

// The game turns a limp body over and puts it down on the ground, but an animated one always stands a metre above it, only
// its bones lie down. A rewound body is animated: so S stands up, facing HEADING and LIFT higher, and its bones stay put.
inline void standUp(State& s, float heading, float lift) {
    const Quat turn = turnOf(Vector3{s.rot.x, s.rot.y, s.rot.z - heading});
    s.rot = Vector3{0, 0, heading};
    s.pos.z += lift;
    if (!s.pose) return;
    auto pose = std::make_shared<Pose>(*s.pose);
    pose->locals.clear();  // root was lifted/rotated; keep object-space poses only
    for (Bone& b : pose->bones) {
        if (unread(b)) continue;
        const Quat p = turn * Quat{b.p[0], b.p[1], b.p[2], 0} * Quat{-turn.x, -turn.y, -turn.z, turn.w};
        const Quat q = turn * Quat{b.q[0] / 32767.0f, b.q[1] / 32767.0f, b.q[2] / 32767.0f, b.q[3] / 32767.0f};
        b.p[0] = p.x, b.p[1] = p.y, b.p[2] = p.z - lift;
        int k = 0;
        for (const float v : {q.x, q.y, q.z, q.w}) b.q[k++] = static_cast<int16_t>(std::lround(std::clamp(v, -1.0f, 1.0f) * 32767));
    }
    s.pose = std::move(pose);
}

inline void blendBones(const std::vector<Bone>& a, const std::vector<Bone>& b, float f, std::vector<Bone>& out) {
    out.resize(a.size());
    for (size_t i = 0; i < a.size(); i++) {
        const Bone &x = a[i], &y = b[i];
        if (unread(x) || unread(y)) {
            out[i] = unread(x) ? y : x;
            continue;
        }
        float dot = 0, q[4], length = 0;
        for (int k = 0; k < 4; k++) dot += static_cast<float>(x.q[k]) * y.q[k];
        const float side = dot < 0 ? -1.0f : 1.0f;  // Q and -Q are the same turn: take the short way
        for (int k = 0; k < 4; k++) q[k] = x.q[k] * (1 - f) + y.q[k] * f * side, length += q[k] * q[k];
        length = std::sqrt(length);
        if (length > 0) for (int k = 0; k < 4; k++) out[i].q[k] = static_cast<int16_t>(std::lround(q[k] / length * 32767));
        else for (int k = 0; k < 4; k++) out[i].q[k] = x.q[k];
        for (int k = 0; k < 3; k++) {
            out[i].p[k] = x.p[k] + (y.p[k] - x.p[k]) * f;
            out[i].s[k] = static_cast<int16_t>(std::lround(x.s[k] + (y.s[k] - x.s[k]) * f));
        }
    }
}

inline Pose blend(const Pose& a, const Pose& b, float f) {
    if (a.layout != b.layout || a.bones.size() != b.bones.size()) return f < 0.5f ? a : b;
    Pose out;
    out.layout = a.layout;
    out.partsHash = a.partsHash;
    out.boneIds = a.boneIds;
    out.parts = a.parts;
    blendBones(a.bones, b.bones, f, out.bones);
    if (a.locals.size() == a.bones.size() && b.locals.size() == b.bones.size())
        blendBones(a.locals, b.locals, f, out.locals);
    return out;
}

// Did it get from one place to the other by itself? A fast car goes far between two looks; anything else that far was teleported.
inline bool moved(const State& older, const State& newer) {
    const float way = distance(older.pos, newer.pos);
    return way <= 30.0f || (older.isVehicle && way <= kFastest * static_cast<float>(newer.t - older.t));
}

// F goes from 0 (OLDER) to 1 (NEWER). Anything that can't be blended comes from OLDER, so a ped is alive again as soon
// as the rewind passes its death.
inline State blend(const State& older, const State& newer, float f) {
    State s = older;
    if (!moved(older, newer)) return s;  // a teleport, not a move
    if (older.pose && newer.pose) s.pose = std::make_shared<Pose>(blend(*older.pose, *newer.pose, f));
    s.pos.x += (newer.pos.x - older.pos.x) * f;
    s.pos.y += (newer.pos.y - older.pos.y) * f;
    s.pos.z += (newer.pos.z - older.pos.z) * f;
    if (older.isVehicle && older.wheelCount > 0 && older.wheelCount == newer.wheelCount) {
        const uint8_t n = std::min<uint8_t>(older.wheelCount, 8);
        for (uint8_t i = 0; i < n; i++) {
            s.wheels[i].spin = older.wheels[i].spin + angleDelta(older.wheels[i].spin, newer.wheels[i].spin) * f;
            s.wheels[i].speed = older.wheels[i].speed + (newer.wheels[i].speed - older.wheels[i].speed) * f;
        }
    }
    for (int i = 0; i < kDoorCount; i++) s.door[i] = older.door[i] + (newer.door[i] - older.door[i]) * f;
    const float dx = angleDelta(older.rot.x, newer.rot.x), dy = angleDelta(older.rot.y, newer.rot.y),
                dz = angleDelta(older.rot.z, newer.rot.z);
    // Euler angles jump when a car goes over on its nose; blending those would spin it.
    if (std::fabs(dx) > 1 || std::fabs(dy) > 1 || std::fabs(dz) > 1) {
        s.rot = turnBetween(older.rot, newer.rot, f);
        return s;
    }
    s.rot.x += dx * f;
    s.rot.y += dy * f;
    s.rot.z += dz * f;
    return s;
}

// What it takes to undo an impact: THEN is before it, NOW is after. The game can only take dents out all at once, so
// that is done when the impact did most of the damage; otherwise the older dents stay and only the rest is put back.
struct Repair {
    bool any = false, whole = false;
    uint16_t fixTyres = 0;                                  // burst since
    uint16_t burstTyres = 0, dropDoors = 0, dropWindows = 0;  // broken before the impact: a whole repair must not mend them
};
// Did an object lose parts? -1 (not known, before or now) is no loss.
inline bool lostGroups(int before, int now) { return now >= 0 && now < before; }

// GTA VI reports vehicle body, engine and petrol tank health in 0..1 (1.0 = intact), while older tests/sims use 0..1000.
inline Repair repairFor(const State& then, const State& now) {
    Repair r;
    const float peak = std::max({then.body, now.body, then.engine, now.engine, then.tank, now.tank});
    const float scale = peak > 2.0f ? 1000.0f : 1.0f;
    const float lost = (then.body - now.body) / scale;
    const float before = std::max(1.0f - then.body / scale, 0.0f);
    const uint16_t tyres = now.tyres & ~then.tyres, doors = now.doors & ~then.doors, windows = now.windows & ~then.windows;
    const bool lostPart = now.brokenParts > then.brokenParts || now.loosenParts < then.loosenParts - 0.01f;
    if (then.dead) return r;
    r.whole = now.dead || doors || windows || lostPart || (lost > 0.01f && lost >= before);
    r.any = r.whole || tyres || lost > 0.01f || (then.engine - now.engine) / scale > 0.01f || (then.tank - now.tank) / scale > 0.01f;
    if (r.whole) r.burstTyres = then.tyres, r.dropDoors = then.doors, r.dropWindows = then.windows;
    else r.fixTyres = tyres;
    return r;
}

// Further back there is a harder hit than what separates THEN from NOWBODY: the dents seen at THEN are that one's.
inline bool harderBefore(const std::deque<State>& track, const State& then, float nowBody) {
    float best = then.body;
    for (const State& s : track) if (s.t < then.t) best = std::max(best, s.body);
    return best - then.body > std::max(then.body - nowBody, 0.01f * (best > 2.0f ? 1000.0f : 1.0f));
}
// Was an object more whole further back than at THEN? It can only be mended all at once: not before its last loss is reached.
inline bool wholerBefore(const std::deque<State>& track, const State& then) {
    return std::any_of(track.begin(), track.end(), [&](const State& s) { return s.t < then.t && (s.brokenParts < then.brokenParts || lostGroups(s.groups, then.groups)); });
}

// Did an object lie there without a change the last two times? Then it needs no close look until it moves again.
inline bool atRest(const std::deque<State>& track) {
    if (track.size() < 2) return false;
    const State &a = track[track.size() - 2], &b = track.back();
    if (a.brokenParts != b.brokenParts || a.groups != b.groups || distance(a.pos, b.pos) > 0.005f || distance(a.rot, b.rot) > 0.005f || !a.pose != !b.pose) return false;
    if (!a.pose) return true;
    return a.pose->bones.size() == b.pose->bones.size() && std::equal(a.pose->bones.begin(), a.pose->bones.end(), b.pose->bones.begin(), [](const Bone& x, const Bone& y) {
        for (int k = 0; k < 4; k++) if (std::abs(x.q[k] - y.q[k]) > 60) return false;
        return std::fabs(x.p[0] - y.p[0]) < 0.005f && std::fabs(x.p[1] - y.p[1]) < 0.005f && std::fabs(x.p[2] - y.p[2]) < 0.005f;
    });
}

class Timeline {
public:
    using Track = std::deque<State>;

    void clear() { tracks_.clear(); }
    void forget(const Entity& e) { tracks_.erase(e); }
    const std::map<Entity, Track, EntityOrder>& tracks() const { return tracks_; }

    const State* last(const Entity& e) const {
        const auto it = tracks_.find(e);
        return it == tracks_.end() ? nullptr : &it->second.back();
    }

    void add(const Entity& e, State s) {
        Track& track = tracks_[e];
        if (!track.empty() && s.t > track.back().t) {
            const State& before = track.back();
            const float dt = static_cast<float>(s.t - before.t);
            if (moved(before, s))
                s.vel = Vector3{(s.pos.x - before.pos.x) / dt, (s.pos.y - before.pos.y) / dt, (s.pos.z - before.pos.z) / dt};
        }
        const double limit = s.t - kHistorySeconds;
        track.push_back(std::move(s));
        while (track.size() > 2 && track[1].t <= limit) track.pop_front();
    }

    static std::optional<State> at(const Track& track, double t) {
        if (track.empty()) return {};
        const auto next = std::upper_bound(track.begin(), track.end(), t, [](double v, const State& s) { return v < s.t; });
        if (next == track.begin()) return track.front().since ? std::optional<State>(track.front()) : std::nullopt;
        const State& older = *(next - 1);
        // A car that drove out of reach is still the same car: it drives back the whole way, or it would jump to where it was last seen.
        const bool droveOff = next != track.end() && older.isVehicle && !older.rails && moved(older, *next);
        if (next == track.end() || (next->t - older.t > kGone && !droveOff)) {
            if (t - older.t > kGone) return {};
            return older;
        }
        return blend(older, *next, static_cast<float>((t - older.t) / (next->t - older.t)));
    }

    // How fast it turned at T, from the states around it.
    static Vector3 spinAt(const Track& track, double t) {
        const auto next = std::upper_bound(track.begin(), track.end(), t, [](double v, const State& s) { return v < s.t; });
        if (next == track.begin() || next == track.end() || next->t - (next - 1)->t > 0.5) return Vector3{0, 0, 0};
        return spinBetween((next - 1)->rot, next->rot, static_cast<float>(next->t - (next - 1)->t));
    }

    // Did what TRACK is about lose a part or blow up around T, near AT? Then what came into the world there is a piece of it.
    static bool brokeNear(const Track& track, const Vector3& at, double t) {
        for (size_t i = 1; i < track.size(); i++) {
            const State &a = track[i - 1], &b = track[i];
            if (b.t < t - 1 || a.t > t + 1) continue;
            if ((b.brokenParts > a.brokenParts || lostGroups(a.groups, b.groups) || (b.dead && !a.dead)) && distance(b.pos, at) < 10.0f) return true;
        }
        return false;
    }

    // E at T, or nothing when it was not there then.
    std::optional<State> at(const Entity& e, double t) const {
        const auto found = tracks_.find(e);
        return found == tracks_.end() ? std::nullopt : at(found->second, t);
    }

    // Forget what came after T: that future did not happen any more.
    void cut(double t) {
        for (auto it = tracks_.begin(); it != tracks_.end();) {
            while (!it->second.empty() && it->second.back().t > t) it->second.pop_back();
            it = it->second.empty() ? tracks_.erase(it) : std::next(it);
        }
    }

    // The game took FROM away and TO was made in its place: its past is that one's now.
    void rename(const Entity& from, const Entity& to) {
        auto node = tracks_.extract(from);
        if (node.empty()) return;
        node.key() = to;
        tracks_.erase(to);
        tracks_.insert(std::move(node));
    }

    // When TRACK was within REACH of the player, whose own track is ME: the first and the last moment. No value: never.
    static std::optional<std::pair<double, double>> closeTo(const Track& track, const Track& me, float reach) {
        std::optional<std::pair<double, double>> when;
        auto mine = me.begin();
        for (const State& s : track) {
            while (mine != me.end() && mine->t < s.t) ++mine;
            if (mine == me.end()) break;
            if (distance(s.pos, mine->pos) > reach) continue;
            if (!when) when = {s.t, s.t};
            when->second = s.t;
        }
        return when;
    }

    // Forget entities not seen in the last 15 seconds.
    void trim(double now) {
        for (auto it = tracks_.begin(); it != tracks_.end();)
            it = it->second.back().t < now - kHistorySeconds ? tracks_.erase(it) : std::next(it);
    }

private:
    std::map<Entity, Track, EntityOrder> tracks_;
};
