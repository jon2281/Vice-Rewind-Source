// Called on the game script fiber. Nothing here edits tasks or police state.
// All delayed work must end before the existing post-rewind event guard expires.
using SeatSlot = seat_guard::Slot<Entity>;
seat_guard::Batch<Entity> seatFollow;
struct SeatCounts {
    unsigned exact = 0, missing = 0, occupied = 0, moved = 0, detached = 0, players = 0;
    unsigned tried = 0, held = 0, settled = 0, fixed = 0, left = 0, unresolved = 0;
    unsigned blocked = 0, invalid = 0, expired = 0;
};
SeatCounts seatReport;
bool seatNativeChecks = false, seatFreeRoam = false;

bool seatChecksSupported() {
    // Optional checks for the one delayed write. Lack of support means read-only.
    const uint64_t checks[] = {
        0xA03313B33C26950Bull, // IS_ENTITY_A_VEHICLE
        0x73934974EDACB3CBull, // IS_PED_A_PLAYER
        0xA912A57F27C6BAF8ull, // IS_PED_FATALLY_INJURED
        0xA8DDB87144F9D4D4ull, // IS_PED_GETTING_INTO_A_VEHICLE
        0x9959D871B7A60E03ull, // IS_PED_IN_COMBAT
        0xE2049E25B51B006Eull, // IS_PED_JACKING
        0x53852E42645E00E9ull, // IS_THIS_MODEL_A_CAR
        0x355B131B1FAD3E4Eull, // IS_VEHICLE_SEAT_FREE
        0x31DA83C1E4283C8Eull, // IS_ENTITY_ON_FIRE
    };
    for (const auto id : checks) if (!nativeExists(id)) return false;
    return true;
}

bool availableSeat(Ped p, Vehicle car, int index) {
    if (!seat_guard::recorded(index)) return false;
    return seat_guard::canPlace(p, VEHICLE::GET_PED_IN_VEHICLE_SEAT(car, index), index);
}

void countSeat(const Active& a, const State& s, double cursor, float distanceSq,
               Vehicle playerCar, int& unseated) {
    const Ped p = a.e;
    const Vehicle car = s.vehicle;
    const bool humanPlayer = p == g_player;
    if (!seat_guard::recorded(s.seat) || !ENTITY::DOES_ENTITY_EXIST(car)) {
        ++unseated;
        ++seatReport.missing;
        if (humanPlayer) ++seatReport.players;
        return;
    }
    const Ped rider = VEHICLE::GET_PED_IN_VEHICLE_SEAT(car, s.seat);
    const bool sitting = seated(p, car);
    const bool exact = sitting && rider == p;
    if (exact) ++seatReport.exact;
    else {
        ++unseated;
        if (humanPlayer) ++seatReport.players;
        if (rider.valid() && rider != p) { ++seatReport.occupied; return; }
        if (sitting) { ++seatReport.moved; return; }
        ++seatReport.detached;
    }

    // Exclude scripted, player, created and transitional occupants. Keep only
    // anonymous totals and a few short-lived value handles, never State pointers.
    if (humanPlayer || car == playerCar || !seatFreeRoam || !seatNativeChecks ||
        !(distanceSq <= kCloseRadius * kCloseRadius) || s.dead || s.down || s.bird || s.flying ||
        s.jacked || s.freeFall || s.parachute >= 0 || a.live.revived || a.live.gameFrozen ||
        !g_deaf.count(p) || g_falls.last(p) || isKept(car) || a.track->back().jacked ||
        !seat_guard::stable(*a.track, cursor, car, s.seat)) return;
    if (!ENTITY::IS_ENTITY_A_VEHICLE(car) || !ENTITY::IS_ENTITY_A_PED(p) ||
        ENTITY::IS_ENTITY_A_MISSION_ENTITY(car) || ENTITY::IS_ENTITY_A_MISSION_ENTITY(p) ||
        ENTITY::IS_ENTITY_DEAD(p) || ENTITY::IS_ENTITY_DEAD(car) || !PED::IS_PED_HUMAN(p) ||
        PED::IS_PED_A_PLAYER(p)) return;
    const uint64_t pedKey = entityModelKey(p), carKey = entityModelKey(car);
    if (!pedKey || !carKey) return;
    const auto look = g_looks.find(car);
    if (look != g_looks.end() && look->second.model && look->second.model != carKey) return;
    SeatSlot slot{};
    slot.ped=p; slot.car=car; slot.index=s.seat; slot.pedModel=pedKey; slot.carModel=carKey;
    slot.metresSq = distanceSq;
    slot.watch.confirmed = exact;
    seatFollow.offer(slot);
}

void startSeatChecks() {
    seatFollow.begin(GetTickCount64());
    const auto& r = seatReport;
    char line[256];
    snprintf(line, sizeof(line), "Rewind: seat release exact %u, detached %u, occupied %u, other seat %u, missing car %u, player misses %u, checking %u (free roam %d, supported %d)",
        r.exact, r.detached, r.occupied, r.moved, r.missing, r.players, seatFollow.count,
        static_cast<int>(seatFreeRoam), static_cast<int>(seatNativeChecks));
    logLine(line);
}

