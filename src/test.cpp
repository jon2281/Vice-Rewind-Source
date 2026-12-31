// The timeline without the game: ctest runs it.
#include <cstdio>

#include "timeline.h"

static int failed = 0;
static void check(const char* what, bool ok) {
    if (!ok) failed++;
    printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
}
static bool near(double a, double b) { return std::fabs(a - b) < 0.001; }

static State state(double t, float x, float heading, bool dead = false) {
    State s;
    s.t = t;
    s.pos.x = x;
    s.rot.z = heading;
    s.dead = dead;
    return s;
}
static State car(float body, uint16_t tyres = 0, uint16_t doors = 0, bool dead = false) {
    State s;
    s.isVehicle = true;
    s.body = body, s.engine = 1000, s.tank = 1000;
    s.tyres = tyres, s.doors = doors, s.dead = dead;
    return s;
}

int main() {
    const Entity a{9, 1}, b{2, 1}, c{4, 1};
    Timeline t;
    check("empty: nothing there", !t.at(a, 0));
    t.add(a, state(0, 0, 3.1f)), t.add(a, state(0.5, 10, -3.1f));
    t.add(b, state(0.1, 5, 0)), t.add(b, state(0.6, 5, 0, true));  // read on another frame
    t.add(c, state(0.5, 7, 0));
    check("halfway between two places", near(t.at(a, 0.25)->pos.x, 5));
    check("the short way round past pi", std::fabs(std::remainder(t.at(a, 0.25)->rot.z - 3.14159f, 6.28318f)) < 0.01);
    const Vector3 standing{0.2f, -0.3f, 1.0f}, flat{-1.4f, 0.6f, -2.5f}, same0 = turnBetween(standing, flat, 0), same1 = turnBetween(standing, flat, 1), halfTurn = turnBetween(Vector3{0, 0, 0}, Vector3{1.5f, 0, 0}, 0.5f);
    check("between two turns: the ends are the ends", near(same0.x, standing.x) && near(same0.y, standing.y) && near(same0.z, standing.z) && near(same1.x, flat.x) && near(same1.y, flat.y) && near(same1.z, flat.z));
    check("and a sign knocked flat goes through the middle", near(halfTurn.x, 0.75f) && near(halfTurn.y, 0) && near(halfTurn.z, 0));
    check("alive as soon as the death is passed", !t.at(b, 0.59)->dead && t.at(b, 0.6)->dead);
    check("not there yet: left alone", !t.at(c, 0.25));
    check("gone since: left alone", !t.at(a, 5));
    check("speed from two places", near(t.at(a, 0.5)->vel.x, 20));

    Timeline jump;
    jump.add(a, state(0, 0, 0)), jump.add(a, state(0.5, 500, 0));
    check("a teleport is not blended", near(jump.at(a, 0.25)->pos.x, 0));
    check("a teleport has no speed", near(jump.last(a)->vel.x, 0));

    Timeline away;
    away.add(a, state(0, 0, 0)), away.add(a, state(8, 20, 0));
    check("out of range for a while: not dragged across", !away.at(a, 4) && near(away.at(a, 0.5)->pos.x, 0));

    Timeline road;
    State near0 = car(1000), far8 = car(1000);
    near0.t = 0, far8.t = 8, far8.pos.x = 320;
    road.add(a, near0), road.add(a, far8);
    check("a car that drove out of reach drives back the whole way", road.at(a, 4) && near(road.at(a, 4)->pos.x, 160) && near(road.at(a, 0.5)->pos.x, 20));
    State put = car(1000);
    put.t = 9, put.pos.x = 5000;
    road.add(a, put);
    check("a car put elsewhere is not dragged across", near(road.at(a, 8.5)->pos.x, 320));

    Timeline street;
    for (int i = 0; i <= 10; i++) {  // the player drives off at 40 m/s, a car stands 100 m down the road
        street.add(b, state(i, i * 40.0f, 0));
        street.add(c, state(i, 100, 0));
    }
    const auto close = Timeline::closeTo(street.tracks().at(c), street.tracks().at(b), 50);
    check("a car on the player's road: when it was close", close && near(static_cast<float>(close->first), 2) && near(static_cast<float>(close->second), 3));
    check("and one that never was", !Timeline::closeTo(street.tracks().at(c), street.tracks().at(b), 10));
    street.rename(c, a);
    check("made again, a car keeps its past", !street.last(c) && street.last(a) && near(street.at(a, 5)->pos.x, 100));

    Timeline bin;
    State still = state(9, 1, 0);
    still.since = true;
    bin.add(a, still), bin.add(a, state(9.1, 2, 0));
    check("an object stood there before it was hit", near(bin.at(a, 3)->pos.x, 1));

    State whole = state(1, 0, 0), broken = state(1.25, 0, 0);
    broken.brokenParts = 1;
    Timeline crash;
    crash.add(a, whole), crash.add(a, broken);
    const auto& hit = crash.tracks().at(a);
    check("a bumper torn off: a piece", Timeline::brokeNear(hit, Vector3{3, 0, 0}, 1.1));
    check("a shorter list of parts: broken, unknown: not", lostGroups(4, 1) && !lostGroups(4, 6) && !lostGroups(-1, 1) && !lostGroups(4, -1));
    check("too far from the crash: no piece", !Timeline::brokeNear(hit, Vector3{30, 0, 0}, 1.1));
    check("long after the crash: no piece", !Timeline::brokeNear(hit, Vector3{3, 0, 0}, 5));
    State loose = whole;
    loose.isVehicle = broken.isVehicle = true, whole.loosenParts = 1, loose.loosenParts = 0.8f;
    check("a part came loose: whole repair", repairFor(whole, loose).whole && !repairFor(loose, whole).whole);

    Timeline longRun;
    for (int i = 0; i <= 600; i++) longRun.add(a, state(i * 0.05, float(i), 0));
    check("keeps 15 seconds", near(longRun.tracks().at(a).front().t, 15.0) && longRun.at(a, 15.01));
    longRun.cut(20.0);
    check("the undone future is gone", longRun.last(a)->t <= 20.0);
    longRun.trim(36);
    check("forgets what left", !longRun.last(a));

    auto p = std::make_shared<Pose>(), q = std::make_shared<Pose>();
    p->bones = {{{0, 0, 0, 32767}, {0, 0, 0}}};
    q->bones = {{{0, 0, -32767, 0}, {2, 0, 0}}};  // half a turn about Z
    State x = state(0, 0, 0), y = state(0.1, 0, 0);
    x.pose = p, y.pose = q;
    Timeline bones;
    bones.add(a, x), bones.add(a, y);
    const Bone mid = bones.at(a, 0.05)->pose->bones[0];
    check("a bone halfway", near(mid.p[0], 1) && std::abs(std::abs(mid.q[2]) - 23170) < 3 && std::abs(std::abs(mid.q[3]) - 23170) < 3);
    q->layout = 1;
    check("other bones are not mixed", bones.at(a, 0.09)->pose->bones[0].p[0] == 2);

    // On its back, facing 1 rad: a bone 1 m towards the head and 0.2 m in front, in the world before and after.
    State lying = state(0, 0, 0);
    auto bone = std::make_shared<Pose>();
    bone->bones = {{{0, 0, 0, 32767}, {0, 0.2f, 1}}};
    lying.pose = bone, lying.pos.z = 0.2f, lying.rot = Vector3{1.5707963f, 0, 1};
    standUp(lying, 0.4f, 0.8f);
    const Bone& up = lying.pose->bones[0];
    const float wx = up.p[0] * std::cos(0.4f) - up.p[1] * std::sin(0.4f), wy = up.p[0] * std::sin(0.4f) + up.p[1] * std::cos(0.4f);
    check("stood up, the bones stay put", near(lying.pos.z, 1) && lying.rot.x == 0 && near(wx, std::sin(1.0f)) && near(wy, -std::cos(1.0f)) && near(up.p[2] + lying.pos.z, 0.4f));

    check("a scratch is not a repair", !repairFor(car(900), car(899.5f)).any);
    check("a crash of a clean car: all of it", repairFor(car(1000), car(700)).whole);
    const Repair small = repairFor(car(600, 1), car(550, 3));
    check("a knock on an old wreck: its dents stay", small.any && !small.whole && small.fixTyres == 2);
    const Repair big = repairFor(car(900, 1, 4), car(300, 3, 5));
    check("a crash after damage: what was broken stays broken", big.whole && big.burstTyres == 1 && big.dropDoors == 4);
    check("exploded: back", repairFor(car(200), car(200, 0, 0, true)).whole);
    check("a wreck then: left a wreck", !repairFor(car(0, 0, 0, true), car(0, 0, 0, true)).any);

    // GTA VI 0..1 vehicle health scale.
    auto car01 = [](float body, float engine = 1.0f, uint16_t tyres = 0, uint16_t doors = 0, bool dead = false) {
        State s;
        s.isVehicle = true;
        s.body = body, s.engine = engine, s.tank = 1.0f;
        s.tyres = tyres, s.doors = doors, s.dead = dead;
        return s;
    };
    check("0..1: scratch ignored", !repairFor(car01(0.90f), car01(0.8995f)).any);
    check("0..1: clean car crash repairs dents", repairFor(car01(1.0f), car01(0.70f)).whole);
    const Repair small01 = repairFor(car01(0.60f, 1.0f, 1), car01(0.55f, 1.0f, 3));
    check("0..1: knock on old wreck keeps dents", small01.any && !small01.whole && small01.fixTyres == 2);
    const Repair big01 = repairFor(car01(0.90f, 1.0f, 1, 4), car01(0.30f, 1.0f, 3, 5));
    check("0..1: big crash keeps old broken parts", big01.whole && big01.burstTyres == 1 && big01.dropDoors == 4);
    check("0..1: engine-only hit repaired without whole", repairFor(car01(1.0f, 0.90f), car01(1.0f, 0.80f)).any && !repairFor(car01(1.0f, 0.90f), car01(1.0f, 0.80f)).whole);
    State bClean = car01(1.0f), bBumper = car01(1.0f);
    bBumper.brokenParts = 1;
    std::deque<State> hits{car01(1.0f), car01(0.86f), car01(0.85f)};
    for (int i = 0; i < 3; i++) hits[i].t = i;
    check("a scrape after the crash: the dents wait for the crash", harderBefore(hits, hits[1], 0.85f) && !harderBefore(hits, hits[0], 0.85f));
    hits[1].brokenParts = 1, hits[2].brokenParts = 2;
    check("a sign that broke twice is mended at the first", wholerBefore(hits, hits[1]) && !wholerBefore(hits, hits[0]));
    std::deque<State> parked{hits[0], hits[0]};
    const bool rests = atRest(parked);
    parked[1].pos.x += 0.1f;
    check("an object at rest, until it moves", rests && !atRest(parked));
    check("0..1: broken bumper triggers whole repair even at body 1.0", repairFor(bClean, bBumper).whole);

    // Wheel spin (wraps across +/-pi) and steering blend cleanly.
    State w0 = car01(1.0f), w1 = car01(1.0f);
    w0.t = 0.0; w1.t = 1.0;
    w0.wheelCount = w1.wheelCount = 2;
    w0.wheels[0] = {3.1f, 10.0f};
    w1.wheels[0] = {-3.1f, 20.0f};
    Timeline wt;
    wt.add(a, w0); wt.add(a, w1);
    const State wMid = *wt.at(a, 0.5);
    check("wheel spin blends short way past pi", std::fabs(std::remainder(wMid.wheels[0].spin - 3.14159f, 6.28318f)) < 0.01);

    State shut = car01(1.0f), open = car01(1.0f);
    shut.t = 0, open.t = 1, open.door[0] = 0.8f;
    Timeline doors;
    doors.add(a, shut), doors.add(a, open);
    check("a door opens little by little", near(doors.at(a, 0.5)->door[0], 0.4f) && doors.at(a, 0)->door[0] == 0);

    const Vector3 turned = spinBetween(Vector3{0, 0, 3.1f}, Vector3{0, 0, -3.0f}, 0.1f), tipped = spinBetween(Vector3{0, 0, 1.5707963f}, Vector3{0.2f, 0, 1.5707963f}, 0.1f);
    check("how fast it turns, the short way", std::fabs(turned.z - 1.8318f) < 0.01f && std::fabs(turned.x) < 0.01f);
    check("tipping over, in the world's axes", std::fabs(tipped.y - 2) < 0.01f && std::fabs(tipped.x) < 0.01f);

    State post = state(0, 0, 0), stump = state(0.1, 0, 0);
    post.isObject = stump.isObject = post.since = true, stump.brokenParts = 1;
    Timeline fence;
    fence.add(a, post), fence.add(a, stump);
    check("a broken object is whole before, and its pieces are its own", !fence.at(a, 0.05)->brokenParts && !fence.at(a, -3)->brokenParts &&
          Timeline::brokeNear(fence.tracks().at(a), Vector3{1, 0, 0}, 0.1) && !Timeline::brokeNear(fence.tracks().at(a), Vector3{1, 0, 0}, 5));

    // A truck turned 90 degrees to the left at 10, 0, 0. Its load: 2 m behind its middle, 1 m up, turned 0.3 rad further.
    const float truck[16] = {0, 1, 0, 0, -1, 0, 0, 0, 0, 0, 1, 0, 10, 0, 0, 0};
    const float co = std::cos(0.3f), si = std::sin(0.3f);
    const float load[16] = {-si, co, 0, 0, -co, -si, 0, 0, 0, 0, 1, 0, 12, 0, 1, 0};
    const Mount m = relative(truck, load);
    check("a load seen from its truck", near(m.pos.x, 0) && near(m.pos.y, -2) && near(m.pos.z, 1));
    check("and how it is turned", near(m.rot.x, 0) && near(m.rot.y, 0) && near(m.rot.z, 0.3f));

    // Matrix -> order-2 Euler round-trip (used to preserve upright object orientation before impact) and gimbal lock.
    auto basisOf = [](const Vector3& rot, float out[12]) {
        const Quat q = turnOf(rot);
        auto rotVec = [&](float vx, float vy, float vz, float dst[4]) {
            const Quat r = q * Quat{vx, vy, vz, 0} * Quat{-q.x, -q.y, -q.z, q.w};
            dst[0] = r.x, dst[1] = r.y, dst[2] = r.z, dst[3] = 0;
        };
        rotVec(1, 0, 0, out + 0);
        rotVec(0, 1, 0, out + 4);
        rotVec(0, 0, 1, out + 8);
    };
    const Vector3 sampleRot{0.42f, -0.75f, 1.93f};
    float matA[12], matB[12];
    basisOf(sampleRot, matA);
    const Vector3 backRot = eulerFromMatrix(matA);
    basisOf(backRot, matB);
    check("eulerFromMatrix round-trips order-2 basis", !basisTurned(matA, matB, 0.99999f));
    const Quat sampleQ = turnOf(sampleRot);
    const float qArr[4] = {sampleQ.x, sampleQ.y, sampleQ.z, sampleQ.w};
    basisOf(eulerFromQuat(qArr), matB);
    check("eulerFromQuat round-trips order-2 basis", !basisTurned(matA, matB, 0.99999f));
    const Vector3 gimbalRot{1.5707963f, 0.0f, 1.1f};
    basisOf(gimbalRot, matA);
    basisOf(eulerFromMatrix(matA), matB);
    check("eulerFromMatrix handles gimbal lock", !basisTurned(matA, matB, 0.9999f));
    basisOf(Vector3{0.0f, 0.0f, 0.0f}, matA);
    basisOf(Vector3{0.03f, 0.0f, 0.0f}, matB);
    check("basisTurned catches a small tilt on a stationary pivot", basisTurned(matA, matB));
    basisOf(Vector3{0.005f, 0.0f, 0.0f}, matB);
    check("basisTurned ignores tiny jitter", !basisTurned(matA, matB));

    // Multi-piece sign: partial break (0 -> 1 -> 2) reports brokenParts accurately across rewind.
    State s0 = state(1.0, 0, 0), s1 = state(1.5, 0, 0), s2 = state(2.0, 0, 0);
    s0.isObject = s1.isObject = s2.isObject = s0.since = true;
    s0.brokenParts = 0, s1.brokenParts = 1, s2.brokenParts = 2;
    Timeline sign;
    sign.add(a, s0), sign.add(a, s1), sign.add(a, s2);
    check("multi-piece sign tracks incremental breaks",
          sign.at(a, 0.5)->brokenParts == 0 && sign.at(a, 1.7)->brokenParts == 1 && sign.at(a, 2.0)->brokenParts == 2);

    const std::deque<Shot> shots{{1, {0, 0, 0}, {0, 0, 3.0f}, 50}, {2, {2, 0, 0}, {0, 0, -3.0f}, 60}, {3, {90, 0, 0}, {}, 60}};
    const Shot half = shotAt(shots, 1.5);
    check("the view of then, between two frames, turning the short way", std::fabs(half.pos.x - 1) < 1e-4f && std::fabs(half.fov - 55) < 1e-3f && std::fabs(half.rot.z) > 3.1f);
    check("a camera cut is not travelled through", shotAt(shots, 2.9).pos.x == 2 && shotAt(shots, 0).pos.x == 0 && shotAt(shots, 9).pos.x == 90);

    const Vector3 eye{3, -4, 2}, look{-0.2f, 0, 0.7f}, car{1, 2, 0.5f}, framed = framing(eye, look, car);
    const Vector3 same = cameraFor(framed, look, car), round = cameraFor(framed, {0.1f, 0, 2.9f}, car);
    check("a camera left alone stays where it was", distance(same, eye) < 1e-4f);
    check("turned, it goes round at the same distance with the car in the same place of the screen",
          std::fabs(distance(round, car) - distance(eye, car)) < 1e-4f && distance(framing(round, {0.1f, 0, 2.9f}, car), framed) < 1e-4f);

    std::vector<Seen> seen;
    for (double t = 1; t < 2; t += 0.05) see(seen, 7, t);
    see(seen, 7, 5);
    check("a flash is there only while it lasted, and again when it came back", seen.size() == 2 && !wasThere(seen, 7, 0.9) && wasThere(seen, 7, 1.5) && !wasThere(seen, 7, 3) && wasThere(seen, 7, 5) && !wasThere(seen, 8, 1.5));

    const float good[4] = {1, 2, 3, NAN}, endless[3] = {1, INFINITY, 3};
    check("a place that is not a number is told from a real one", allFinite(good, 3) && !allFinite(good, 4) && !allFinite(endless, 3));

    const std::vector<GroundMark> burns = {{1, 2, 3, 10}};
    check("a burn goes when its moment is undone, and so does one made meanwhile", markUndone(burns, 1, 2, 3, 9) && !markUndone(burns, 1, 2, 3, 11) && markUndone(burns, 4, 2, 3, 11));

    Burn burnt;
    seeBurn(burnt, 3, 10);
    seeBurn(burnt, 3, 12);
    const bool aged = burnUndone(burnt, 3, 9) && !burnUndone(burnt, 3, 11);
    const bool other = burnUndone(burnt, 4, 11);  // same place, another burn
    seeBurn(burnt, 4, 20);
    check("a scorch keeps its first moment, and its place can hold another later", aged && other && burnUndone(burnt, 4, 19) && !burnUndone(burnt, 4, 21));

    const float ahead[3] = {0, 1, 0}, nowhere[3] = {0, 0, 0};
    check("a sound from nowhere has no direction", isDirection(ahead) && !isDirection(nowhere) && !isDirection(endless));

    printf("%d failed\n", failed);
    return failed != 0;
}
