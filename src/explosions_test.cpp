// explosions.cpp with three explosions in fake memory.
#include "main.h"

#include "explosions.h"
#include "scene_guard.h"

#include <cstdio>
#include <cstdlib>

#define CHECK(x) ((x) ? void() : (printf("FAILED line %d: %s\n", __LINE__, #x), exit(1)))
static uint8_t g_game[16], a[0x1200], b[0x1200], c[0x1200], d[0x1200];
static void (*g_detour)(uint8_t*, float, uint32_t);
static int g_updates = 0;
static int& left(uint8_t* e) { return *reinterpret_cast<int*>(e + 0x111C); }
extern "C" uint32_t getGameVersion() { return 1794606036; }
extern "C" void* getGameImage(size_t*) { return g_game; }
static void update(uint8_t* e, float dt, uint32_t) { g_updates++, left(e) -= static_cast<int>(dt * 1000 + 0.5f); }
extern "C" int hookInstall(HMODULE, void*, void* detour, void** original, const void*, int) {
    g_detour = reinterpret_cast<void (*)(uint8_t*, float, uint32_t)>(detour);
    *original = reinterpret_cast<void*>(&update);
    return 1;
}
int main() {
    CHECK(explosions::install(nullptr));
    left(a) = 3000;  // lit at 10 s
    *reinterpret_cast<float*>(b + 0x60) = 7;
    left(b) = 3000;  // lit at 11 s
    double t = 10;
    for (int i = 0; i < 20; i++, t += 0.1) {
        explosions::clock(t);
        g_detour(a, 0.1f, 0);
        if (i >= 10) g_detour(b, 0.1f, 1);
    }
    CHECK(left(a) == 1000 && left(b) == 2000);
    left(d) = 150;
    g_detour(d, 0.1f, 3);  // over just before the rewind: the game frees it and updates it no more
    left(d) = 77;
    explosions::rewind();
    const int before = g_updates;
    g_detour(a, 0.1f, 0);
    g_detour(b, 0.1f, 1);
    left(c) = 500;  // something blows up while time runs back
    g_detour(c, 0.1f, 2);
    CHECK(g_updates == before && left(a) == 1000);
    Vector3 marks[4];
    CHECK(explosions::lit(10.5, marks, 4) == 2 && marks[1].x == 7 && explosions::lit(10.5, marks, 4) == 0);
    CHECK(explosions::resume(10.5) == 2);
    CHECK(left(d) == 77);  // no longer ours to write
    CHECK(left(a) >= 2390 && left(a) <= 2410);
    g_detour(a, 0.1f, 0), g_detour(b, 0.1f, 1), g_detour(c, 0.1f, 2);
    CHECK(!a[0x1128] && b[0x1128] && c[0x1128]);
    b[0x1128] = 0, left(b) = 700;  // the same memory, a new explosion
    explosions::clock(10.6);
    g_detour(b, 0.1f, 1);
    CHECK(!b[0x1128] && left(b) == 600);
    vice_scene::paused = true;
    explosions::clear();
    g_detour(b, 0.1f, 1);
    CHECK(left(b) == 500 && explosions::lit(0, marks, 4) == 0);
    vice_scene::paused = false;
    explosions::clock(15);
    g_detour(b, 0.1f, 1);
    CHECK(left(b) == 400 && explosions::lit(0, marks, 4) == 1);
    puts("explosions: ok");
}