seat_guard::State inspectSeat(const SeatSlot& s) {
    using Result = seat_guard::State;
    const Ped p=s.ped;
    const Vehicle car=s.car;
    if (!ENTITY::DOES_ENTITY_EXIST(p) || !ENTITY::DOES_ENTITY_EXIST(car) ||
        !ENTITY::IS_ENTITY_A_PED(p) || !ENTITY::IS_ENTITY_A_VEHICLE(car) ||
        entityModelKey(p)!=s.pedModel || entityModelKey(car)!=s.carModel) return Result::invalid;
    if (!g_deaf.count(p) || g_clock >= g_deafUntil || p == g_player ||
        PED::GET_VEHICLE_PED_IS_USING(g_player,FALSE) == car ||
        ENTITY::IS_ENTITY_DEAD(p) || ENTITY::IS_ENTITY_DEAD(car) ||
        ENTITY::IS_ENTITY_A_MISSION_ENTITY(p) || ENTITY::IS_ENTITY_A_MISSION_ENTITY(car) ||
        PED::IS_PED_A_PLAYER(p) || !PED::IS_PED_HUMAN(p)) return Result::unsafe;
    const Ped rider = VEHICLE::GET_PED_IN_VEHICLE_SEAT(car, s.index);
    if (rider.valid() && rider != p) return Result::occupied;
    if (rider == p && seated(p,car)) return Result::exact;

    // Do not interrupt an entry, an exit, a new seat or a new vehicle. Never
    // pull a confirmed driver back in, even if a new exit happens immediately.
    if (rider.valid() || PED::GET_VEHICLE_PED_IS_USING(p,FALSE).valid() ||
        PED::IS_PED_IN_ANY_VEHICLE(p,FALSE,FALSE,FALSE) || PED::IS_PED_GETTING_INTO_A_VEHICLE(p))
        return Result::moving;
    if (s.watch.confirmed || s.watch.attempted) return Result::detached;
    if (!VEHICLE::IS_THIS_MODEL_A_CAR(s.carModel) || ENTITY::_IS_ENTITY_FROZEN(p) ||
        ENTITY::_IS_ENTITY_FROZEN(car) || FIRE::IS_ENTITY_ON_FIRE(car) || FIRE::IS_ENTITY_ON_FIRE(p) ||
        PED::IS_PED_FATALLY_INJURED(p) || PED::IS_PED_RAGDOLL(p) || g_falls.last(p) ||
        PED::IS_PED_JACKING(p) || PED::IS_PED_BEING_JACKED(p) || PED::IS_PED_IN_COMBAT(p,g_player) ||
        !PED::_GET_BLOCKING_OF_NON_TEMPORARY_EVENTS(p) || talkingOrListening(p) ||
        !VEHICLE::IS_VEHICLE_SEAT_FREE(car,s.index)) return Result::unsafe;
    const auto where = ENTITY::GET_ENTITY_COORDS(car, TRUE);
    if (!(distSq(where,ENTITY::GET_ENTITY_COORDS(p, TRUE)) <= 4.0f * 4.0f &&
          distSq(where,ENTITY::GET_ENTITY_COORDS(g_player, TRUE)) <= 50.0f * 50.0f)) return Result::unsafe;
    return Result::detached;
}

void recordSeat(SeatSlot& s, seat_guard::Action choice) {
    using A = seat_guard::Action;
    switch (choice) {
    case A::wait: return;
    case A::place:
        // No WAIT between the last occupancy check and the single write.
        if (!seatNativeChecks || !seatFreeRoam || !vice_recovery::freeRoam() ||
            g_sceneGuard.reported() || GetTickCount64()-seatFollow.start > seat_guard::lastWriteMs ||
            !VEHICLE::IS_VEHICLE_SEAT_FREE(s.car,s.index) ||
            VEHICLE::GET_PED_IN_VEHICLE_SEAT(s.car,s.index).valid()) {
            s.watch.done = true;
            s.watch.attempted = false;
            ++seatReport.blocked;
            return;
        }
        PED::SET_PED_INTO_VEHICLE(s.ped,s.car,s.index);
        ++seatReport.tried;
        return;
    case A::held: ++seatReport.held; return;
    case A::recovered:
        if (s.watch.attempted) ++seatReport.fixed;
        else ++seatReport.settled;
        return;
    case A::left: ++seatReport.left; return;
    case A::missed: ++seatReport.unresolved; return;
    case A::invalid: ++seatReport.invalid; return;
    case A::expired: ++seatReport.expired; return;
    case A::occupied: case A::moving: case A::unsafe: ++seatReport.blocked; return;
    }
}

void followSeats(bool held) {
    if (!seatFollow.count) return;
    const auto tick = GetTickCount64();
    if (!held && g_clock < g_deafUntil && !seatFollow.due(tick)) return;
    if (held || g_clock >= g_deafUntil || !vice_recovery::freeRoam()) {
        seatFollow.clear();
        logLine("Rewind: seat checks cancelled at gameplay boundary");
        return;
    }
    if (seatFollow.poll(tick, inspectSeat, recordSeat)) return;
    const auto& r = seatReport;
    char line[256];
    snprintf(line, sizeof(line), "Rewind: seat follow-up held %u, settled %u, attempted %u, confirmed after attempt %u, later exit %u, still detached %u, guarded %u, invalid %u, expired %u",
        r.held, r.settled, r.tried, r.fixed, r.left, r.unresolved, r.blocked, r.invalid, r.expired);
    logLine(line);
}
