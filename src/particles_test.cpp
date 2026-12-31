// particles.cpp against a small copy of the game's particle engine: same memory layout, same order of steps.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <vector>

#include "particles.h"
#include "scene_guard.h"

static uint8_t* g;  // the fake game image
template <class T> static T& at(void* b, size_t o) { return *reinterpret_cast<T*>(static_cast<uint8_t*>(b) + o); }
#define CHECK(x) ((x) ? void() : (printf("FAILED line %d: %s\n", __LINE__, #x), exit(1)))

static std::map<size_t, void*> g_detours;
extern "C" uint32_t getGameVersion() { return 1794606036; }
extern "C" void* getGameImage(size_t* size) { *size = 0xB000000; return g; }

constexpr size_t kLast = 0x6DCC3A0, kThis = 0x6DCC3A4, kBuf = 0x6DCC390, kUsed = 0x6DCC380;
static int g_new = 3;  // particles born each frame
struct P { float prev[4], pos[4]; uint8_t rest[0xB0 - 32]; float& age() { return *reinterpret_cast<float*>(reinterpret_cast<uint8_t*>(this) + 0x1C); } uint16_t& flags() { return at<uint16_t>(this, 0x8A); } uint32_t& id() { return at<uint32_t>(this, 0x8C); } };
static uint8_t* list(uint8_t* c) { return c + 0x390; }
static P* slot(uint8_t* c, int which, int i) { return at<P*>(g, kBuf + which * 8) + at<int>(list(c), which * 4) + i; }
static void append(void* l, const void* p) {
    const int w = at<int>(g, kThis);
    P* to = at<P*>(g, kBuf + w * 8) + at<int>(l, w * 4) + at<int>(l, 8 + w * 4)++;
    memcpy(to, p, 0xB0);
}
static void request(void* l, int n) { at<int>(l, 0x18) = n; }
static void fill(void*) {}
static int g_draws = 0;
static void draw(void*, void*, uint8_t* c, float* box) { g_draws++, box[0] = static_cast<float>(at<int>(c + 0x390, 8 + at<int>(g, 0x6DCC3A4) * 4)), box[4] = 9999; }  // the box, from what is in it
static int g_shows = 0, g_sees = 0;
static float g_box = -1;  // what the game sees when it asks whether the cloud is in view
static void see(uint8_t* c) { g_sees++, g_box = at<float>(c, 0x240); }
static void show(uint8_t*) { if (g_sees == g_shows + 1) g_shows++; }  // only after see()
static void spawn(uint8_t* c, void*, float, bool) { request(list(c), g_new); }
static void update(uint8_t* c, void*, void*, float dt) {
    const int w = at<int>(g, kLast), n = at<int>(list(c), 8 + w * 4);
    for (int i = 0; i < n; i++) {
        P p = *slot(c, w, i);
        p.age() += dt;            // lives one second
        p.pos[0] += dt * 2;
        if (p.age() < 1) append(list(c), &p);
    }
}
static void birth(uint8_t* c, void*, void*, float) {
    static uint32_t id = 0;
    for (int i = 0; i < g_new; i++) { P p{}; p.id() = ++id; append(list(c), &p); }
}
static int g_destroyed = 0, g_killed = 0;
static float g_dt = -1;
static void destroyEffect(uint8_t*) { g_destroyed++; }
static void killEffect(uint8_t*) { g_killed++; }
static int g_stopped = 0;
static void stopEffect(uint8_t* e) { g_stopped++, e[0x2C3] = 2; }
static void updateEffect(uint8_t* e, float dt, void*, void*) { g_dt = dt; at<float>(e, 0xC3C) += dt; }
static int g_lit = 0;  // particles that gave their light, with no time passing
struct Some { P* first; int count; };
static void modules(void*, void*, uint8_t*, void*, float dt, Some* some, uint16_t, bool still) { CHECK(dt == 0 && still && some->count <= 256); g_lit += some->count; }
static uint64_t make(uint8_t* rule, uint32_t) { return rule ? rule[0x80] : 9; }
static uint8_t* g_cloud;
static uint8_t* cloudOf(uint32_t) { return g_cloud; }
static void enter(uint8_t*, void*, void*, float) {}
extern "C" void logLine(const char* line) { puts(line); }
extern "C" int hookInstall(HMODULE, void* target, void* detour, void** original, const void*, int) {
    const size_t rva = static_cast<uint8_t*>(target) - g;
    g_detours[rva] = detour;
    *original = rva == 0x4EBD500 ? (void*)&spawn : rva == 0x4FD2F00 ? (void*)&update : rva == 0x4AD8E20 ? (void*)&birth : rva == 0x511D60 ? (void*)&updateEffect : rva == 0x397570 ? (void*)&destroyEffect : rva == 0x17F570 ? (void*)&make : (void*)&enter;
    return static_cast<int>(g_detours.size());
}
static void jumpTo(size_t rva, void* fn) {  // what particles.cpp calls by address
    const uint8_t code[] = {0x48, 0xB8}, jmp[] = {0xFF, 0xE0};
    memcpy(g + rva, code, 2); memcpy(g + rva + 2, &fn, 8); memcpy(g + rva + 10, jmp, 2);
}
static uint8_t g_frameEffect[0x10A0];
static void frame(uint8_t* c, float dt) {
    std::swap(at<int>(g, kLast), at<int>(g, kThis));
    const int w = at<int>(g, kThis), l = at<int>(g, kLast);
    ((void (*)(uint8_t*, void*, float, bool))g_detours[0x4EBD500])(c, g_frameEffect, dt, false);
    at<int>(list(c), w * 4) = 0;       // the start of its room
    at<int>(list(c), 8 + w * 4) = 0;
    at<float>(c, 0x240) = 9e9f;        // the game empties the box
    at<float>(c, 0x250) = -9e9f;
    const int room = at<int>(list(c), 8 + l * 4) + at<int>(list(c), 0x18);
    ((void (*)(uint8_t*, void*, void*, float))g_detours[0x4FD2F00])(c, g_frameEffect, nullptr, dt);
    ((void (*)(uint8_t*, void*, void*, float))g_detours[0x4AD8E20])(c, g_frameEffect, nullptr, dt);
    CHECK(at<int>(list(c), 8 + w * 4) <= room);  // never writes past what the game reserved
}
static std::vector<P> points(uint8_t* c) {
    const int w = at<int>(g, kThis);
    return {slot(c, w, 0), slot(c, w, 0) + at<int>(list(c), 8 + w * 4)};
}

