#include "main.h"

#include "explosions.h"
#include "scene_guard.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <deque>
#include <mutex>
#include <unordered_map>

namespace explosions {
namespace {

// The game updates each of its (at most 32) explosions every frame with this one function: its blast, light and end.
constexpr size_t kUpdate = 0xF03270;
constexpr size_t kLeft = 0x111C;  // int, milliseconds to live
constexpr size_t kPlace = 0x60;  // where, three floats
constexpr size_t kOver = 0x1128;  // byte: once set, the game takes the explosion away right after the update

// Guard for a genuine null-deref bug in build 1.0.2.1 at +0x1FD4CFE (inside 0x1FD4C30): when a non-ped entity (rbx == 0)
// has an attached ped with a live 0x4F01450 sub-object, 0x1FD4CFE reads [rbx + 0x5A1] without checking rbx != 0.
constexpr size_t kFireCheck = 0x1FD4C30, kPedComp = 0x4F013E0, kPedSub = 0x4F01450;
constexpr size_t kAttachInit = 0x4F92F10, kAttachGet = 0x5042180, kAttachAt = 0x4F92F40, kAttachRelease = 0x50422A0;

struct Known {
    double born, seen;
    int first, left;    // milliseconds to live, at birth and now
    bool undone;
    int frame;  // of the rewind, when the game last updated it
};
struct Birth {
    double t;
    Vector3 at;
};
using Update = void (*)(uint8_t*, float, uint32_t);
using FireCheck = bool (*)(void*, uint8_t*);

uint8_t* g_game;
Update g_update;
FireCheck g_fireCheck;
std::mutex g_lock;
std::unordered_map<uint8_t*, Known> g_known;
std::deque<Birth> g_births;
std::atomic<int> g_crashesAvoided{0};
double g_now = 0;
bool g_rewinding = false;
int g_frame = 0;  // counts while rewinding, when g_now stands still

int& left(uint8_t* explosion) { return *reinterpret_cast<int*>(explosion + kLeft); }

uint8_t* pedComp(uint8_t* entity) {
    return reinterpret_cast<uint8_t* (*)(uint32_t)>(g_game + kPedComp)(*reinterpret_cast<uint32_t*>(entity + 0x9C));
}

bool onFireCheck(void* mgr, uint8_t* entity) {
    if (entity && !pedComp(entity)) {
        alignas(16) uint8_t iter[16] = {};
        reinterpret_cast<void (*)(void*, void*)>(g_game + kAttachInit)(iter, entity);
        uint8_t* list = reinterpret_cast<uint8_t* (*)(void*)>(g_game + kAttachGet)(iter);
        bool willCrash = false;
        if (list) {
            const uint32_t count = *reinterpret_cast<uint32_t*>(list + 0xC);
            const uint32_t n = count & 0xFFu;
            void* entries = *reinterpret_cast<void**>(list + 0x10);
            for (uint32_t i = 0; i < n; i++) {
                uint8_t* child = reinterpret_cast<uint8_t* (*)(uint32_t, void*, uint32_t)>(g_game + kAttachAt)(count, entries, i);
                if (!child) continue;
                uint8_t* comp = pedComp(child);
                if (comp && reinterpret_cast<void* (*)(void*)>(g_game + kPedSub)(comp)) {
                    willCrash = true;
                    break;
                }
            }
        }
        reinterpret_cast<void (*)(void*)>(g_game + kAttachRelease)(iter);
        if (willCrash) {
            g_crashesAvoided++;
            return false;
        }
    }
    return g_fireCheck(mgr, entity);
}

void onUpdate(uint8_t* explosion, float dt, uint32_t index) {
    {
        std::unique_lock<std::mutex> lock(g_lock);
        if (vice_scene::blocked()) { lock.unlock(); return g_update(explosion, dt, index); }
        const auto [it, added] = g_known.try_emplace(explosion);
        Known& k = it->second;
        bool isNew = false;
        // The memory of a finished explosion is used again for the next one.
        if (added || (!k.undone && (left(explosion) > k.left || g_now - k.seen > 0.5))) k = {g_now, g_now, left(explosion), left(explosion), false, g_frame}, isNew = true;
        if (isNew && !g_rewinding) {
            const auto* p = reinterpret_cast<const float*>(explosion + kPlace);
            g_births.push_back({g_now, Vector3{p[0], p[1], p[2]}});
            while (g_births.front().t < g_now - 16) g_births.pop_front();
        }
        k.seen = g_now;
        k.frame = g_frame;
        if (g_rewinding) return;
        if (k.undone) {
            explosion[kOver] = 1;
            g_known.erase(it);
            return;
        }
    }
    g_update(explosion, dt, index);
    std::lock_guard<std::mutex> lock(g_lock);
    if (const auto it = g_known.find(explosion); it != g_known.end()) it->second.left = left(explosion);
}

}  // namespace

bool install(HMODULE module) {
    size_t size = 0;
    if (getGameVersion() != 1794606036) return false;
    g_game = static_cast<uint8_t*>(getGameImage(&size));
    if (!g_game) return false;
    if (size > kAttachRelease + 16 && !memcmp(g_game + kPedComp, "\x48\x83\xec\x28\xe8\x17\x00\x00\x00\x48\x8d\x48", 12)) {
        hookInstall(module, g_game + kFireCheck, reinterpret_cast<void*>(&onFireCheck), reinterpret_cast<void**>(&g_fireCheck),
                    "\x41\x57\x41\x56\x41\x55\x41\x54\x56\x57\x55\x53", 12);
    }
    return hookInstall(module, g_game + kUpdate, reinterpret_cast<void*>(&onUpdate), reinterpret_cast<void**>(&g_update),
                       "\x41\x57\x41\x56\x41\x54\x56\x57\x55\x53\x48\x83", 12) > 0;
}

void clear() {
    std::lock_guard<std::mutex> lock(g_lock);
    g_known.clear();
    g_births.clear();
    g_rewinding = false;
}

void clock(double now) {
    std::lock_guard<std::mutex> lock(g_lock);
    g_now = now;
}

void rewind() {
    std::lock_guard<std::mutex> lock(g_lock);
    g_frame += g_rewinding ? 1 : 10;  // what was updated before the rewind only is out of date at once
    g_rewinding = true;
}

int lit(double since, Vector3* out, int cap) {
    std::lock_guard<std::mutex> lock(g_lock);
    int n = 0;
    for (; n < cap && !g_births.empty() && g_births.back().t > since; g_births.pop_back()) out[n++] = g_births.back().at;
    return n;
}

int resume(double target) {
    std::lock_guard<std::mutex> lock(g_lock);
    if (!g_rewinding) return 0;
    g_rewinding = false;
    int undone = 0;
    for (auto it = g_known.begin(); it != g_known.end();) {
        Known& k = it->second;
        if (g_frame - k.frame > 2) {  // the game updates it no more: its memory may be gone
            it = g_known.erase(it);
            continue;
        }
        if (k.born > target) k.undone = true, undone++;
        else k.left = left(it->first) = std::min(k.first, k.left + static_cast<int>((g_now - target) * 1000));
        k.seen = target;
        ++it;
    }
    g_now = target;
    return undone;
}

int crashesAvoided() { return g_crashesAvoided.load(); }

}  // namespace explosions
