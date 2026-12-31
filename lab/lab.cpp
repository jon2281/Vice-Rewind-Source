// The test bench: reads one command from mods/RewindLab.txt (then empties it), acts, and logs what the world is like.
//   mark            remember the place, bones, health and damage of everything around
//   compare         how far everything is from the mark; objects, engines, doors, locks and sirens too, the worst by name
//   boom TYPE M     an explosion M metres ahead of the camera
//   kill            the nearest pedestrian dies
//   car             a grenade's explosion under the nearest car
//   massacre        everybody within 100 m dies
//   sunk            who is in the ground, or lower than at the mark
//   spawn M R       a man M metres ahead of the camera and R to the right, the victim of the next commands
//   knock           an explosion beside the victim, who can take it: thrown, not killed
//   beer            (or the B key) three walkers with a pack of beer in the hand, let go when they fall, and one who drinks
//   fell            the victim dies
//   victim SECONDS  logs how that pedestrian stands, twice a second
//   give            grenades, molotovs and the like, with no end of ammo
//   train           the nearest train, how far, how fast
//   god 1|0         the player can't be hurt, rewinds or not
//   engine          of the car the player sits in: runs or not, health, petrol, speed
//   drive           into the nearest car with a free wheel
//   cars M GAP      two cars side by side M metres ahead of the camera (the previous two go), GAP between them
//   parts R         every loose object within R metres of the first of them, by model, and the two cars
//   vanish          every car but the player's goes, as when the game takes them away
//   door            each test car loses its driver's door; home: the player back to the car park
//   clean 0|1       deletes every loose piece and wheel of the test cars; 1: takes them over first
//   hold SECONDS    Backtick held that long: Rewind runs
//   shot N          mods/shot-N.png
#include <chrono>
#include <cstdio>
#include <fstream>
#include <map>
#include <string>
#include <vector>

#include "natives.h"
#include "../src/tasks.h"
#include "../src/timeline.h"
#include "../src/police.h"
#include "../src/clothes.h"
#include "../src/world.h"

