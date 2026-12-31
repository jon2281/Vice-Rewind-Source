// Offline unit test for stats.cpp (stat write journal + reverse replay + relationship/heat rollback).
#include "main.h"

#include "stats.h"
#include "scene_guard.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <initializer_list>

#define CHECK(x) ((x) ? void() : (printf("FAILED line %d: %s\n", __LINE__, #x), exit(1)))

static uint8_t* g_img;
static int32_t g_statInt = 10;
static float g_statFloat = 1.5f;
static double g_rel = 90.0, g_heat = 0.0;
namespace stats {void testScore(unsigned table,uint32_t key,int32_t score);}
enum class Access { normal, missing, denied, ignored, lost };
static Access g_access=Access::normal;
static int g_relWrites=0,g_heatWrites=0;
static bool reported(const char* phrase){return std::strstr(stats::report(),phrase)!=nullptr;}

using WriteIntFn = void (*)(const stats::StatId*, const int32_t*, const uint64_t*);
using WriteFloatFn = void (*)(const stats::StatId*, const float*, const uint64_t*);
static WriteIntFn g_detSetInt, g_detIncInt;
static WriteFloatFn g_detSetFloat, g_detIncFloat;

static void origSetInt(const stats::StatId*, const int32_t* v, const uint64_t*) { g_statInt = *v; }
static void origIncInt(const stats::StatId*, const int32_t* d, const uint64_t*) { g_statInt += *d; }
static void origSetFloat(const stats::StatId*, const float* v, const uint64_t*) { g_statFloat = *v; }
static void origIncFloat(const stats::StatId*, const float* d, const uint64_t*) { g_statFloat += *d; }
static int32_t readInt(const stats::StatId*) { return g_statInt; }
static float readFloat(const stats::StatId*) { return g_statFloat; }

extern "C" uint32_t getGameVersion() { return 1794606036; }
extern "C" void* getGameImage(size_t* size) { *size = 0xB000000; return g_img; }
extern "C" BOOL gameFieldGet(Entity, const char* name, double* value) {
    if (!strcmp(name, "relationship.value")) {
        if (g_access==Access::missing || (g_access==Access::lost && g_relWrites)) return FALSE;
        *value = g_rel; return TRUE;
    }
    if (!strcmp(name, "police.heat_tier")) { *value = g_heat; return TRUE; }
    return FALSE;
}
extern "C" BOOL gameFieldSet(Entity, const char* name, double value) {
    if (!strcmp(name, "relationship.value")) {
        ++g_relWrites;
        if (g_access==Access::denied) return FALSE;
        if (g_access!=Access::ignored) g_rel = value;
        return TRUE;
    }
    if (!strcmp(name, "police.heat_tier")) { ++g_heatWrites; g_heat = value; return TRUE; }
    return FALSE;
}
extern "C" int hookInstall(HMODULE, void* target, void* detour, void** original, const void*, int) {
    const size_t rva = static_cast<uint8_t*>(target) - g_img;
    if (rva == 0x330CC10) { g_detSetInt = reinterpret_cast<WriteIntFn>(detour); *original = reinterpret_cast<void*>(&origSetInt); return 1; }
    if (rva == 0x330C9C0) { g_detIncInt = reinterpret_cast<WriteIntFn>(detour); *original = reinterpret_cast<void*>(&origIncInt); return 2; }
    if (rva == 0x330CD20) { g_detSetFloat = reinterpret_cast<WriteFloatFn>(detour); *original = reinterpret_cast<void*>(&origSetFloat); return 3; }
    if (rva == 0x330CAE0) { g_detIncFloat = reinterpret_cast<WriteFloatFn>(detour); *original = reinterpret_cast<void*>(&origIncFloat); return 4; }
    CHECK(false);
    return 0;
}

static void putJump(size_t rva, void* fn) {
    uint8_t jump[] = {0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xE0};
    memcpy(jump + 2, &fn, 8);
    memcpy(g_img + rva, jump, sizeof(jump));
}