int main() {
    g = static_cast<uint8_t*>(VirtualAlloc(nullptr, 0xB000000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
    static P buffers[2][5952];
    static uint8_t pool[0x590 * 4];
    static uint16_t generations[4] = {1, 1, 1, 1};
    at<void*>(g, kBuf) = buffers[0]; at<void*>(g, kBuf + 8) = buffers[1];
    at<int>(g, kThis) = 1;
    at<void*>(g, 0xA92EA40) = pool; at<void*>(g, 0xA92EA28) = generations;
    jumpTo(0x4EBD530, (void*)&request); jumpTo(0x4FD37C0, (void*)&append); jumpTo(0x55A5BA0, (void*)&fill);
    jumpTo(0x51259D0, (void*)&show);
    CHECK(!particles::install(nullptr));  // that function is not the game's
    const uint8_t real[] = {0x48, 0x8b, 0x05, 0xd9, 0xe0, 0x81, 0x05, 0x0f, 0xb6, 0x00};
    const uint8_t realSee[] = {0x48, 0x83, 0xec, 0x48, 0x48, 0x83, 0x3d};
    memcpy(g + 0x51259D0, real, 8);
    memcpy(g + 0x5125A50, realSee, 7);
    memcpy(g + 0x50E1E20, "\x41\x57\x41\x56\x41\x55\x41\x54\x56\x57\x55\x53", 12);
    memcpy(g + 0x126950, "\x41\x57\x41\x56\x41\x54\x56\x57\x55\x53\x48\x81", 12);
    CHECK(particles::install(nullptr));
    jumpTo(0x126950, (void*)&modules);
    jumpTo(0x51259D0, (void*)&show);
    jumpTo(0x5125A50, (void*)&see);
    jumpTo(0x50E1E20, (void*)&draw);
    uint8_t* c = pool + 0x590;
    static uint8_t effects[0x10A0 * 2], rule[0x80];
    at<void*>(c, 0x90) = rule;
    static uint16_t effectGenerations[0x500 / 2] = {1, 1};
    at<void*>(g, 0xA92EA38) = effects; at<void*>(g, 0xA92EA20) = effectGenerations;
    jumpTo(0x4ED1510, (void*)&cloudOf); jumpTo(0x397460, (void*)&killEffect); jumpTo(0x70C80, (void*)&stopEffect);
    g_cloud = c;
    std::map<int, std::vector<P>> truth;
    for (int i = 0; i < 100; i++) {
        particles::clock(i * 0.04);
        truth[i] = points(c);  // the state a frame starts from
        frame(c, 0.04f);
    }
    // Then the fire goes out and all its smoke dies: going back has to bring the dead particles back.
    g_new = 0;
    for (int i = 100; i < 140; i++) { particles::clock(i * 0.04); truth[i] = points(c); frame(c, 0.04f); }
    CHECK(points(c).empty());
    for (int i = 139; i >= 50; i--) {
        particles::rewindTo(i * 0.04 + 0.001);
        frame(c, 0.04f);
        std::vector<P> got = points(c);
        CHECK(g_lit == static_cast<int>(got.size()));
        g_lit = 0;
        CHECK(got.size() == truth[i].size() && g_shows == 140 - i && g_draws == g_shows && g_box == truth[i].size());
        const int w = at<int>(g, kThis);
        CHECK(got.empty() ? at<uint32_t>(c, 0x3DC + w * 4) == ~0u : at<uint32_t>(c, 0x3DC + w * 4) == got.front().id() && at<uint32_t>(c, 0x3E4 + w * 4) == got.back().id());
        CHECK(got.empty() || !memcmp(got.data(), truth[i].data(), got.size() * sizeof(P)));
    }
    particles::resume();
    g_new = 3;
    frame(c, 0.04f);
    CHECK(points(c).size() == truth[51].size());  // and time goes on from there
    generations[1]++;                             // the slot now holds another cloud: the old smoke is not its own
    particles::rewindTo(1);
    frame(c, 0.04f);
    CHECK(points(c).empty());
    particles::resume();

    // An effect that ends at 104 s, seen again at 102 s, then left to end for good.
    uint8_t *e = effects, *late = effects + 0x10A0;
    at<uint16_t>(rule, 0x40) = 1;
    at<void*>(e, 0) = at<void*>(late, 0) = rule;
    const auto update = (void (*)(uint8_t*, float, void*, void*))g_detours[0x511D60];
    const auto destroy = (void (*)(uint8_t*))g_detours[0x397570];
    g_new = 3;
    for (int i = 0; i <= 100; i++) {
        particles::clock(100 + i * 0.04);
        if (i < 4) frame(c, 0.04f);  // record real CPU points on cloud c so e has peakPoints > 0
        at<float>(c, 0x60) = at<float>(c, 0x250) = i * 1.0f;
        update(e, 0.04f, nullptr, nullptr);
        if (i > 80) update(late, 0.04f, nullptr, nullptr);
    }
    at<uint8_t>(e, 0x2C3) = 3;
    at<float>(c, 0x250) = 0;  // the box of a finished cloud
    destroy(e);
    CHECK(g_destroyed == 0 && particles::stats().held == 0);
    particles::clock(104.1);
    CHECK(particles::stats().held == 1);
    particles::rewindTo(102.001);
    update(e, 0.04f, nullptr, nullptr);
    CHECK(g_dt == 0 && at<uint8_t>(e, 0x2C3) == 0 && at<float>(c, 0x60) == 50 && at<float>(c, 0x250) == 50 && at<float>(e, 0xC3C) > 1.99f && at<float>(e, 0xC3C) < 2.01f);
    particles::resume();
    update(late, 0.04f, nullptr, nullptr);
    CHECK(g_killed == 1);
    update(late, 0.04f, nullptr, nullptr);
    CHECK(g_killed == 1);
    destroy(late);  // it never was: not kept, or its light goes on shining
    CHECK(g_destroyed == 1);
    g_destroyed = 0;
    particles::clock(103);
    CHECK(particles::stats().held == 0);
    destroy(e);
    particles::clock(118);
    destroy(e);
    CHECK(g_destroyed == 0);
    particles::clock(119);
    destroy(e);
    CHECK(g_destroyed == 1);

    // A car's exhaust, stopped by its owner at 151 s, seen playing again at 150.5 s: it has to stop at 151 s once more.
    static uint8_t exhaust[0x10A0], tyre[0x10A0];
    static uint8_t noClouds[0x80];
    for (uint8_t* x : {exhaust, tyre}) at<void*>(x, 0) = noClouds, x[0x2C3] = 1;
    for (int i = 0; i <= 50; i++) {
        particles::clock(150 + i * 0.04);
        if (i == 25) exhaust[0x2C3] = 2;
        update(exhaust, 0.04f, nullptr, nullptr);
        update(tyre, 0.04f, nullptr, nullptr);
    }
    particles::rewindTo(150.5);
    update(exhaust, 0.04f, nullptr, nullptr);
    update(tyre, 0.04f, nullptr, nullptr);
    CHECK(exhaust[0x2C3] == 1 && tyre[0x2C3] == 1);
    tyre[0x2C3] = 2;  // stopped while rewinding: its owner will not ask again
    update(tyre, 0.04f, nullptr, nullptr);
    CHECK(tyre[0x2C3] == 1);
    particles::resume();
    update(exhaust, 0.04f, nullptr, nullptr);
    update(tyre, 0.04f, nullptr, nullptr);
    CHECK(g_stopped == 1 && tyre[0x2C3] == 2 && exhaust[0x2C3] == 1);
    particles::clock(151.1);
    update(exhaust, 0.04f, nullptr, nullptr);
    CHECK(g_stopped == 2 && exhaust[0x2C3] == 2);
    // The game's own effects fill the pool: nothing finished may take a slot from the next explosion.
    memset(reinterpret_cast<uint8_t*>(effectGenerations) + 0x400, 0xFF, 64);
    particles::clock(152);
    CHECK(particles::stats().effects == 512);
    g_new = 3;
    frame(c, 0.04f);
    frame(c, 0.04f);
    static uint8_t fire[0x10A0];
    at<void*>(fire, 0) = rule;
    const int destroyedFull = g_destroyed;
    destroy(fire);
    CHECK(g_destroyed == destroyedFull + 1);
    memset(reinterpret_cast<uint8_t*>(effectGenerations) + 0x400, 0, 64);

    // Empty ambient/GPU-only effects (0 CPU particles) must be released immediately so they never clog the 512-slot pool.
    static uint8_t ambient[97][0x10A0];
    static uint8_t emptyRule[0x80];
    at<uint16_t>(emptyRule, 0x40) = 0;
    at<void*>(ambient[0], 0) = emptyRule;
    particles::clock(200);
    const int destroyedEmpty = g_destroyed;
    destroy(ambient[0]);
    CHECK(g_destroyed == destroyedEmpty + 1);

    // Saturation test: fill held pool with 96 CPU effects, then finish a 97th richer CPU effect -> oldest/sparsest evicted.
    g_new = 5;
    particles::clock(201.0);
    frame(c, 0.04f);
    particles::clock(201.1);
    frame(c, 0.04f);
    for (int i = 0; i < 96; i++) {
        at<void*>(ambient[i], 0) = rule;
        particles::clock(202 + i * 0.01);
        destroy(ambient[i]);
    }
    particles::clock(203.0);
    CHECK(particles::stats().held == 96);
    uint8_t* rich = ambient[96];
    at<void*>(rich, 0) = rule;
    const int destroyedBefore = g_destroyed;
    destroy(rich);
    CHECK(g_destroyed == destroyedBefore);  // rich effect was kept, not dropped!
    // Oldest held effect (ambient[0]) was marked for eviction and is destroyed on its next onDestroy tick.
    destroy(ambient[0]);
    CHECK(g_destroyed == destroyedBefore + 1);
    particles::clock(203.1);
    CHECK(particles::stats().evicted == 1 && particles::stats().held == 96);

    // Sparks are made on the processor, rain stays on the graphics card; no rule: as the game does.
    const auto makeCloud = (uint64_t (*)(uint8_t*, uint32_t))g_detours[0x17F570];
    static uint8_t sparks[0x90], rain[0x90];
    sparks[0x80] = rain[0x80] = 1;
    at<const char*>(sparks, 0x48) = "exp_grd_grenade_spark_mid";
    at<const char*>(rain, 0x40) = "ent_amb_rain";
    CHECK(makeCloud(sparks, 0) == 0 && makeCloud(rain, 0) == 1 && makeCloud(nullptr, 0) == 9);
    vice_scene::paused = true;
    particles::clear();
    frame(c, 0.04f);
    particles::clock(210);
    CHECK(particles::stats().kept == 0 && particles::stats().bytes == 0);
    vice_scene::paused = false;
    frame(c, 0.04f);
    particles::clock(211);
    CHECK(particles::stats().kept > 0);
    puts("particles: ok");
}