namespace {
HMODULE g_module;
char g_line[512];
#define LOG(...) (snprintf(g_line, sizeof(g_line), "Lab: " __VA_ARGS__), logLine(g_line))

struct Seen { Vector3 pos, head; bool dead, vehicle; float body; bool object = false, broken = false, engine = false; Vector3 rot{}; float doors[6] = {}; int lock = 0; bool siren = false; };
std::map<Entity, Seen, EntityOrder> g_mark;

double now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

std::wstring beside(const wchar_t* name) {
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(GetModuleHandleW(L"ViceHook.dll"), path, MAX_PATH);
    return std::wstring(path).substr(0, std::wstring(path).rfind(L'\\') + 1) + name;
}

std::map<Entity, Seen, EntityOrder> look() {
    static Entity found[4096];
    std::map<Entity, Seen, EntityOrder> out;
    const Vector3 here = ENTITY::GET_ENTITY_COORDS(PLAYER::PLAYER_PED_ID(), TRUE);
    for (const int kind : {VH_WORLD_PEDS, VH_WORLD_VEHICLES, VH_WORLD_OBJECTS}) {
        const int count = std::min(worldGetAll(kind, found, 4096), 4096);
        for (int i = 0; i < count; i++) {
            const Entity e = found[i];
            Seen s{ENTITY::GET_ENTITY_COORDS(e, TRUE), {}, ENTITY::IS_ENTITY_DEAD(e) != 0, kind == VH_WORLD_VEHICLES, 0};
            if (distance(s.pos, here) > 100) continue;
            s.rot = ENTITY::GET_ENTITY_ROTATION(e, 2);
            if (s.vehicle) {
                s.body = VEHICLE::GET_VEHICLE_BODY_HEALTH(e), s.engine = world::engineOn(e);
                s.lock = VEHICLE::GET_VEHICLE_DOOR_LOCK_STATUS(e), s.siren = VEHICLE::IS_VEHICLE_SIREN_ON(e);
                for (int d = 0; d < 6; d++) s.doors[d] = VEHICLE::GET_VEHICLE_DOOR_ANGLE_RATIO(e, d);
            } else if (kind == VH_WORLD_OBJECTS) {
                if (ENTITY::IS_ENTITY_ATTACHED(e)) continue;
                s.object = true, s.broken = OBJECT::HAS_OBJECT_BEEN_BROKEN(e, FALSE);
            } else if (ENTITY::DOES_ENTITY_HAVE_DRAWABLE(e)) s.head = PED::GET_PED_BONE_COORDS(e, 31086, Vector3{0, 0, 0});  // the head
            out[e] = s;
        }
    }
    return out;
}

void compare() {
    int count = 0, gone = 0, dead = 0, worse = 0;
    float farthest = 0, sum = 0, head = 0;
    int objects = 0, moved = 0, broken = 0, lost = 0, engines = 0, doors = 0, others = 0, told = 0, extra = 0;
    const auto current = look();
    for (const auto& [e, s] : current) extra += s.object && !g_mark.count(e);
    for (const auto& [e, then] : g_mark) {
        const auto it = current.find(e);
        if (it == current.end()) { (then.object ? lost : gone)++; continue; }
        const float d = distance(it->second.pos, then.pos);
        if (then.object) {
            const Vector3 spin = spinBetween(then.rot, it->second.rot, 1);
            const float turn = std::hypot(spin.x, spin.y, spin.z);
            objects++;
            const bool off = d > 0.05f || turn > 0.05f, brokenNow = it->second.broken && !then.broken;
            moved += off, broken += brokenNow;
            if ((off || brokenNow) && told++ < 12) LOG("compare: object %llx at %.1f %.1f %.1f, %.2f m and %.2f rad off%s", e.b, then.pos.x, then.pos.y, then.pos.z, d, turn, brokenNow ? ", broken" : "");
            continue;
        }
        if (then.vehicle) {
            engines += it->second.engine != then.engine;
            others += it->second.lock != then.lock || it->second.siren != then.siren;
            for (int i = 0; i < 6; i++) doors += std::fabs(it->second.doors[i] - then.doors[i]) > 0.05f;
        }
        count++, sum += d, farthest = std::max(farthest, d);
        if (!then.vehicle) head = std::max(head, distance(it->second.head, then.head));
        dead += it->second.dead && !then.dead;
        worse += it->second.body < then.body - 1;
    }
    LOG("compare: %d things, %.2f m off on average, %.2f at most, heads %.2f at most, %d gone, %d still dead, %d still damaged",
        count, count ? sum / count : 0, farthest, head, gone, dead, worse);
    LOG("compare: %d objects, %d out of place, %d broken, %d lost, %d more than then; %d engines, %d doors, %d locks or sirens not as then", objects, moved, broken, lost, extra, engines, doors, others);
}

Ped g_victim{};
bool g_spawned;

void victim() {
    const Ped e = g_victim;
    if (!e.valid() || !ENTITY::DOES_ENTITY_EXIST(e)) { LOG("victim: gone"); return; }
    const Vector3 at = ENTITY::GET_ENTITY_COORDS(e, TRUE), me = ENTITY::GET_ENTITY_COORDS(PLAYER::PLAYER_PED_ID(), TRUE);
    const Vector3 foot = PED::GET_PED_BONE_COORDS(e, 14201, Vector3{0, 0, 0}), head = PED::GET_PED_BONE_COORDS(e, 31086, Vector3{0, 0, 0});
    const Vector3 turn = ENTITY::GET_ENTITY_ROTATION(e, 2);
    LOG("victim: at %.2f %.2f %.2f, above ground %.2f, foot %.2f, head %.2f, lean %.2f %.2f, dead %d, health %d, ragdoll %d, %.0f m from me",
        at.x, at.y, at.z, ENTITY::GET_ENTITY_HEIGHT_ABOVE_GROUND(e, FALSE), foot.z - at.z, head.z - at.z, turn.x, turn.y, ENTITY::IS_ENTITY_DEAD(e) != 0,
        ENTITY::GET_ENTITY_HEALTH(e), PED::IS_PED_RAGDOLL(e) != 0, distance(at, me));
}

Vehicle g_cars[2];

// 1: a loose object nearby is fixed on the first test car; 2: it falls off and the car's doors open; 0: where all that is now.
void cargo(int step) {
    static Entity load, all[4096];
    const Vehicle c = g_cars[0];
    if (!c.valid() || !ENTITY::DOES_ENTITY_EXIST(c)) { LOG("cargo: no car"); return; }
    if (step == 1) {
        const int count = std::min(worldGetAll(VH_WORLD_OBJECTS, all, 4096), 4096);
        const Vector3 at = ENTITY::GET_ENTITY_COORDS(c, TRUE);
        float best = 60;
        load = Entity{};
        for (int i = 0; i < count; i++) {
            const float d = distance(ENTITY::GET_ENTITY_COORDS(all[i], TRUE), at);
            if (d < best && !ENTITY::IS_ENTITY_ATTACHED(all[i])) best = d, load = all[i];
        }
        if (!load.valid()) { LOG("cargo: nothing to load"); return; }
        ENTITY::SET_ENTITY_AS_MISSION_ENTITY(load, TRUE, TRUE);
        ENTITY::ATTACH_ENTITY_TO_ENTITY(load, c, 0, Vector3{0.2f, -1.0f, 1.6f}, Vector3{0.1f, 0.2f, 0.7f}, FALSE, FALSE, TRUE, FALSE, 2);
    } else if (step == 2) {
        ENTITY::DETACH_ENTITY(load, TRUE, TRUE);
        ENTITY::SET_ENTITY_VELOCITY(load, Vector3{3.0f, 1.0f, 5.0f});
        for (int i = 0; i < 2; i++) VEHICLE::SET_VEHICLE_DOOR_OPEN(c, i, FALSE, FALSE);
    }
    const Vector3 o = ENTITY::GET_OFFSET_FROM_ENTITY_GIVEN_WORLD_COORDS(c, ENTITY::GET_ENTITY_COORDS(load, TRUE)), r = ENTITY::GET_ENTITY_ROTATION(load, 2);
    LOG("cargo %d: attached %d, on the car at %.2f %.2f %.2f, turned %.2f %.2f %.2f, doors %.2f %.2f", step, ENTITY::IS_ENTITY_ATTACHED(load) != 0, o.x, o.y, o.z, r.x, r.y, r.z,
        VEHICLE::GET_VEHICLE_DOOR_ANGLE_RATIO(c, 0), VEHICLE::GET_VEHICLE_DOOR_ANGLE_RATIO(c, 1));
}

// What hangs on the vehicles within RADIUS (remembered: said again once it has come off), and their doors.
void loads(float radius) {
    static Entity all[4096];
    static std::map<Entity, Entity, EntityOrder> known;
    const Vector3 here = ENTITY::GET_ENTITY_COORDS(PLAYER::PLAYER_PED_ID(), TRUE);
    const int count = std::min(worldGetAll(VH_WORLD_OBJECTS, all, 4096), 4096);
    for (int i = 0; i < count; i++) {
        if (distance(ENTITY::GET_ENTITY_COORDS(all[i], TRUE), here) > radius || !ENTITY::IS_ENTITY_ATTACHED(all[i])) continue;
        Entity on = ENTITY::GET_ENTITY_ATTACHED_TO(all[i]);
        if (on.valid() && ENTITY::IS_ENTITY_A_VEHICLE(on)) known[all[i]] = on;
    }
    static world::Near found[512];
    const int vehicles = world::around(VH_WORLD_VEHICLES, here, radius, found, 512);
    for (int i = 0; i < vehicles; i++) {
        const Entity v = found[i].e;
        float sx = -1, sy = -1;
        GRAPHICS::GET_SCREEN_COORD_FROM_WORLD_COORD(ENTITY::GET_ENTITY_COORDS(v, TRUE), reinterpret_cast<Any>(&sx), reinterpret_cast<Any>(&sy));
        { const Vector3 q = ENTITY::GET_ENTITY_COORDS(v, TRUE); LOG("load: seen %llx screen %.2f %.2f at %.1f %.1f %.1f", v.b, sx, sy, q.x, q.y, q.z); }
        if (!ENTITY::IS_ENTITY_ATTACHED(v)) continue;
        const Entity on = ENTITY::GET_ENTITY_ATTACHED_TO(v);
        const Vector3 p = ENTITY::GET_ENTITY_COORDS(v, TRUE);
        LOG("load: vehicle %llx on %llx (vehicle %d) at %.2f %.2f %.2f", v.b, on.b, on.valid() && ENTITY::IS_ENTITY_A_VEHICLE(on), p.x, p.y, p.z);
    }
    std::map<Entity, int, EntityOrder> cars;
    for (const auto& [o, c] : known) {
        if (!ENTITY::DOES_ENTITY_EXIST(c)) continue;
        cars[c]++;
        if (!ENTITY::DOES_ENTITY_EXIST(o)) { LOG("load: %llx of %llx gone", o.b, c.b); continue; }
        const Vector3 p = ENTITY::GET_OFFSET_FROM_ENTITY_GIVEN_WORLD_COORDS(c, ENTITY::GET_ENTITY_COORDS(o, TRUE));
        LOG("load: %llx of %llx attached %d at %.2f %.2f %.2f", o.b, c.b, ENTITY::IS_ENTITY_ATTACHED(o) != 0, p.x, p.y, p.z);
    }
    for (const auto& [c, n] : cars) {
        const Vector3 p = ENTITY::GET_ENTITY_COORDS(c, TRUE);
        LOG("load: car %llx has %d at %.2f %.2f %.2f, dead %d, body %.2f, doors %.2f %.2f %.2f %.2f", c.b, n, p.x, p.y, p.z, ENTITY::IS_ENTITY_DEAD(c) != 0, VEHICLE::GET_VEHICLE_BODY_HEALTH(c),
            VEHICLE::GET_VEHICLE_DOOR_ANGLE_RATIO(c, 0), VEHICLE::GET_VEHICLE_DOOR_ANGLE_RATIO(c, 1), VEHICLE::GET_VEHICLE_DOOR_ANGLE_RATIO(c, 2), VEHICLE::GET_VEHICLE_DOOR_ANGLE_RATIO(c, 3));
    }
}

// Every ped within RADIUS: what it does, where, and in which car.
void who(float radius) {
    static world::Near found[512];
    const Vector3 here = ENTITY::GET_ENTITY_COORDS(PLAYER::PLAYER_PED_ID(), TRUE);
    const int count = world::around(VH_WORLD_PEDS, here, radius, found, 512);
    int best = 0;
    Vector3 crowd = here;
    for (int i = 0; i < count; i++) {
        const Vector3 p = ENTITY::GET_ENTITY_COORDS(found[i].e, TRUE);
        const tasks::Doing d = tasks::read(found[i].e, nullptr, false);
        const Vehicle v = PED::GET_VEHICLE_PED_IS_USING(found[i].e, FALSE);
        int near_ = 0;
        for (int k = 0; k < count; k++) near_ += distance(p, ENTITY::GET_ENTITY_COORDS(found[k].e, TRUE)) < 20 && !PED::IS_PED_IN_ANY_VEHICLE(found[k].e, FALSE, FALSE, FALSE);
        if (near_ > best) best = near_, crowd = p;
        LOG("who: %llx %x/%d %08x at %.2f %.2f %.2f car %llx group %x flee %d fight %d", found[i].e.b, d.type, d.slot, d.chain, p.x, p.y, p.z, v.valid() ? v.b : 0,
            PED::GET_PED_RELATIONSHIP_GROUP_HASH(found[i].e), PED::IS_PED_FLEEING(found[i].e) != 0, PED::IS_PED_IN_COMBAT(found[i].e, PLAYER::PLAYER_PED_ID()) != 0);
    }
    LOG("who: %d peds, %d together at %.1f %.1f %.1f", count, best, crowd.x, crowd.y, crowd.z);
}

void parts(float radius) {
    static Entity found[4096];
    const Vector3 here = ENTITY::GET_ENTITY_COORDS(g_cars[0].valid() && ENTITY::DOES_ENTITY_EXIST(g_cars[0]) ? g_cars[0] : PLAYER::PLAYER_PED_ID(), TRUE);
    for (const Vehicle& c : g_cars) {
        if (!c.valid() || !ENTITY::DOES_ENTITY_EXIST(c)) { LOG("parts: car gone"); continue; }
        const Vector3 p = ENTITY::GET_ENTITY_COORDS(c, TRUE);
        LOG("parts: car %llx at %.2f %.2f %.2f, dead %d, body %.2f, off %d, loose %.2f, model %llx", c.b, p.x, p.y, p.z, ENTITY::IS_ENTITY_DEAD(c) != 0, VEHICLE::GET_VEHICLE_BODY_HEALTH(c),
            VEHICLE::GET_VEHICLE_NUM_OF_BROKEN_OFF_PARTS(c), VEHICLE::GET_VEHICLE_NUM_OF_BROKEN_LOOSEN_PARTS(c), vh::invoke<uint64_t>(0x6DEF2C9A2589560Cull, c));
    }
    const int count = std::min(worldGetAll(VH_WORLD_OBJECTS, found, 4096), 4096);
    int near_ = 0;
    size_t size = 0;
    for (int i = 0; i < count; i++) {
        const Vector3 p = ENTITY::GET_ENTITY_COORDS(found[i], TRUE);
        if (distance(p, here) > radius) continue;
        near_++;
        LOG("parts: %p %llx model %llx at %.2f %.2f %.2f, attached %d, visible %d", reinterpret_cast<void* (*)(const Entity*)>(static_cast<uint8_t*>(getGameImage(&size)) + 0x4372D0)(&found[i]), found[i].b, vh::invoke<uint64_t>(0x6DEF2C9A2589560Cull, found[i]), p.x, p.y, p.z,
            ENTITY::IS_ENTITY_ATTACHED(found[i]) != 0, ENTITY::IS_ENTITY_VISIBLE(found[i]) != 0);
    }
    LOG("parts: %d objects near, %d in the game", near_, count);
}

// The game's bone tags: ElfHash of the name % 0xFE8F + 0x170. Those of GTA V mean nothing here.
constexpr int kHeld = 0x1f1e, kHand = 0x590e;  // PH_R_HAND, SKEL_R_HAND
struct Carrier { Ped who; Object pack; bool down = false; int bone = -1; double look = 0; };
std::vector<Carrier> g_carriers;

// They are handed to the game at once: Rewind leaves the people of a script alone.
void beer(const Ped& me) {
    constexpr uint64_t kMen[] = {0x37E46824DE0001A9ull, 0x7059B405E39238C3ull, 0x338C29CB996D7D58ull, 0x37E46824DE0001A9ull};
    constexpr uint64_t kPacks[] = {0x669133015EE23D27ull, 0x8F8252DB856ED8F4ull, 0x22CABB3E8390326Eull};
    constexpr Hash kDrinks = 0x68AA60CBu;  // "stand drink male average"
    const Vector3 here = ENTITY::GET_ENTITY_COORDS(me, TRUE), eye = CAM::GET_GAMEPLAY_CAM_COORD();
    const float dx = here.x - eye.x, dy = here.y - eye.y, far_ = std::max(std::sqrt(dx * dx + dy * dy), 0.1f);
    for (int i = 0; i < 4; i++) {
        const float ahead = 6, side = i * 2.0f - 3.0f;
        Carrier c;
        if (!spawnPed(kMen[i], Vector3{here.x + (dx * ahead + dy * side) / far_, here.y + (dy * ahead - dx * side) / far_, here.z}, 0, &c.who)) {
            LOG("beer: man %d NO", i);
            continue;
        }
        if (i == 3) {
            TASK::TASK_START_SCENARIO_IN_PLACE_HASH(c.who, kDrinks, -1, TRUE, 0, ENTITY::GET_ENTITY_HEADING(c.who), FALSE);
        } else {
            const Vector3 at = ENTITY::GET_ENTITY_COORDS(c.who, TRUE);
            c.bone = PED::GET_PED_BONE_INDEX(c.who, kHeld);
            if (c.bone < 0) c.bone = PED::GET_PED_BONE_INDEX(c.who, kHand);
            if (c.bone >= 0 && spawnObject(kPacks[i], Vector3{at.x, at.y, at.z + 4.0f}, &c.pack)) {
                // It must touch nothing until it is let go: it broke on the man it was put in.
                ENTITY::SET_ENTITY_COLLISION(c.pack, FALSE, FALSE, FALSE);
                PHYSICS::SET_DISABLE_FRAG_DAMAGE(c.pack, TRUE);
                ENTITY::ATTACH_ENTITY_TO_ENTITY(c.pack, c.who, c.bone, Vector3{0, 0, 0}, Vector3{0, 0, 0}, FALSE, FALSE, FALSE, FALSE, 2);
                c.look = now() + 1;
                Entity ref = c.pack;
                ENTITY::SET_ENTITY_AS_NO_LONGER_NEEDED(reinterpret_cast<Any>(&ref));
                g_carriers.push_back(c);
            } else LOG("beer: pack %d NO, bone %d", i, c.bone);
            TASK::TASK_WANDER_STANDARD(c.who, 10.0f, 10);
        }
        Entity ref = c.who;
        ENTITY::SET_ENTITY_AS_NO_LONGER_NEEDED(reinterpret_cast<Any>(&ref));
    }
}

// The game does not let go of what a script put in a hand. Once a fall, and never on a frozen one: that is a rewind.
void carriers() {
    for (size_t i = 0; i < g_carriers.size();) {
        Carrier& c = g_carriers[i];
        if (!ENTITY::DOES_ENTITY_EXIST(c.who) || !ENTITY::DOES_ENTITY_EXIST(c.pack)) {
            g_carriers.erase(g_carriers.begin() + i);
            continue;
        }
        i++;
        if (c.look > 0 && now() > c.look) {
            c.look = 0;
            LOG("beer: bone %d, attached %d, broken %d, %.2f m from the hand", c.bone, ENTITY::IS_ENTITY_ATTACHED(c.pack) != 0, OBJECT::HAS_OBJECT_BEEN_BROKEN(c.pack, FALSE) != 0,
                distance(ENTITY::GET_ENTITY_COORDS(c.pack, TRUE), ENTITY::GET_WORLD_POSITION_OF_ENTITY_BONE(c.who, c.bone)));
        }
        if (ENTITY::_IS_ENTITY_FROZEN(c.who)) continue;
        const bool down = PED::IS_PED_RAGDOLL(c.who) || ENTITY::IS_ENTITY_DEAD(c.who);
        if (down && !c.down && ENTITY::IS_ENTITY_ATTACHED(c.pack)) {
            ENTITY::DETACH_ENTITY(c.pack, TRUE, TRUE);
            ENTITY::SET_ENTITY_COLLISION(c.pack, TRUE, TRUE, FALSE);
            ENTITY::SET_ENTITY_DYNAMIC(c.pack, TRUE);
            PHYSICS::ACTIVATE_PHYSICS(c.pack);
            LOG("beer: a pack dropped");
        }
        c.down = down;
    }
}

bool gameInFront() {
    DWORD process = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &process);
    return process == GetCurrentProcessId();
}