static void snapshot(double t,double rel,double heat=0.0) {
    g_rel=rel;g_heat=heat;
    stats::clock(t);stats::recordWorld(t);
}
static void startCase(double rel=80.0,double heat=0.0) {
    stats::clear();g_relWrites=g_heatWrites=0;g_access=Access::normal;
    snapshot(10.0,rel,heat);
}
static void testFields(){
    for(auto mode:{Access::missing,Access::denied,Access::ignored,Access::lost}){
        startCase();snapshot(11,40);g_access=mode;
        CHECK(stats::rewindTo(10.3)==0);
        CHECK(reported((mode==Access::missing||mode==Access::lost)?"relationship missing":"relationship different"));
        CHECK(g_relWrites==(mode==Access::missing?0:1));
    }
    startCase();snapshot(11,80.25);
    CHECK(stats::rewindTo(10.3)==0 && !g_relWrites && reported("relationship different"));
    for(double bad:{-1.0,101.0,std::numeric_limits<double>::quiet_NaN(),std::numeric_limits<double>::infinity()}){
        startCase(bad,bad);snapshot(11,64,2);
        CHECK(stats::rewindTo(10.3)==0 && !g_relWrites && !g_heatWrites && reported("relationship missing"));
        startCase();snapshot(11,bad,bad);
        CHECK(stats::rewindTo(10.3)==0 && !g_relWrites && !g_heatWrites && reported("heat missing"));
    }
    startCase(80,1);snapshot(11,80,3);
    CHECK(stats::rewindTo(10.3)==0 && !g_heatWrites && reported("heat different"));
    startCase();snapshot(11,40.0,2.0);
    CHECK(stats::rewindTo(9.9)==0 && !g_relWrites && !g_heatWrites); // no earlier snapshot
    startCase();snapshot(11,40.0,2.0);
    CHECK(stats::rewindTo(10.8)==0 && !g_relWrites && !g_heatWrites); // stale target
    startCase();snapshot(11,40.0,2.0);
    CHECK(stats::rewindTo(std::numeric_limits<double>::quiet_NaN())==0 && !g_relWrites);
    CHECK(stats::rewindTo(11.1)==0 && !g_relWrites);
    vice_scene::paused=true;
    CHECK(stats::rewindTo(10.3)==0 && !g_relWrites && !g_heatWrites);
    vice_scene::paused=false;
    CHECK(stats::rewindTo(10.3)==2 && g_relWrites==1 && g_heatWrites==1 && reported("relationship confirmed"));
    CHECK(stats::rewindTo(10.3)==0 && g_relWrites==1 && g_heatWrites==1 && reported("relationship unchanged"));
}
static void testScores(){
    using stats::testScore;
    for(int change:{0,1}){
        startCase();testScore(0,91,345);testScore(1,91,77);
        snapshot(11,80);testScore(1,91,77+change);testScore(0,91,345);
        CHECK(stats::rewindTo(10.3)==0 && !g_relWrites && !g_heatWrites);
        CHECK(reported(change?"score samples different":"score samples unchanged"));
        CHECK(reported("read only") && !std::strpbrk(stats::report(),"0123456789"));
    }
    for(int mode:{0,1,2,3,4,5,6,7}){
        startCase();
        const uint32_t key=mode==2?0u:mode==3?UINT32_MAX:91u;
        const unsigned table=mode==4?3u:0u;
        testScore(table,key,4);
        if (mode==0 || mode==1) testScore(table,mode==0?key:92u,7);
        if (mode==7) for(unsigned n=1;n<64;++n)testScore(table,key+n,7);
        snapshot(11,80);
        if (mode!=6) testScore(table,mode==5?92u:key,4);
        if (mode==0 || mode==1) testScore(table,mode==1?key:92u,7);
        if (mode==7) for(unsigned n=1;n<64;++n)testScore(table,key+n,7);
        CHECK(stats::rewindTo(10.3)==0 && reported("score samples missing"));
    }
    stats::clear();
    CHECK(reported("no stat comparison"));
}

int main() {
    g_img = static_cast<uint8_t*>(VirtualAlloc(nullptr, 0xB000000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
    memcpy(g_img + 0xCA3610, "\x56\x48\x83\xec\x20", 5);
    memcpy(g_img + 0xAFF980, "\x56\x48\x83\xec\x20", 5);
    CHECK(stats::install(nullptr));
    putJump(0xCA3610, reinterpret_cast<void*>(&readInt));
    putJump(0xAFF980, reinterpret_cast<void*>(&readFloat));

    const stats::StatId id{1, 2, 3};
    const uint64_t fl = 1;
    stats::clock(1.0);
    stats::recordWorld(1.0);
    // At t = 2.0: player goes on a rampage (criminal profile int/float shift, relationship drops, police heat rises).
    stats::clock(2.0);
    const int32_t inc = 5;
    g_detIncInt(&id, &inc, &fl);
    CHECK(g_statInt == 15);
    const int32_t psycho = 99;
    g_detSetInt(&id, &psycho, &fl);
    CHECK(g_statInt == 99);
    const float fInc = 2.5f;
    g_detIncFloat(&id, &fInc, &fl);
    CHECK(std::fabs(g_statFloat - 4.0f) < 0.001f);
    g_rel = 72.0;
    g_heat = 2.0;
    stats::recordWorld(2.0);

    // Rewind to t = 1.5: everything from t = 2.0 must revert cleanly!
    const int undone = stats::rewindTo(1.5);
    CHECK(undone == 5);
    CHECK(reported("score samples missing") && reported("relationship confirmed") && reported("heat confirmed"));
    CHECK(g_statInt == 10);
    CHECK(std::fabs(g_statFloat - 1.5f) < 0.001f);
    CHECK(std::fabs(g_rel - 90.0) < 0.01);
    CHECK(g_heat < 0.5);

    vice_scene::paused = true;
    stats::clear();
    stats::clock(3);
    g_detIncInt(&id, &inc, &fl);
    stats::recordWorld(3);
    CHECK(g_statInt == 15); // Forwarded to the original.
    vice_scene::paused = false;
    CHECK(stats::rewindTo(0) == 0 && g_statInt == 15);
    stats::clock(4);
    g_detIncInt(&id, &inc, &fl);
    CHECK(stats::rewindTo(3.5) == 1 && g_statInt == 15);
    testFields();
    testScores();
    stats::clear();
    stats::clock(20);
    const stats::StatId invalid{};
    g_detIncInt(&invalid,&inc,&fl);
    CHECK(stats::rewindTo(19.5)==0);
    g_statInt=0;
    const int32_t tooNegative=INT32_MIN;
    g_detIncInt(&id,&tooNegative,&fl);
    CHECK(stats::rewindTo(19.5)==0 && g_statInt==INT32_MIN);
    VirtualFree(g_img,0,MEM_RELEASE);
    puts("stats: ok");
    return 0;
}