void main_() {
    LOG("loaded");
    const std::wstring file = beside(L"RewindLab.txt");
    bool god = false, keyWas = false;
    double looked = 0, release = 0, watch = 0, told = 0;
    for (;; WAIT(0)) {
        const double t = now();
        if (god) ENTITY::SET_ENTITY_INVINCIBLE(PLAYER::PLAYER_PED_ID(), TRUE);
        if (release > 0 && t >= release) {
            keybd_event(VK_OEM_3, 0, KEYEVENTF_KEYUP, 0);
            release = 0;
        }
        carriers();
        const bool key = (GetAsyncKeyState('B') & 0x8000) && gameInFront();
        if (key && !keyWas) beer(PLAYER::PLAYER_PED_ID());
        keyWas = key;
        if (t < watch && t - told >= 0.5) told = t, victim();
        if (t - looked < 0.05) continue;
        looked = t;
        std::ifstream in(file);
        std::string word;
        if (!(in >> word)) continue;
        float a = 0, b = 0;
        in >> a >> b;
        in.close();
        std::ofstream(file, std::ios::trunc);
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (word == "mark") {
            g_mark = look();
            LOG("mark: %d things", static_cast<int>(g_mark.size()));
        } else if (word == "compare") {
            compare();
        } else if (word == "boom") {
            // Ahead of the camera, which stays put when the player turns.
            const Vector3 here = ENTITY::GET_ENTITY_COORDS(me, TRUE), eye = CAM::GET_GAMEPLAY_CAM_COORD();
            const float dx = here.x - eye.x, dy = here.y - eye.y, far_ = std::max(std::sqrt(dx * dx + dy * dy), 0.1f);
            const Vector3 at{here.x + dx / far_ * b, here.y + dy / far_ * b, here.z};
            FIRE::ADD_EXPLOSION(at, static_cast<int>(a), 1.0f, TRUE, FALSE, 0.0f);
            LOG("boom %d", static_cast<int>(a));
        } else if (word == "blast") {  // blast X Y: a sticky bomb there, at the player's height; look there too
            const Vector3 here = ENTITY::GET_ENTITY_COORDS(me, TRUE);
            FIRE::ADD_EXPLOSION(Vector3{a, b, here.z}, 2, 1.0f, TRUE, FALSE, 0.0f);
            LOG("blast %.1f %.1f", a, b);
        } else if (word == "kill") {
            const Vector3 here = ENTITY::GET_ENTITY_COORDS(me, TRUE);
            Entity best{};
            float nearest = 1000;
            for (const auto& [e, s] : look())
                if (!s.vehicle && !s.dead && !(e == me) && distance(s.pos, here) < nearest) best = e, nearest = distance(s.pos, here);
            g_victim = best;
            if (best.valid()) ENTITY::SET_ENTITY_HEALTH(best, 0, Entity{}, FALSE, FALSE);
            LOG("kill: %.0f m away", nearest);
        } else if (word == "car") {
            const Vector3 here = ENTITY::GET_ENTITY_COORDS(me, TRUE);
            Seen best{};
            float nearest = 1000;
            for (const auto& [e, s] : look())
                if (s.vehicle && !s.dead && distance(s.pos, here) < nearest) best = s, nearest = distance(s.pos, here);
            if (nearest < 1000) FIRE::ADD_EXPLOSION(best.pos, 0, 1.0f, TRUE, FALSE, 0.0f);
            LOG("car: %.0f m away, body %.0f", nearest, best.body);
        } else if (word == "massacre") {
            int n = 0;
            for (const auto& [e, s] : look())
                if (!s.vehicle && !s.dead && !(e == me)) ENTITY::SET_ENTITY_HEALTH(e, 0, Entity{}, FALSE, FALSE), n++;
            LOG("massacre: %d", n);
        } else if (word == "sunk") {
            // Since the mark: who is lower than they were, or stands in the ground.
            int walking = 0, dead = 0, sunk = 0;
            for (const auto& [e, s] : look()) {
                if (s.vehicle || PED::IS_PED_IN_ANY_VEHICLE(e, FALSE, FALSE, FALSE)) continue;
                const float high = ENTITY::GET_ENTITY_HEIGHT_ABOVE_GROUND(e, FALSE);
                const auto then = g_mark.find(e);
                const float fell = then == g_mark.end() ? 0 : then->second.pos.z - s.pos.z;
                const bool limp = PED::IS_PED_RAGDOLL(e);
                (s.dead ? dead : walking)++;
                if (s.dead && then != g_mark.end() && !then->second.dead)
                    LOG("lost: %s at %.1f %.1f %.1f, above ground %.2f, moved %.1f", PED::IS_PED_HUMAN(e) ? "human" : "animal", s.pos.x, s.pos.y, s.pos.z, high, distance(s.pos, then->second.pos));
                if (high < 0 || (!limp && !s.dead && high < 0.6f && ENTITY::GET_ENTITY_HEALTH(e) >= 100) || fell > 1.5f) {
                    sunk++;
                    LOG("sunk: at %.1f %.1f %.1f, above ground %.2f, fell %.2f, dead %d, ragdoll %d, health %d", s.pos.x, s.pos.y, s.pos.z, high, fell, s.dead, limp, ENTITY::GET_ENTITY_HEALTH(e));
                }
            }
            LOG("sunk: %d of %d on foot and %d dead", sunk, walking, dead);
        } else if (word == "spawn") {
            const Vector3 here = ENTITY::GET_ENTITY_COORDS(me, TRUE), eye = CAM::GET_GAMEPLAY_CAM_COORD();
            const float dx = here.x - eye.x, dy = here.y - eye.y, far_ = std::max(std::sqrt(dx * dx + dy * dy), 0.1f);
            if (g_victim.valid() && ENTITY::DOES_ENTITY_EXIST(g_victim) && g_spawned) ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&g_victim));
            g_spawned = spawnPed(0x338C29CB996D7D58ull, Vector3{here.x + (dx * a + dy * b) / far_, here.y + (dy * a - dx * b) / far_, here.z}, 0, &g_victim);
            LOG("spawn: %s", g_spawned ? "yes" : "NO");
        } else if (word == "ghost") {  // a copy of the player A metres ahead, see-through by B (0 to 255); ghost 0: gone
            static Ped ghost{};
            if (ghost.valid() && ENTITY::DOES_ENTITY_EXIST(ghost)) ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&ghost));
            ghost = {};
            if (a > 0) {
                const Vector3 at = ENTITY::GET_ENTITY_COORDS(me, TRUE), on = ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(me, Vector3{0, a, 0});
                const uint32_t outfit = outfitSave(me);
                const bool made = spawnPedOutfit(vh::invoke<uint64_t>(0x6DEF2C9A2589560Cull, me), on, 0, outfit, &ghost);
                if (outfit) outfitRelease(outfit);
                if (ghost.valid()) {
                    ENTITY::SET_ENTITY_COLLISION(ghost, FALSE, FALSE, FALSE);
                    ENTITY::FREEZE_ENTITY_POSITION(ghost, TRUE);
                    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(ghost, Vector3{on.x, on.y, at.z}, FALSE, FALSE, FALSE, 0);
                    ENTITY::SET_ENTITY_ALPHA(ghost, static_cast<int>(b), FALSE);
                    PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(ghost, TRUE);
                    g_victim = ghost;
                }
                LOG("ghost: outfit %u, made %d", outfit, made);
            }
        } else if (word == "glow") {
            PED::SET_PED_EMISSIVE_SCALE(g_victim, a);
            LOG("glow %.1f, present seen %d", a, presentSeen());
        } else if (word == "knock") {
            ENTITY::SET_ENTITY_HEALTH(g_victim, 5000, Entity{}, FALSE, FALSE);
            Vector3 at = ENTITY::GET_ENTITY_COORDS(g_victim, TRUE);
            at.x += 0.8f, at.z -= 0.8f;
            FIRE::ADD_EXPLOSION(at, 0, 0.3f, TRUE, FALSE, 0.0f);
        } else if (word == "beer") {
            beer(me);
        } else if (word == "fell") {
            ENTITY::SET_ENTITY_HEALTH(g_victim, 0, Entity{}, FALSE, FALSE);
        } else if (word == "victim") {
            watch = now() + a;
        } else if (word == "give") {
            // Keys from ViceMenu's weapon list. Finite ammo (20) so rewind ammo recovery (+1) is clearly testable.
            constexpr struct { const char* name; uint32_t key; } kKit[] = {{"frag grenade", 0xC24E18BF}, {"molotov", 0x517AB3F0},
                {"sticky bomb", 0x25EAE03C}, {"grenade launcher", 0x7115D13A}, {"rocket launcher", 0x1FEF3CBD}};
            for (const auto& w : kKit) {
                if (a == 1 && w.key != 0x25EAE03C) continue;  // give 1: the sticky bomb alone, in hand
                const BOOL got = giveWeapon(me, w.key);
                WEAPON::SET_PED_INFINITE_AMMO(me, FALSE, w.key);
                const Hash ammoType = WEAPON::GET_PED_AMMO_TYPE_FROM_WEAPON(me, w.key);
                if (ammoType) WEAPON::SET_PED_AMMO_BY_TYPE(me, ammoType, 20, 0);
                LOG("give: %s, %s (finite 20)", w.name, got ? "yes" : "NO");
                if (a == 1) for (int slot = 0; slot < 3; slot++) WEAPON::SET_CURRENT_PED_WEAPON(me, w.key, TRUE, slot, FALSE, FALSE, 0);
            }
        } else if (word == "stick") {  // stick N: N real sticky bombs of the player's on the first test car
            const Vector3 at = ENTITY::GET_ENTITY_COORDS(g_cars[0], TRUE);
            for (int i = 0; i < std::max(static_cast<int>(a), 1); i++)
                MISC::SHOOT_SINGLE_BULLET_BETWEEN_COORDS(Vector3{at.x + 0.3f * i, at.y, at.z + 3}, Vector3{at.x + 0.3f * i, at.y, at.z}, 0, TRUE, 0x25EAE03C, me, TRUE, 30.0f, FALSE);
            LOG("stick: %d", static_cast<int>(a));
        } else if (word == "setoff") {  // as the detonator would: one blast on the first test car
            FIRE::ADD_OWNED_EXPLOSION(me, ENTITY::GET_ENTITY_COORDS(g_cars[0], TRUE), 2, 1.0f, TRUE, FALSE, 0.0f);
            LOG("setoff");
        } else if (word == "bombs") {  // what lies about, and how the first test car is
            Entity found[32];
            const int n = world::projectiles(ENTITY::GET_ENTITY_COORDS(me, TRUE), 60, found, 32);
            for (int i = 0; i < n; i++) {
                const Vector3 p = ENTITY::GET_ENTITY_COORDS(found[i], TRUE);
                if (ENTITY::IS_ENTITY_VISIBLE(found[i])) LOG("bombs: %llx %.1f %.1f %.1f, by a ped %d, attached %d, on the car %d, visible %d", found[i].b, p.x, p.y, p.z, ENTITY::IS_ENTITY_ATTACHED_TO_ANY_PED(found[i]), ENTITY::IS_ENTITY_ATTACHED(found[i]), ENTITY::GET_ENTITY_ATTACHED_TO(found[i]) == g_cars[0], ENTITY::IS_ENTITY_VISIBLE(found[i]));
            }
            for (int i = 0; i < n && a == 9; i++) ENTITY::SET_ENTITY_AS_MISSION_ENTITY(found[i], TRUE, TRUE), ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&found[i]));  // bombs 9: all gone
            LOG("bombs: %d; car dead %d, engine %.0f, tank %.0f, body %.0f, burns %d", n, ENTITY::IS_ENTITY_DEAD(g_cars[0]), VEHICLE::GET_VEHICLE_ENGINE_HEALTH(g_cars[0]), VEHICLE::GET_VEHICLE_PETROL_TANK_HEALTH(g_cars[0]), VEHICLE::GET_VEHICLE_BODY_HEALTH(g_cars[0]), FIRE::IS_ENTITY_ON_FIRE(g_cars[0]));
        } else if (word == "explode") {  // the first test car blows up; explode 1: is mended, and nothing else
            if (a == 1) VEHICLE::SET_VEHICLE_FIXED(g_cars[0]);
            else FIRE::ADD_EXPLOSION(ENTITY::GET_ENTITY_COORDS(g_cars[0], TRUE), 7, 5.0f, TRUE, FALSE, 0.0f), FIRE::ADD_EXPLOSION(ENTITY::GET_ENTITY_COORDS(g_cars[0], TRUE), 2, 5.0f, TRUE, FALSE, 0.0f);
            LOG("explode: dead %d", ENTITY::IS_ENTITY_DEAD(g_cars[0]));
        } else if (word == "part") {  // part K N: N parts of the first test car from the Kth on, taken off and put back
            const auto all = world::partsOf(g_cars[0]);
            int off = 0, on = 0;
            for (size_t i = static_cast<size_t>(a); i < all.size() && i < static_cast<size_t>(a + b); i++) {
                off += removeVehiclePart(g_cars[0], all[i]) != FALSE;
                WAIT(0);
                on += addVehiclePart(g_cars[0], all[i]) != FALSE;
            }
            LOG("part: from %.0f, %d off, %d on, of %zu", a, off, on, all.size());
        } else if (word == "ride") {  // the player at the wheel of the first test car
            PED::SET_PED_INTO_VEHICLE(me, g_cars[0], -1);
            LOG("ride");
        } else if (word == "wheels") {  // the cars close by; wheels 1: mended first, wheels 2: wheels reset first
            for (const auto& [car, seen] : look()) {
                if (!seen.vehicle || distance(seen.pos, ENTITY::GET_ENTITY_COORDS(me, TRUE)) > 14) continue;
                if (a == 1) VEHICLE::SET_VEHICLE_FIXED(car);
                if (a == 2) VEHICLE::RESET_VEHICLE_WHEELS(car, TRUE);
                if (a == 3) VEHICLE::RESET_VEHICLE_WHEELS(car, FALSE);
                if (a == 4) for (int i = 0; i < 6; i++) VEHICLE::SET_VEHICLE_TYRE_FIXED(car, i);
                std::string line;
                for (int i = 0; i < 6; i++) line += std::to_string(VEHICLE::IS_VEHICLE_TYRE_BURST(car, i, FALSE)) + "/" + std::to_string(VEHICLE::IS_VEHICLE_TYRE_BURST(car, i, TRUE)) + " ";
                int whole = 0;
                const auto parts = world::partsOf(car);
                for (const auto& p : parts) whole += reinterpret_cast<const uint32_t&>(p) != 0;
                LOG("wheels: %llx %s parts %zu (%d not empty)%s", car.b, line.c_str(), parts.size(), whole, car == g_cars[0] ? " first test car" : "");
            }
        } else if (word == "train") {
            static Entity found[1024];
            const Vector3 here = ENTITY::GET_ENTITY_COORDS(me, TRUE);
            const int count = std::min(worldGetAll(VH_WORLD_VEHICLES, found, 1024), 1024);
            for (int i = 0; i < count; i++) {
                const float* speed = world::railSpeed(found[i]);
                if (!speed) continue;
                const Vector3 p = ENTITY::GET_ENTITY_COORDS(found[i], TRUE);
                LOG("train: %.2f %.2f %.2f, %.0f m away, speed %.2f", p.x, p.y, p.z, distance(p, here), *speed);
            }
        } else if (word == "forget") {  // no stars, and nothing known any more
            police::install();
            police::goTo(me, police::Known{});
        } else if (word == "police") {
            size_t size = 0;
            const uintptr_t game = reinterpret_cast<uintptr_t>(getGameImage(&size));
            
            const uintptr_t ped = reinterpret_cast<uintptr_t (*)(const Entity*)>(game + 0x526E340)(&me);
            const uint32_t id = *reinterpret_cast<uint32_t*>(ped + 0x9C);
            LOG("police: game %llx ped %llx id %x law %llx known %llx now %u", game, ped, id, reinterpret_cast<uintptr_t (*)(uint32_t)>(game + 0x4F68B80)(id),
                reinterpret_cast<uintptr_t (*)(uint32_t)>(game + 0xC7FF90)(id), *reinterpret_cast<uint32_t*>(game + 0xABBEF40));
        } else if (word == "worn") {  // the pieces on the model, and the wardrobe
            clothes::install();
            const auto on = clothes::pieces(me);
            for (const clothes::Piece& p : on) LOG("piece %08x category %08x key %d", p.item, p.category, p.key[11] == 0xFF);
            const auto all = clothes::wardrobe(me);
            for (size_t i = 0; i < all.size(); i++) LOG("owned %zu: %08x slot %08x%s", i, all[i].item, all[i].slot, all[i].worn ? " WORN" : "");
        } else if (word == "look") {  // 0: kept in a file (the wardrobe too); 1: put back from it
            clothes::install();
            const std::wstring kept = beside(L"RewindLab-look.txt");
            const auto all = clothes::wardrobe(me);
            if (a == 0) {
                std::ofstream out(kept);
                for (const clothes::Piece& p : clothes::pieces(me)) out << std::hex << p.item << ' ' << p.category << '\n';
                for (const clothes::Owned& o : all) if (o.worn) out << std::hex << o.item << " 0\n";
            } else {
                static clothes::Look then;
                then = {};
                std::ifstream from(kept);
                uint32_t item, category;
                while (from >> std::hex >> item >> category) {
                    if (category) then.pieces.push_back({item, category, {}});
                    else for (const clothes::Owned& o : all) if (o.item == item) then.worn.push_back(o.id);
                }
                LOG("look: %zu pieces, %zu worn", then.pieces.size(), then.worn.size());
                clothes::forget();
                const double t0 = GetTickCount64() / 1000.0;
                while (!clothes::goTo(me, then, GetTickCount64() / 1000.0)) WAIT(0);
                LOG("look: %.2f s", GetTickCount64() / 1000.0 - t0);
                for (int i = 0; i < 30; i++) {
                    int off = 0;
                    for (const auto& p : then.pieces) { const auto n = clothes::pieces(me); off += std::find(n.begin(), n.end(), p) == n.end(); }
                    LOG("look: %d missing of %zu, %zu on", off, then.pieces.size(), clothes::pieces(me).size());
                    WAIT(200);
                }
            }
        } else if (word == "wear") {
            clothes::install();
            const auto all = clothes::wardrobe(me);
            LOG("wear: %d", a >= 0 && a < all.size() && clothes::wear(me, all[static_cast<size_t>(a)]));
        } else if (word == "god") {
            god = a != 0;
            if (!god) ENTITY::SET_ENTITY_INVINCIBLE(me, FALSE);
        } else if (word == "drive") {
            const Vector3 here = ENTITY::GET_ENTITY_COORDS(me, TRUE);
            Entity best{};
            float nearest = 1000;
            for (const auto& [e, s] : look())
                if (s.vehicle && !s.dead && distance(s.pos, here) < nearest && !VEHICLE::GET_PED_IN_VEHICLE_SEAT(e, -1).valid() && VEHICLE::GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS(e) >= 1) best = e, nearest = distance(s.pos, here);
            if (best.valid()) PED::SET_PED_INTO_VEHICLE(me, best, -1), VEHICLE::SET_VEHICLE_ENGINE_ON(best, TRUE, TRUE, FALSE);
            LOG("drive: %.0f m away", nearest);
        } else if (word == "engine") {
            const Entity car = PED::GET_VEHICLE_PED_IS_USING(PLAYER::PLAYER_PED_ID(), FALSE);
            if (car.valid()) LOG("engine: %s, health %.2f, petrol %.2f, %.1f m/s", world::engineOn(car) ? "on" : "OFF",
                                 VEHICLE::GET_VEHICLE_ENGINE_HEALTH(car), world::fuel(car), ENTITY::GET_ENTITY_SPEED(car));
        } else if (word == "cars") {
            const Vector3 here = ENTITY::GET_ENTITY_COORDS(me, TRUE), eye = CAM::GET_GAMEPLAY_CAM_COORD();
            const float dx = here.x - eye.x, dy = here.y - eye.y, far_ = std::max(std::sqrt(dx * dx + dy * dy), 0.1f);
            for (int i = 0; i < 2; i++) {
                if (g_cars[i].valid() && ENTITY::DOES_ENTITY_EXIST(g_cars[i])) ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&g_cars[i]));
                g_cars[i] = Vehicle{};
                const float side = (i ? 0.5f : -0.5f) * b;
                const BOOL got = spawnVehicle(0x4892BE1F9E76DE37ull, Vector3{here.x + (dx * a + dy * side) / far_, here.y + (dy * a - dx * side) / far_, here.z}, 90.0f, &g_cars[i]);
                LOG("cars: %d %s", i, got ? "yes" : "NO");
            }
        } else if (word == "row") {
            // the cars around go; the player's, copied as the mod copies cars, from a camera above it: shot-901.png. The first is left as it is made.
            static Vehicle row[6];
            static Entity old[1024];
            const Entity car = PED::GET_VEHICLE_PED_IS_USING(me, FALSE);
            const Vector3 here = ENTITY::GET_ENTITY_COORDS(me, TRUE);
            for (int i = std::min(worldGetAll(VH_WORLD_VEHICLES, old, 1024), 1024); i-- > 0;) {
                const Vector3 p = ENTITY::GET_ENTITY_COORDS(old[i], TRUE);
                if (old[i] == car || distance(p, here) > 35 || p.z < here.z - 10) continue;
                ENTITY::SET_ENTITY_AS_MISSION_ENTITY(old[i], TRUE, TRUE), ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&old[i]));
            }
            for (int i = 0; i < 6; i++) {
                spawnVehicle(vh::invoke<uint64_t>(0x6DEF2C9A2589560Cull, car), Vector3{here.x + 3.4f * (i % 3 - 1), here.y + 10 + 7 * (i / 3), here.z}, 0, &row[i]);
                ENTITY::FREEZE_ENTITY_POSITION(row[i], TRUE);
                if (i) world::dress(row[i], world::partsOf(car));
            }
            CAM::SET_CAM_ACTIVE(CAM::CREATE_CAMERA_WITH_PARAMS(0x019286A9, Vector3{here.x, here.y + 1, here.z + 5}, Vector3{-0.35f, 0, 0}, 60, TRUE, 2), TRUE);
            CAM::RENDER_SCRIPT_CAMS(TRUE, FALSE, 0, TRUE, FALSE, 0);
            WAIT(3000);
            captureScreen("shot-901.png", TRUE);
            WAIT(500);
            CAM::RENDER_SCRIPT_CAMS(FALSE, FALSE, 0, TRUE, FALSE, 0);
            for (Vehicle& v : row) ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&v));
            LOG("row: done");
        } else if (word == "vanish") {
            static Entity found[1024];
            int gone = 0;
            for (int i = std::min(worldGetAll(VH_WORLD_VEHICLES, found, 1024), 1024); i-- > 0;) {
                Entity e = found[i];
                if (e == PED::GET_VEHICLE_PED_IS_USING(me, FALSE) || ENTITY::IS_ENTITY_A_MISSION_ENTITY(e)) continue;
                Entity driver = VEHICLE::GET_PED_IN_VEHICLE_SEAT(e, -1);
                ENTITY::SET_ENTITY_AS_MISSION_ENTITY(e, TRUE, TRUE);
                ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&e));
                if (driver.valid()) ENTITY::SET_ENTITY_AS_MISSION_ENTITY(driver, TRUE, TRUE), ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&driver));
                gone++;
            }
            LOG("vanish: %d", gone);
        } else if (word == "door") {
            for (const Vehicle& c : g_cars) if (c.valid() && ENTITY::DOES_ENTITY_EXIST(c)) VEHICLE::SET_VEHICLE_DOOR_BROKEN(c, 0, FALSE);
        } else if (word == "home") {
            ENTITY::SET_ENTITY_COORDS_NO_OFFSET(me, Vector3{-6539.0f, 3593.5f, 4.8f}, FALSE, FALSE, FALSE, 0.0f);
        } else if (word == "clean") {
            static Entity found[4096];
            const int count = std::min(worldGetAll(VH_WORLD_OBJECTS, found, 4096), 4096);
            int tried = 0, left = 0;
            std::vector<Entity> all;
            for (int i = 0; i < count; i++) {
                const uint64_t model = vh::invoke<uint64_t>(0x6DEF2C9A2589560Cull, found[i]);
                if (model != 0x4892BE1F9E76DE37ull && model != 0xFCF46590AC14F243ull) continue;
                all.push_back(found[i]);
                Entity e = found[i];
                if (a != 0) ENTITY::SET_ENTITY_AS_MISSION_ENTITY(e, TRUE, TRUE);
                ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&e));
                tried++;
            }
            // The test cars of earlier runs too, those nobody drives.
            const int cars = std::min(worldGetAll(VH_WORLD_VEHICLES, found, 4096), 4096);
            for (int i = 0; i < cars; i++) {
                if (vh::invoke<uint64_t>(0x6DEF2C9A2589560Cull, found[i]) != 0x4892BE1F9E76DE37ull || VEHICLE::GET_PED_IN_VEHICLE_SEAT(found[i], -1).valid()) continue;
                all.push_back(found[i]);
                Entity e = found[i];
                ENTITY::SET_ENTITY_AS_MISSION_ENTITY(e, TRUE, TRUE);
                ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&e));
                tried++;
            }
            WAIT(200);
            for (const Entity& e : all) left += ENTITY::DOES_ENTITY_EXIST(e) != 0;
            LOG("clean: %d deleted, %d still there", tried, left);
        } else if (word == "cargo") {
            cargo(static_cast<int>(a));
        } else if (word == "loads") {
            loads(a);
        } else if (word == "who") {
            who(a);
        } else if (word == "parts") {
            parts(a);
        } else if (word == "hold") {
            keybd_event(VK_OEM_3, 0, 0, 0);
            release = now() + a;
        } else if (word == "shot") {
            char name[64];
            snprintf(name, sizeof(name), "shot-%d.png", static_cast<int>(a));
            captureScreen(name, TRUE);
            const Vector3 here = ENTITY::GET_ENTITY_COORDS(PLAYER::PLAYER_PED_ID(), TRUE), eye = CAM::GET_FINAL_RENDERED_CAM_COORD(), turn = CAM::GET_FINAL_RENDERED_CAM_ROT(2);
            char where[200];
            snprintf(where, sizeof(where), "Lab: %s, player %.2f %.2f %.2f, camera %.2f %.2f %.2f turned %.2f %.2f %.2f, fov %.1f", name, here.x, here.y, here.z, eye.x, eye.y, eye.z, turn.x, turn.y, turn.z,
                     CAM::GET_FINAL_RENDERED_CAM_FOV());
            logLine(where);
        }
    }
}
}  // namespace

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_module = module;
        scriptRegister(module, main_);
    } else if (reason == DLL_PROCESS_DETACH) {
        scriptUnregister(module);
    }
    return TRUE;
}
